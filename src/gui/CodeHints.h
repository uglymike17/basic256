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

#ifndef __CODEHINTS_H
#define __CODEHINTS_H

#include <QString>
#include <QVector>

#include "ProgramSymbols.h"

struct LanguageEntry;

// What the editor's parameter hints and hover tips say, worked out without
// widgets so it can be tested on its own. CodeHinter shows it.

// The call the cursor is in the arguments of: "abs(x|", "rect 1, 2|",
// "call draw(a, |".
struct CallSite {
	bool valid = false;
	QString name;			// as written
	int nameStart = 0;		// column of the name
	int argIndex = 0;		// 0-based: which argument the cursor is in
	bool brackets = false;	// "name(" rather than "name arg, arg"
	const LanguageEntry *entry = nullptr;	// language keyword or module function; null for the program's own
};

namespace CodeHints {
	// the call whose arguments column of line lies in, if any
	CallSite callAt(const QString &line, int column);

	// Rich text for the parameter hint: the way of writing the call that fits
	// best with the current argument in bold, its summary, and the other
	// ways in grey. "" when nothing is known about the name.
	QString signatureHtml(const CallSite &call, const QVector<ProgramSymbol> &visible);

	// Rich text for the mouse resting on column of line (1-based lineNo):
	// a keyword, constant or function's syntax and summary, or what the
	// program's own label, function, subroutine or variable is. "" if none.
	QString hoverHtml(const QString &line, int column, int lineNo,
		const QVector<ProgramSymbol> &visible, int *start = nullptr, int *length = nullptr);
}

#endif	// __CODEHINTS_H
