#include "Variables.h"
#include <QDebug>

#include <atomic>
#include <cassert>
#include <cstddef>
#include <new>
#include <thread>
#include <utility>

// manage storage of variables

// variables are limited to types (defined in Types.h):

int Variables::e = ERROR_NONE;


// T_REF is a variable number in the specified recursion level

// ************************************************************
// * the Variable object - defines a single value or an array *
// ************************************************************

Variable::Variable() {
	data = new DataElement();
}

Variable::~Variable() {
	delete(data);
}

// The Variable pool.
//
// Blocks come from chunks of VAR_POOL_CHUNK, so filling the pool costs one
// system allocation per chunk rather than one per Variable.  A freed block
// goes onto an intrusive free list (the next pointer lives in the block
// itself) and is handed out again by the next new.  Nothing is given back
// during a run; releasePool() frees every chunk once no Variable is alive,
// which ~Variables arranges at the end of each run, so running a program
// again and again in the IDE does not grow the memory.
//
// Only the interpreter thread makes and frees Variables: the variable window
// on the GUI thread looks at them through peekAt(), which never creates one.
// Debug builds check that.  The lists are thread_local all the same, like
// DataElement's, so a stray allocation from another thread could never
// corrupt the interpreter's list - its blocks would simply stay in their own
// thread's chunks.
namespace {
	const int VAR_POOL_CHUNK = 256;

	union VarBlock {
		VarBlock *next;
		alignas(Variable) unsigned char bytes[sizeof(Variable)];
	};

	// chunk header - padded so the blocks after it keep the strictest alignment
	struct alignas(std::max_align_t) VarChunk {
		VarChunk *next;
	};

	thread_local VarBlock *var_free = nullptr;
	thread_local VarChunk *var_chunks = nullptr;
	thread_local long var_live = 0;		// Variables handed out and not yet freed

	// the thread that owns the pool from its first allocation to releasePool()
	std::atomic<std::thread::id> var_owner{std::thread::id()};

	// for assert() only: true if the calling thread is the one using the pool
	[[maybe_unused]] bool varPoolThreadOk() {
		std::thread::id none;
		const std::thread::id me = std::this_thread::get_id();
		if (var_owner.compare_exchange_strong(none, me)) return true;
		return none == me;	// on failure none holds the owner
	}
}

void* Variable::operator new(std::size_t size) {
	// nothing derives from Variable today, but operator new is inherited -
	// only serve the size the blocks are made for
	if (size != sizeof(Variable)) return ::operator new(size);
	assert(varPoolThreadOk() && "Variable made outside the interpreter thread");
	if (!var_free) {
		unsigned char *raw = static_cast<unsigned char*>(::operator new(sizeof(VarChunk) + VAR_POOL_CHUNK * sizeof(VarBlock)));
		VarChunk *chunk = new (raw) VarChunk;
		chunk->next = var_chunks;
		var_chunks = chunk;
		VarBlock *blocks = reinterpret_cast<VarBlock*>(raw + sizeof(VarChunk));
		for (int k = VAR_POOL_CHUNK - 1; k >= 0; k--) {
			VarBlock *b = new (&blocks[k]) VarBlock;
			b->next = var_free;
			var_free = b;
		}
	}
	VarBlock *b = var_free;
	var_free = b->next;
	var_live++;
	return b;
}

void Variable::operator delete(void *p, std::size_t size) noexcept {
	if (!p) return;
	if (size != sizeof(Variable)) {
		::operator delete(p);
		return;
	}
	assert(varPoolThreadOk() && "Variable freed outside the interpreter thread");
	VarBlock *b = new (p) VarBlock;
	b->next = var_free;
	var_free = b;
	var_live--;
}

void Variable::releasePool() {
	// give every chunk back - only safe once no Variable is alive, since a
	// live one sits inside a chunk.  Every Variable belongs to a Variables
	// and ~Variables deletes them all before calling this, so a non-zero
	// count is a leak: debug builds stop on it, release builds keep the
	// chunks (memory held, nothing freed under a live object).
	assert(var_live == 0 && "Variables still alive when the pool is released");
	if (var_live != 0) return;
	while (var_chunks) {
		VarChunk *c = var_chunks;
		var_chunks = c->next;
		::operator delete(static_cast<void*>(c));
	}
	var_free = nullptr;
	var_owner.store(std::thread::id());
}


// ************************************************************************
// * Variables contain the individual variable(s) for the recursion level *
// ************************************************************************

// A return keeps its level's table for the next call at that depth, up to
// KEEP_LEVELS levels, and fewer when the symbol table is big: the tables kept
// are at most KEEP_SLOTS slots in all (16 MB with 8-byte pointers).  Deeper
// levels are made on the way in and freed on the way out, as every level
// used to be, so one deep recursion does not hold its memory for the rest of
// the run.
namespace {
	const int KEEP_LEVELS = 1024;
	const int KEEP_SLOTS = 2 * 1024 * 1024;
}

Variables::Variables(int n) :  numsyms(n){
	// n is the size of the symbol table
	keeplevels = KEEP_LEVELS;
	if (numsyms > 0 && KEEP_SLOTS / numsyms < keeplevels) keeplevels = KEEP_SLOTS / numsyms;
	if (keeplevels < 1) keeplevels = 1;	// level 0, the main program, is always kept
    recurselevel = -1;
    increaserecurse(); // go to recurse level 0 (main level)
	isglobal = new bool[numsyms];
	int i=numsyms;
	while(i-- > 0) {
		isglobal[i]=false;
	}
}

Variables::~Variables() {
	// free variables and all storage
	// delete a recurse level being sure to delete
	// the variables in the runlevel before removing itmake
	while(recurselevel >= 0) {
		decreaserecurse();
	}
	// and the tables the returns kept for reuse
	for (size_t l = 0; l < levels.size(); l++) {
		delete[] levels[l].vars;
	}
	levels.clear();
	delete[] isglobal;
	// every Variable of the run is gone - give the pool's memory back
	Variable::releasePool();
}

QString Variables::debug() {
	// return a string representing the variables
	QString s("");
	if(!levels.empty()) {
		for(int i=0;i<=recurselevel;i++) {
			s += QStringLiteral("recurse Level ") + QString::number(i) + "\n";
			for(int j=0; j < numsyms; j++) {
				s += QStringLiteral(" varnum ") + QString::number(j) + QStringLiteral(" ") ;
				// a slot the level never used has no Variable
				Variable *v = levels[i].vars[j];
				s += v ? v->data->debug() : DataElement().debug();
				s += "\n";
			}
			s += "\n";
		}
	}
	return s;
}

bool Variables::levelIsEmpty(const VariableLevel &l) {
	// for assert() only: no Variable left in a level about to be reused
	if (!l.touched.empty()) return false;
	for (int i = 0; i < numsyms; i++) {
		if (l.vars[i]) return false;
	}
	return true;
}

void Variables::increaserecurse() {
	// enter a new recurse level: a table with a slot per symbol, all NULL -
	// the Variables themselves are made as the level uses them (getAt)
	if (recurselevel>=MAX_RECURSE_LEVELS) {
		// too deep: stay at the current level, so that the error unwinds
		// from where the program really is
		e = ERROR_MAXRECURSE;
	} else {
		recurselevel++;
		if (recurselevel < (int) levels.size()) {
			// a depth reached before: decreaserecurse() left its table empty
			assert(levelIsEmpty(levels[recurselevel]) && "reused call level is not empty");
		} else {
			VariableLevel l;
			l.vars = new Variable*[numsyms];
			int i=numsyms;
			while(i-- > 0) {
				l.vars[i] = NULL;
			}
			levels.push_back(std::move(l));
		}
	}
}

int Variables::getrecurse() {
	return recurselevel;
}

void Variables::decreaserecurse() {
	// leave the current recurse level: delete the Variables it made (back to
	// the pool, with everything they held) and empty its table again
	if (recurselevel>=0) {
		VariableLevel &l = levels[recurselevel];
		for (size_t t = 0; t < l.touched.size(); t++) {
			const int varnum = l.touched[t];
			delete l.vars[varnum];
			l.vars[varnum] = NULL;
		}
		l.touched.clear();		// keeps its capacity for the next call
		if (recurselevel >= keeplevels) {
			// too deep to keep - always the last level, as every deeper one
			// has already gone the same way
			assert(recurselevel + 1 == (int) levels.size() && "call levels out of step");
			delete[] l.vars;
			levels.pop_back();
		}
		// return back to prev variable context
		recurselevel--;
	}
}


Variable* Variables::get(int varnum, int level) {
	// get v from map or follow REF to recurse level if needed
	Variable *v;
	//printf("variables::get - varnum %d level %d\n", varnum, level);
	v = getAt(varnum, level);
	if(DataElement::getType(v->data)==T_REF) {
		// reference to other level - recurse down the rabitty hole
		return get(v->data->intval, v->data->level);
	} else {
		return(v);
	}
}

Variable* Variables::get(int varnum) {
    return get(varnum, recurselevel);
}

Variable* Variables::getAt(int varnum, int level) {
	// get variable from map without follow REF
	// need for variable window too
	Variable *v;
	if(isglobal[varnum]) level = 0;
	VariableLevel &l = levels[level];
	v = l.vars[varnum];
	if (not v) {
		v = new Variable();
		l.vars[varnum] = v;
		l.touched.push_back(varnum);	// for decreaserecurse() to clear
	}
	return v;
}

Variable* Variables::getAt(int varnum) {
	// get variable without recurse from this level
	return getAt(varnum, recurselevel);
}

Variable* Variables::peekAt(int varnum, int level) {
	// the variable at this level without following a REF, like getAt(), but
	// NULL when there is none instead of making one.  For the variable window,
	// which runs on the GUI thread: only the interpreter thread may make
	// Variables (see the pool above).
	if (varnum < 0 || varnum >= numsyms) return NULL;
	if (isglobal[varnum]) level = 0;
	if (level < 0 || level > recurselevel) return NULL;
	return levels[level].vars[varnum];
}

int Variables::count() {
	return numsyms;
}

bool Variables::isAssignedAt(int varnum, int level) {
	// used to fill the variable window when a running program is paused:
	// unlike getAt() it must not create empty variables, and a global is
	// only reported at level 0, where it really lives
	if (level < 0 || level > recurselevel || varnum < 0 || varnum >= numsyms) return false;
	if (level > 0 && isglobal[varnum]) return false;
	Variable *v = levels[level].vars[varnum];
	return v && DataElement::getType(v->data) != T_UNASSIGNED;
}

DataElement* Variables::getData(int varnum) {
	// get data from variable - return varnum's data
	// DO NOT DELETE ****** COPY OF THE VARIABLE's INTERNAL STORAGE
	Variable *v = get(varnum);
	return v->data;
}


void Variables::setData(int varnum, DataElement* d) {
    // recieves a DataElement pointed pulled from the stack
    // e is a pointer in the stack vector AND MUST NOT BE DELETED
	Variable *v;
	if (DataElement::getType(d)==T_REF) {
		// if we are assigning a "REF" dont recurse down the previous ref is there is one
		// just assign it at the current run level.
		v = getAt(varnum);
	} else {
		v = get(varnum, recurselevel);
	}
	v->data->copy(d);
}

void Variables::setData(int varnum, qint64 l) {
	Variable *v = get(varnum);
	v->data->clear();
	v->data->type = T_INT;
	v->data->intval = l;
}

void Variables::setData(int varnum, double f) {
	Variable *v = get(varnum);
	v->data->clear();
	v->data->type = T_FLOAT;
	v->data->floatval = f;
}

void Variables::setData(int varnum, QString s) {
	//fprintf(stderr,"s");
	Variable *v = get(varnum);
	v->data->clear();
	v->data->type = T_STRING;
	v->data->stringval = s;
}

void Variables::setData(int varnum, std::string s) {
	// used in foreach for maps
	setData(varnum, QString::fromStdString(s));
}

void Variables::unassign(int varnum) {
	//unassign true variable, not the reference (unlink)
	Variable *v = levels[(recurselevel==0||isglobal[varnum])?0:recurselevel].vars[varnum];
	v->data->clear();
}

void Variables::makeglobal(int varnum) {
	// make a variable global - if there is a value in a run level greater than 0 then
	// that value will be lost to the program
	isglobal[varnum] = true;
}
