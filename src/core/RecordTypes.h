#pragma once

#include <vector>
#include <QString>

// RecordRegistry - the record types (TYPE ... END TYPE) of the program that
// is running.
//
// The parser builds the declarations in its own C table (RecordTypeTable.h),
// which is freed together with the symbol table when a run ends.  Records
// can outlive that: the variable window still shows them after the program
// stops.  So the interpreter copies the table here, names included, as soon
// as a compile succeeds, and records look their type up here and nowhere
// else.  It is only replaced by the next successful compile, which happens
// while no program is running.
//
// A record value (DataElementRecord) holds the index of its type in this
// registry and its fields in declaration order.  A field is found by its
// symbol number, the same number the bytecode carries, with a linear search
// of a handful of ints.

struct RecordTypeInfo {
	QString name;
	std::vector<int> fieldSymbols;	// declaration order
	std::vector<QString> fieldNames;	// the same order, as written in the TYPE
};

class RecordRegistry {
	public:
		// copy the parser's table; call right after a successful compile
		static void loadFromParser();

		static int count();
		// NULL if the index is not a type of the current program
		static const RecordTypeInfo *type(int typeIndex);
		// position of the field in the type, or -1 if the type has no such field
		static int fieldIndex(int typeIndex, int fieldSymbol);
		// the name of a field symbol as written, for error messages
		static QString fieldName(int fieldSymbol);
		// true if a field of this name holds text ("" by default, not 0)
		static bool isStringField(const QString &name);

	private:
		static std::vector<RecordTypeInfo> types;
		static std::vector<QString> symbolNames;	// symbol number -> name, for field names
};
