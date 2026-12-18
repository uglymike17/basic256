// implement variables using a c++ map of the variable number and a pointer to the variable structure
// this will allow for a dynamically allocated number of variables
// 2010-12-13 j.m.reneau

#pragma once

#include "Error.h"
#include "DataElement.h"

#define MAX_RECURSE_LEVELS	1048576


class Variable
{
	public:
		Variable();
		~Variable();

		DataElement *data;

		// Every FUNCTION and SUBROUTINE call makes a Variable for each
		// parameter and local it touches and frees them all on return, so
		// the memory is recycled through a free list instead of going back to
		// the allocator each time - the same idea as DataElement's.  Unlike
		// DataElement's it hands blocks out of chunks, and the chunks are kept
		// until releasePool(), which ~Variables calls once a run's variables
		// are all gone.  Construction and destruction are untouched.
		static void* operator new(std::size_t);
		static void operator delete(void*, std::size_t) noexcept;
		static void releasePool();
};


// One call level of Variables: a slot per symbol, NULL until the level uses
// it, and the list of the slots it has used.  A return deletes only those and
// leaves the table empty for the next call at the same depth, so a call costs
// what it uses rather than the size of the symbol table.
struct VariableLevel
{
	Variable **vars;
	std::vector<int> touched;
};

class Variables: public QObject
{
	Q_OBJECT
	public:
		Variables(int);
		~Variables();
		//
		QString debug();
		void increaserecurse();
		void decreaserecurse();
		int getrecurse();
		//
		int type(int);
		//
		Variable* get(int, int);
		Variable* get(int);
		Variable* getAt(int, int);
		Variable* getAt(int);
		Variable* peekAt(int, int);	// like getAt but never creates one: NULL if there is none
		DataElement *getData(int);
		int count();				// size of the symbol table (one slot per symbol)
		bool isAssignedAt(int, int);	// does this level hold a value for the variable (never creates one)

		void setData(int, DataElement *);
		void setData(int, qint64);
		void setData(int, double);
		void setData(int, QString);
		void setData(int, std::string);
		void unassign(int);
		//
		void makeglobal(int);

		static int getError() {
			return getError(false);
		}

		static int getError(int clear) {
			int olde = e;
			if (clear) e = ERROR_NONE;
			return olde;
		}

	private:
		int real_varnum;		// set by get and getAt for the actual variable number and level returned (deref/global)
		int real_level;
		int numsyms;		// size of the symbol table
		int recurselevel;
		std::vector<VariableLevel> levels;	// index = recurse level; levels below keeplevels outlive their calls
		int keeplevels;		// how many levels keep their table after a return
		bool levelIsEmpty(const VariableLevel &);
		bool *isglobal;
		void clearvariable(Variable *);
		static int e;		// error number thrown - will be 0 if no error
};
