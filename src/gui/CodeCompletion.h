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

#ifndef __CODECOMPLETION_H
#define __CODECOMPLETION_H

#include <QString>
#include <QVector>

#include "ProgramSymbols.h"

// What the editor's completion list is made of, worked out without any
// widgets so it can be tested on its own. CodeCompleter shows the list.

// Where in a line the cursor is, as far as completion cares.
struct CompletionContext {
	enum Where {
		None,			// in a comment or a string, after a number, naming a new function...
		Statement,		// where a statement may start: line start, after ':' THEN ELSE DO or a label
		Expression,		// anywhere else in a statement
		Label,			// after GOTO or GOSUB
		Subroutine,		// after CALL
		LabelOrSubroutine,	// after ONERROR
		Variable,		// after NEXT, GLOBAL or REDIM
		Field,			// after "name." or "name[i].": a field of a record
		TypeName		// after DIM ... AS or REDIM ... AS: a record type
	};
	Where where = None;
	int prefixStart = 0;	// column where the word being typed starts
	QString prefix;			// the word typed so far (may be empty)
	QString owner;			// Field: the variable before the dot ("" when it is itself a field)
	QString indent;			// the line's leading blanks, for snippets
};

struct CompletionItem {
	enum Kind {
		Keyword, Statement, Function, Constant, Operator, Snippet,
		UserFunction, UserSubroutine, Label, Variable, RecordType, Field
	};
	Kind kind = Keyword;
	QString key;		// what the typed prefix is matched against
	QString text;		// shown in the list
	QString detail;		// shown dimmed after it: what it is, or which module it comes from
	QString tooltip;	// syntax and summary
	QString summary;	// one line for the status bar
	QString insert;		// replaces the prefix; for a snippet, the body with ${n:...} marks
	int caret = -1;		// where the cursor goes in insert, -1 = at its end
};

namespace CodeCompletion {
	// context at column of line
	CompletionContext contextAt(const QString &line, int column);

	// Everything that fits the context, sorted by key ignoring case; the caller
	// narrows it down to what starts with the prefix. visible is what
	// ProgramSymbols::visibleAt() gives for the line (1-based) being edited.
	QVector<CompletionItem> candidates(const CompletionContext &ctx,
		const QVector<ProgramSymbol> &visible, int line);

	// The text to put in place of the prefix, with a snippet's marks resolved
	// and later lines indented like the first. selStart/selLength say what to
	// select afterwards (selLength 0 = just place the cursor at selStart).
	struct Expansion {
		QString text;
		int selStart = 0;
		int selLength = 0;
	};
	Expansion expand(const CompletionItem &item, const CompletionContext &ctx);
}

#endif	// __CODECOMPLETION_H
