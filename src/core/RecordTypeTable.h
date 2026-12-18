#pragma once

// The TYPE ... END TYPE declarations of the program being compiled.
//
// The parser (LEX/basicParse.y, plain C) fills this table while it reads the
// declarations, the same way it fills symtable, and frees it with the other
// parser globals in freeBasicParse().  The index into recordtypes is the
// record's "type index": OP_REC_NEW carries it and a record value remembers
// it.  Field names are symbols, interned with getSymbol() like variable names,
// so a field is just a symbol number here and in the bytecode.
//
// The interpreter does not read this table while a program runs - the parser
// globals are freed when a run ends - but copies it into RecordRegistry
// (RecordTypes.h) right after a successful compile.

#ifdef __cplusplus
extern "C" {
#endif

struct recordtype {
	int namesymbol;		// symbol number of the type name
	int nfields;		// number of fields declared
	int maxfields;		// allocated size of fieldsymbols
	int *fieldsymbols;	// symbol number of each field, in declaration order
};

extern struct recordtype *recordtypes;
extern int numrecordtypes;

#ifdef __cplusplus
}
#endif
