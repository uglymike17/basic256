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

#ifndef __PROGRAMCHECK_H
#define __PROGRAMCHECK_H

#include <QString>
#include <QVector>

// A compile warning or error found by running the real lexer and parser over
// a program without running it - the editor's live check.
struct CompileMessage {
	bool error = false;
	QString file;		// "" = the program itself, else the included file as written
	int line = 0;		// 1-based, in that file
	int byteColumn = 0;	// UTF-8 bytes up to the end of the token the parser stopped at; 0 = unknown
	QString text;		// as a real run reports it, without "COMPILE ERROR on line n:"
};

namespace ProgramCheck {
	// Compile code as if it were run from folder (so its INCLUDEs are found),
	// then throw the result away. The parser keeps everything in globals that
	// a running or paused program is using, so this must only be called on the
	// GUI thread while no program is running or being debugged - RunController
	// compiles on that thread and the interpreter frees those globals before it
	// reports the run finished.
	// sourceFile is the program's own path ("" = not saved yet); inside the
	// active project its INCLUDEs are looked for the way a project run does.
	QVector<CompileMessage> compile(const QString &code, const QString &folder,
		const QString &sourceFile = QString());
}

#endif	// __PROGRAMCHECK_H
