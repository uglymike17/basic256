#pragma once

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <cmath>
#include <limits>
#include <cstddef>
#include <new>

#include <QString>


#include "Error.h"
#include "BasicTypes.h"

// the DataElement.h and DataElements.cpp define a class that is
// used in stack and variable to store  single element of data and the
// definitions of the various types of values that may be stored

// we will pass a pointer to a DataElement to the functions of the
// Convert class for all output

#define MAXARRAYSIZE 1048576
class DataElement;

class DataElementArray
{
    public:
        int xdim;
        int ydim;
        // Elements live IN the vector, not behind a pointer each.  One
        // allocation holds the whole array, the elements are contiguous, and
        // a dimension no longer costs one trip to the allocator per element.
        std::vector<DataElement> data;
};


class DataElementMap
{
    public:
        std::map<std::string, DataElement*> data;
};

// A record - one value of a TYPE ... END TYPE.  The fields live in the vector
// in declaration order, by value, for the same reason the elements of an
// array do.  typeIndex says which type it is; the names of the type and of
// its fields are in RecordRegistry (RecordTypes.h).
class DataElementRecord
{
    public:
        int typeIndex;
        std::vector<DataElement> fields;
};

class DataElement
{
	public:
		// Members that can never be live at the same time share their storage,
		// which takes a DataElement from 72 bytes to 48 - and every value in
		// the system is one of these, on the stack, in a variable or in an
		// array.  (72 rather than the 48 the members suggest at a glance:
		// Qt6's QString is three words, not one.)
		// The type field says which member of each union is the live
		// one: T_INT/T_REF use intval, T_FLOAT uses floatval, T_ARRAY uses arr,
		// T_MAP uses map and T_RECORD uses rec.  level is only meaningful for a T_REF, which
		// also uses intval, so it stays a member of its own - it costs nothing
		// because it sits in the padding that follows type.
		int type;	// type from BasicTypes.h
		int level;
		QString stringval;
		union {
			double floatval;
			qint64 intval;
		};
		union {
			DataElementArray *arr;
			DataElementMap *map;
			DataElementRecord *rec;
		};


		DataElement();
		~DataElement();
		
		DataElement(QString);
		DataElement(double);
		DataElement(qint64);
		DataElement(int);
		DataElement(DataElement *);
		// Copying an element copies what it holds, and moving one hands it
		// over.  The elements of an array and the fields of a record live by
		// value in a std::vector, which copies or moves them whenever it
		// grows (REDIM); without these the compiler's member-wise copy would
		// share the pointer to a nested array, map or record between the old
		// element and the new, and destroying the old one would free it.
		DataElement(const DataElement &);
		DataElement(DataElement &&) noexcept;
		DataElement &operator=(const DataElement &);
		DataElement &operator=(DataElement &&) noexcept;

		// DataElements are created and destroyed constantly - every stack push
		// and pop of the interpreter is one - so the raw blocks are recycled
		// through a free list instead of going back to the allocator each time.
		// Construction and destruction are untouched, only the memory is reused.
		static void* operator new(std::size_t);
		static void operator delete(void*) noexcept;

		QString debug();
		void copy(DataElement *);
		// Hand this element everything the source holds and leave the source
		// empty.  Unlike copy() it is O(1) whatever the element holds - an
		// array changes owner instead of being duplicated - which is what
		// taking a value off the stack wants.
		void stealFrom(DataElement *);
		// Exchange contents with another element, for the stack's SWAP family
		void swapWith(DataElement *);

		void clear();
		
		void arrayDim(const int, const int, const bool);
		DataElement* arrayGetData(const int, const int);
		void arraySetData(const int, const int, DataElement *);
		void arrayUnassign(const int, const int);
		int arrayRows();
		int arrayCols();

		void mapDim();
		DataElement* mapGetData(QString);
		void mapSetData(QString, DataElement *);
		void mapSetData(std::string, DataElement *);
		void mapUnassign(QString);
		int mapLength();
		bool mapKey(QString);

		// records: recordNew() makes this element a fresh record of the type
		// with every field at its default (0, or "" for a name ending in $).
		// recordGetField() hands back the field itself - DO NOT DELETE - or
		// NULL, with the error set to ERROR_NOTRECORD or ERROR_RECORDFIELD.
		void recordNew(int typeIndex);
		DataElement* recordGetField(int fieldSymbol);
		void recordSetField(int fieldSymbol, DataElement *);
		int recordTypeIndex();
		
		static int getError();
		static int getError(int);
		static int getType(DataElement*);

	private:
		static int e;		// error number thrown - will be 0 if no error
		void init();
};



