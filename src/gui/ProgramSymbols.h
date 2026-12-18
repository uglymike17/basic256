/**
 **  This program is free software: you can redistribute it and/or modify
 **  it under the terms of the GNU General Public License as published by
 **  the Free Software Foundation, either version 3 of the License, or
 **  (at your option) any later version.
 **
 **  This program is distributed in the hope that it will be useful,
 **  but WITHOUT ANY WARRANTY; without even the implied warranty of
 **  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 **  GNU General Public License for more details.
 **
 **  You should have received a copy of the GNU General Public License
 **  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 **/

#ifndef __PROGRAMSYMBOLS_H
#define __PROGRAMSYMBOLS_H

#include <functional>

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

class QTextDocument;

// Something the program itself defines: a label, a function or subroutine,
// a record type or a variable - in the program or in a file it INCLUDEs.
struct ProgramSymbol {
	enum Kind { Label, Function, Subroutine, Variable, RecordType };
	Kind kind = Variable;
	QString name;			// as first written; BASIC256 names ignore case
	QStringList params;		// functions and subroutines ("ref(a)" kept as written)
	QString summary;		// from the comment written just above a function or subroutine
	QString file;			// "" = the program being edited, else the included file's full path
	int line = 0;			// 1-based, in that file
	int endLine = 0;		// functions, subroutines and record types: their END line, 0 if it is missing
	QStringList fields;		// record types: the field names, as written
	QString recordType;		// variables: the record type given in DIM ... AS or by Type(), "" = not known
	QString scope;			// variables: the function or subroutine they belong to, "" = main program
	bool global = false;	// variables named in a GLOBAL statement
	bool assigned = false;	// variables: seen being given a value (=, +=, FOR, INPUT, DIM...)
	bool array = false;		// variables: seen with [ ] or in DIM
};

// Index of what a program defines, for completion, hints and diagnostics.
// It follows the document, rescanning shortly after typing stops, and reads
// the files the program INCLUDEs, found the way the lexer finds them.
//
// The scan is a line scanner on top of CodeTokenizer, not the parser, so it
// copes with half-typed code and never touches the interpreter's state.
class ProgramSymbols : public QObject {
	Q_OBJECT

public:
	explicit ProgramSymbols(QTextDocument *doc, QObject *parent = nullptr);

	// asked at every scan for the folder the program is in, so INCLUDE "x.kbs"
	// can be found ("" = not saved yet)
	void setFolderProvider(std::function<QString()> provider) { m_folderOf = provider; }

	// scan now instead of waiting for the timer
	void refresh();

	const QVector<ProgramSymbol> &symbols() const { return m_symbols; }

	// included files, resolved, in the order they are first included
	const QStringList &includedFiles() const { return m_included; }

	// function or subroutine of the program being edited that line (1-based)
	// lies in, "" for the main program
	QString scopeAt(int line) const;

	// what a program can use at that line of the program being edited: every
	// label, function and subroutine, and the variables of that scope (inside
	// a function: its own, its parameters and the globals)
	QVector<ProgramSymbol> visibleAt(int line) const;

	// --- the scanner itself, usable without a document ---------------------

	// symbols of one file's text; file is stored in each symbol. includeNames
	// receives the names of the files it INCLUDEs, in order.
	static QVector<ProgramSymbol> scanText(const QString &text, const QString &file,
		QStringList *includeNames = nullptr);

	// full path of INCLUDE "name" for a program in programFolder, "" if not found:
	// the program's folder, then the executable's folder, then Modules/ beside it
	static QString resolveInclude(const QString &name, const QString &programFolder);

signals:
	void updated();

private slots:
	void rescan();

private:
	struct Cached {
		QDateTime modified;
		QVector<ProgramSymbol> symbols;
		QStringList includes;
	};
	const Cached *scanFile(const QString &path);

	QTextDocument *m_doc;
	QTimer m_timer;
	std::function<QString()> m_folderOf;
	QVector<ProgramSymbol> m_symbols;
	QStringList m_included;
	QHash<QString, Cached> m_cache;
};

#endif	// __PROGRAMSYMBOLS_H
