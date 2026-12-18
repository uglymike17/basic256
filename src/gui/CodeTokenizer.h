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

#ifndef __CODETOKENIZER_H
#define __CODETOKENIZER_H

#include <QString>
#include <QVector>

struct LanguageEntry;

// Splits one line of a program into the pieces the editor cares about, in
// the same way LEX/basicParse.l does: the longest match wins (so "endif",
// "end if" and "end	 if" are one keyword, and "circlex" or "mid$" are
// variables), "name:" at the start of a line is a label unless the name is a
// statement that may stand alone ("cls:"), "rem" and "#" start a comment, and
// a string ends on the same line or is not a string.
//
// The highlighter colours these tokens and F1 looks up the one under the
// cursor, so the two always agree on what a word is.
struct CodeToken {
	enum Type { Keyword, Constant, Module, Operator, Identifier, Label, Number, String, Comment };
	Type type;
	int start;
	int length;
	const LanguageEntry *entry;		// Keyword, Constant, Module, Operator; otherwise null
};

namespace CodeTokenizer {
	// Tokens in order. Blanks and punctuation are left out, and so are the
	// one-character operators the language metadata does not describe (+ - * /
	// = < > ( ) ,); the others ("+=", ">=", "\", "|") are Operator tokens.
	//
	// typeBody carries the state of a record declaration from line to line:
	// between "type Name" and "end type" every word is a field name, as in the
	// lexer's TYPEBODY state. Pass it in set when the line starts inside a
	// declaration; it comes back set when the line ends inside one. Without
	// it each line is read on its own.
	QVector<CodeToken> tokenize(const QString &line, bool *typeBody = nullptr);

	// The token under (or ending at) column, or one with length 0 if none.
	CodeToken tokenAt(const QString &line, int column);
}

#endif	// __CODETOKENIZER_H
