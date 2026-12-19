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

#ifndef __PROGRAMDIAGNOSTICS_H
#define __PROGRAMDIAGNOSTICS_H

#include <functional>

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include "ProgramCheck.h"
#include "ProgramSymbols.h"

class QTextDocument;

// Something wrong with the program, found while it is being edited.
struct Diagnostic {
	bool error = true;		// false = a warning
	int line = 0;			// 1-based
	int start = 0;			// column of what is underlined
	int length = 0;			// 0 = the whole line's text
	QString text;
};

namespace CodeDiagnostics {
	// the real parser's messages placed on the program's lines; a message from
	// an included file goes on the INCLUDE line that brings it in
	QVector<Diagnostic> fromCompile(const QVector<CompileMessage> &messages, const QStringList &lines);

	// what the parser leaves to the run: GOTO, GOSUB and ONERROR to a label
	// that does not exist, CALL of something that is not a subroutine, a call
	// of a function nobody defines or whose module is not included, and a
	// function or subroutine given the wrong number of arguments
	QVector<Diagnostic> checkNames(const QStringList &lines, const QVector<ProgramSymbol> &symbols);
}

// The editor's live check: shortly after typing stops, the program's names
// are checked and - when no program is running - it is compiled with the
// real parser. The editor underlines what is found.
class ProgramDiagnostics : public QObject {
	Q_OBJECT

public:
	ProgramDiagnostics(QTextDocument *doc, ProgramSymbols *symbols, QObject *parent = nullptr);

	// asked before every compile: false while a program runs or is being debugged
	void setCompileAllowed(std::function<bool()> allowed) { m_allowed = allowed; }
	// the folder INCLUDEs are found in ("" = not saved yet)
	void setFolderProvider(std::function<QString()> provider) { m_folderOf = provider; }
	// the program's own file ("" = not saved yet), which decides whether its
	// INCLUDEs are looked for the way a project run does
	void setSourceProvider(std::function<QString()> provider) { m_sourceOf = provider; }

	const QVector<Diagnostic> &diagnostics() const { return m_diagnostics; }
	// the one covering column of line (1-based), or null
	const Diagnostic *at(int line, int column) const;
	// the first one on line, or null
	const Diagnostic *onLine(int line) const;

public slots:
	// check again soon (after the document changed, or a run ended)
	void schedule();
	// check now
	void refresh();

signals:
	void updated();

private:
	QTextDocument *m_doc;
	ProgramSymbols *m_symbols;
	QTimer m_timer;
	std::function<bool()> m_allowed;
	std::function<QString()> m_folderOf;
	std::function<QString()> m_sourceOf;
	QVector<Diagnostic> m_diagnostics;
};

#endif	// __PROGRAMDIAGNOSTICS_H
