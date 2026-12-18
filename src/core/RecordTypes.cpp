#include "RecordTypes.h"
#include "RecordTypeTable.h"

extern "C" {
	extern char **symtable;
	extern int numsyms;
}

std::vector<RecordTypeInfo> RecordRegistry::types;
std::vector<QString> RecordRegistry::symbolNames;

void RecordRegistry::loadFromParser() {
	types.clear();
	symbolNames.clear();
	if (!recordtypes || numrecordtypes <= 0) return;

	auto nameOf = [](int sym) -> QString {
		if (symtable && sym >= 0 && sym < numsyms && symtable[sym]) return QString::fromUtf8(symtable[sym]);
		return QString();
	};

	types.resize(numrecordtypes);
	for (int t = 0; t < numrecordtypes; t++) {
		RecordTypeInfo &info = types[t];
		info.name = nameOf(recordtypes[t].namesymbol);
		for (int f = 0; f < recordtypes[t].nfields; f++) {
			const int sym = recordtypes[t].fieldsymbols[f];
			info.fieldSymbols.push_back(sym);
			info.fieldNames.push_back(nameOf(sym));
			if (sym >= 0) {
				if ((int) symbolNames.size() <= sym) symbolNames.resize(sym + 1);
				symbolNames[sym] = info.fieldNames.back();
			}
		}
	}
}

int RecordRegistry::count() {
	return (int) types.size();
}

const RecordTypeInfo *RecordRegistry::type(int typeIndex) {
	if (typeIndex < 0 || typeIndex >= (int) types.size()) return nullptr;
	return &types[typeIndex];
}

int RecordRegistry::fieldIndex(int typeIndex, int fieldSymbol) {
	const RecordTypeInfo *info = type(typeIndex);
	if (!info) return -1;
	const int n = (int) info->fieldSymbols.size();
	for (int f = 0; f < n; f++) {
		if (info->fieldSymbols[f] == fieldSymbol) return f;
	}
	return -1;
}

QString RecordRegistry::fieldName(int fieldSymbol) {
	if (fieldSymbol >= 0 && fieldSymbol < (int) symbolNames.size() && !symbolNames[fieldSymbol].isEmpty()) {
		return symbolNames[fieldSymbol];
	}
	// a field no TYPE declares never reaches the run time (the compiler
	// refuses it), but the symbol table still knows the name while running
	if (symtable && fieldSymbol >= 0 && fieldSymbol < numsyms && symtable[fieldSymbol]) {
		return QString::fromUtf8(symtable[fieldSymbol]);
	}
	return QStringLiteral("?");
}

bool RecordRegistry::isStringField(const QString &name) {
	return name.endsWith(QLatin1Char('$'));
}
