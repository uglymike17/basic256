#include "DataElement.h"
#include "Settings.h"
#include "RecordTypes.h"

#include <string>

int DataElement::e = ERROR_NONE;

// Free list of recycled DataElement blocks.
//
// The interpreter allocates and frees a DataElement for every value it pushes
// or pops, so a single "a * b" costs three malloc/free pairs.  Recycling the
// raw blocks removes that traffic without changing a single call site - every
// "new DataElement(...)" and "delete" below and in Stack, Variables and
// Interpreter goes through here.  Constructors and destructors still run as
// normal, so the QString member is built and torn down correctly.
//
// The list is intrusive: a freed block stores the next pointer in its own first
// bytes, so keeping the list costs no memory of its own.  It is thread_local so
// each thread owns its own list and no locking is needed; the head is a plain
// pointer with no destructor, so a block freed late in shutdown can never land
// in an already-destroyed container.
//
// The list is capped.  Tearing down a large array frees up to a million
// elements at once and an uncapped list would hold that memory for the life of
// the program - painful under emscripten.  The cap is far above the depth the
// operand stack ever reaches, so the hot path is always served from the list.
namespace {
	const int DE_POOL_MAX = 4096;
	thread_local void *de_pool = nullptr;
	thread_local int de_pool_count = 0;
}

void* DataElement::operator new(std::size_t size) {
	// nothing derives from DataElement today, but operator new is inherited -
	// only serve a request the pooled blocks are known to be big enough for
	if (size == sizeof(DataElement) && de_pool) {
		void *p = de_pool;
		de_pool = *reinterpret_cast<void**>(p);
		de_pool_count--;
		return p;
	}
	return ::operator new(size);
}

void DataElement::operator delete(void *p) noexcept {
	if (!p) return;
	if (de_pool_count >= DE_POOL_MAX) {
		::operator delete(p);
		return;
	}
	*reinterpret_cast<void**>(p) = de_pool;
	de_pool = p;
	de_pool_count++;
}

void DataElement::init() {
	// initialize dataelement common stuff
	e=0;
	type = T_UNASSIGNED;
	arr = NULL;		// arr, map and rec share their storage - one clear does all
}

DataElement::DataElement() {
	// create an empty dataelement
	init();
}

DataElement::DataElement(QString s) {
	init();
	type = T_STRING;
	stringval = s;
}

DataElement::DataElement(int i) {
	init();
    type = T_INT;
    intval = i;
}

DataElement::DataElement(qint64 l) {
	init();
	type = T_INT;
	intval = l;
}

DataElement::DataElement(double d) {
	init();
	type = T_FLOAT;
	floatval = d;
}


DataElement::DataElement(DataElement *de) {
	init();
	copy(de);
}

DataElement::DataElement(const DataElement &source) {
	// not init(): that also clears the pending error, and a vector copying
	// its elements must not do that behind the interpreter's back
	type = T_UNASSIGNED;
	arr = NULL;
	copy(const_cast<DataElement *>(&source));
}

DataElement::DataElement(DataElement &&source) noexcept {
	type = source.type;
	level = source.level;
	intval = source.intval;		// the union: covers floatval too
	arr = source.arr;			// the union: covers map and rec too
	stringval.swap(source.stringval);
	source.type = T_UNASSIGNED;
	source.arr = NULL;
}

DataElement &DataElement::operator=(const DataElement &source) {
	if (this != &source) copy(const_cast<DataElement *>(&source));
	return *this;
}

DataElement &DataElement::operator=(DataElement &&source) noexcept {
	if (this != &source) stealFrom(&source);
	return *this;
}

DataElement::~DataElement() {
	clear();
}

void DataElement::copy(DataElement *source) {
	// fill an existing from as a copy of another
	// it is as fast as it can be
	// unused values of strings can be found as garbage but this is the cost of speed
	// source->stringval.clear() is too expensive to be used for each assignment/copy
	clear();
	if (source) {
		type = source->type;
		switch (source->type){
			case T_UNASSIGNED:
				break;
			case T_FLOAT:
				floatval = source->floatval;
				break;
			case T_STRING:
				stringval = source->stringval;
				break;
			case T_ARRAY:
				{
					// copy array elements from one old array to a new one
					if (!arr)
						arr = new DataElementArray;
					int i = source->arr->xdim * source->arr->ydim;
					arr->xdim = source->arr->xdim;
					arr->ydim = source->arr->ydim;
					arr->data.resize(i);
					while(i-- > 0) {
						arr->data[i].copy(&source->arr->data[i]);
					}
				}
				break;
			case T_MAP:
				{
#ifdef DEBUG
fprintf(stderr,"de copy map source len %d\n",source->map->data.size());
#endif
					if (!map)
						map = new DataElementMap;
					for (std::map<std::string, DataElement*>::iterator it = source->map->data.begin(); it != source->map->data.end(); it++ ) {
						mapSetData(it->first, it->second);
					}
				}
				break;
			case T_RECORD:
				{
					// a record is copied whole, like an array - the copy and
					// the original never share a field
					if (!rec)
						rec = new DataElementRecord;
					rec->typeIndex = source->rec->typeIndex;
					int i = (int) source->rec->fields.size();
					rec->fields.resize(i);
					while(i-- > 0) {
						rec->fields[i].copy(&source->rec->fields[i]);
					}
				}
				break;
			case T_REF:
				intval = source->intval;
				level = source->level;
				break;
			case T_INT:
				intval = source->intval;
		}
	}
}

void DataElement::stealFrom(DataElement *source) {
	// take the source's contents whole - no allocation, no deep copy - and
	// leave it holding nothing
	clear();
	if (!source) return;
	type = source->type;
	level = source->level;
	intval = source->intval;		// the union: covers floatval too
	arr = source->arr;				// the union: covers map too
	if (source->type == T_STRING) {
		stringval.swap(source->stringval);
	}
	source->type = T_UNASSIGNED;
	source->arr = NULL;
}

void DataElement::swapWith(DataElement *other) {
	if (!other) return;
	const int t = type;			type = other->type;			other->type = t;
	const int l = level;		level = other->level;		other->level = l;
	const qint64 v = intval;	intval = other->intval;		other->intval = v;
	DataElementArray *a = arr;	arr = other->arr;			other->arr = a;
	stringval.swap(other->stringval);
}

void DataElement::clear() {
	//fprintf(stderr, "DataElement clear %s\n", debug().toStdString().c_str());
	switch (type){
		//case T_STRING:
		//	stringval.clear();
		//	break;
		case T_ARRAY:
			if (arr) {
				// the vector destroys the elements, and each element's own
				// destructor releases whatever it holds - a nested array or
				// map included
				delete(arr);
				arr = NULL;
			}
			break;
		case T_MAP:
			if (map) {
				for (std::map<std::string, DataElement*>::iterator it = map->data.begin(); it != map->data.end(); it++ ) {
					if (it->second) delete it->second;
					it->second = NULL;
				}
				map->data.clear();
				delete(map);
				map = NULL;
			}
			break;
		case T_RECORD:
			if (rec) {
				// the vector destroys the fields, nested values included
				delete(rec);
				rec = NULL;
			}
			break;
	}
	type = T_UNASSIGNED;
}

int DataElement::getType(DataElement* e) {
	if (e) {
		return e->type;
	} else {
		return T_UNASSIGNED;
	}
}

int DataElement::getError() {
	return getError(false);
}

int DataElement::getError(int clear) {
	int olde = e;
	if (clear) e = ERROR_NONE;
	return olde;
}

QString DataElement::debug() {
	// return a string representing the DataElement contents
	if(type==T_INT) return("int(" + QString::number(intval) + ") ");
	if(type==T_REF) return("varref(" + QString::number(intval) + ", level: " + QString::number(level) + ") ");
	if(type==T_FLOAT) return("float(" + QString::number(floatval) + ") ");
	if(type==T_STRING) return("string(" + stringval + ") ");
	if(type==T_ARRAY) return("array(" + QString::number(intval) + ")");
	if(type==T_MAP) return("MAP("+ QString::number(map->data.size()) + ")");
	if(type==T_RECORD) {
		const RecordTypeInfo *info = RecordRegistry::type(rec->typeIndex);
		return("RECORD(" + (info ? info->name : QString::number(rec->typeIndex)) + ")");
	}
	if(type==T_UNASSIGNED) return("unused ");
	return("badtype(" + QString::number(type) + ")");
}

void DataElement::arrayDim(const int xdim, const int ydim, const bool redim) {
	const int size = xdim * ydim;
	
	if (size <= MAXARRAYSIZE) {
		if (size >= 1) {
			if (type != T_ARRAY || !redim) {
				// if array data is dim or redim without a dim then create a new one (clear the old)
				clear();
				arr = new DataElementArray;
				arr->data.resize(size);
				type = T_ARRAY;
			}else{
				// redim - resize the vector
				arr->data.resize(size);
			}

			arr->xdim = xdim;
			arr->ydim = ydim;
		} else {
			e = ERROR_ARRAYSIZESMALL;
		}
	} else {
		e = ERROR_ARRAYSIZELARGE;
	}
}

int DataElement::arrayRows() {
	// return number of columns of array as if it was a two dimensional array - 0 = not an array
	if (type == T_ARRAY) {
		return(arr->xdim);
	} else if (type==T_UNASSIGNED){
		e = ERROR_VARNOTASSIGNED;
	} else {
		e = ERROR_NOTARRAY;
	}
	return(0);
}

int DataElement::arrayCols() {
	// return number of rows of array as if it was a two dimensional array - 0 = not an array
	if (type == T_ARRAY) {
		return(arr->ydim);
	} else if (type==T_UNASSIGNED){
		e = ERROR_VARNOTASSIGNED;
	} else {
		e = ERROR_NOTARRAY;
	}
	return(0);
}

DataElement* DataElement::arrayGetData(const int x, const int y) {
	// get data from array elements from map (using x, y)
	// if there is an error return an unassigned value
	// DO NOT DELETE ****** COPY OF THE DATAELEMENT INTERNAL STORAGE
	if (type == T_ARRAY) {
		if (x >=0 && x < arr->xdim && y >=0 && y < arr->ydim) {
			const int i = x * arr->ydim + y;
			// The element is always there now, so this always hands back a
			// pointer.  It reads as unassigned exactly when it holds nothing,
			// which is what the null pointer used to mean, and the callers
			// that care already test the type they get back.  Raising
			// ERROR_VARNOTASSIGNED here instead would report elements that
			// UNASSIGN cleared, which the old storage kept quiet about.
			return &arr->data[i];
		} else {
			e = ERROR_ARRAYINDEX;
		}
	} else {
		e = ERROR_NOTARRAY;
	}
	return NULL;
}

void DataElement::arraySetData(const int x, const int y, DataElement *d) {
	// DataElement's data is copied and it should be deleted
	// by whomever created it
	if (type == T_ARRAY) {
		if (x >=0 && x < arr->xdim && y >=0 && y < arr->ydim) {
			const int i = x * arr->ydim + y;
			arr->data[i].copy(d);
		} else {
			e = ERROR_ARRAYINDEX;
		}
	} else {
		e = ERROR_NOTARRAY;
	}
}

void DataElement::arrayUnassign(const int x, const int y) {
	if (type == T_ARRAY) {
		if (x >=0 && x < arr->xdim && y >=0 && y < arr->ydim) {
			const int i = x * arr->ydim + y;
			arr->data[i].clear();
		} else {
			e = ERROR_ARRAYINDEX;
		}
	} else {
		e = ERROR_NOTARRAY;
	}
}



void DataElement::mapDim(){
	clear();
	map = new DataElementMap();
	type=T_MAP;
}

DataElement* DataElement::mapGetData(QString qkey){
	// DO NOT DELETE ****** COPY OF THE DATAELEMENT INTERNAL STORAGE
	DataElement *d;
	if (type==T_MAP) {
		std::string key = qkey.toUtf8().constData();
		//fprintf(stdout, "mapGetData key = %s\n", key.c_str());
		if (map->data.count(key)) {
			return map->data[key];
		} else {
			e = ERROR_MAPKEY;
		}
	} else {
		e = ERROR_NOTMAP;
	}
	return NULL;
}

void DataElement::mapSetData(QString qkey, DataElement *d){
	mapSetData(qkey.toStdString(), d);
}

void DataElement::mapSetData(std::string key, DataElement *d){
	if (type==T_MAP) {
		if (!map->data.count(key)) {
			map->data[key] = new DataElement();
		}
		map->data[key]->copy(d);
	} else {
		e = ERROR_NOTMAP;
	}
}

void DataElement::mapUnassign(QString qkey){
	if (type==T_MAP) {
		std::string key = qkey.toUtf8().constData();
		if (map->data.count(key)) {
			delete map->data[key];
			map->data.erase(key);
		} else {
			e = ERROR_MAPKEY;
		}
	} else {
		e = ERROR_NOTMAP;
	}
}

int DataElement::mapLength(){
	int l = 0;
	if (type==T_MAP) {
		l = map->data.size();
	} else {
		e = ERROR_NOTMAP;
	}
	return l;
}

bool DataElement::mapKey(QString qkey){
	// is the key in the map
	if (type==T_MAP) {
		std::string key = qkey.toUtf8().constData();
		if (map->data.count(key)) {
			return true;
		} else {
			e = ERROR_MAPKEY;
		}
	} else {
		e = ERROR_NOTMAP;
	}
	return false;
}

void DataElement::recordNew(int typeIndex) {
	clear();
	rec = new DataElementRecord;
	rec->typeIndex = typeIndex;
	type = T_RECORD;
	const RecordTypeInfo *info = RecordRegistry::type(typeIndex);
	if (info) {
		const int n = (int) info->fieldNames.size();
		rec->fields.resize(n);
		for (int f = 0; f < n; f++) {
			// the default follows the DIM fill rule: "" for a name ending in $
			DataElement &d = rec->fields[f];
			if (RecordRegistry::isStringField(info->fieldNames[f])) {
				d.type = T_STRING;
			} else {
				d.type = T_INT;
				d.intval = 0;
			}
		}
	}
}

DataElement* DataElement::recordGetField(int fieldSymbol) {
	// DO NOT DELETE ****** THE FIELD INSIDE THE RECORD
	if (type == T_RECORD) {
		const int f = RecordRegistry::fieldIndex(rec->typeIndex, fieldSymbol);
		if (f >= 0 && f < (int) rec->fields.size()) {
			return &rec->fields[f];
		}
		e = ERROR_RECORDFIELD;
	} else {
		e = ERROR_NOTRECORD;
	}
	return NULL;
}

void DataElement::recordSetField(int fieldSymbol, DataElement *d) {
	// the value is copied in - d still belongs to the caller
	DataElement *field = recordGetField(fieldSymbol);
	if (field) field->copy(d);
}

int DataElement::recordTypeIndex() {
	if (type == T_RECORD) return rec->typeIndex;
	e = ERROR_NOTRECORD;
	return -1;
}
