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

#include <QCoreApplication>
#include <QDir>

#include "CompileErrors.h"
#include "IncludeResolver.h"
#include "Interpreter.h"
#include "ProgramCheck.h"

extern "C" {
	extern int basicParse(char *);
	extern int initializeBasicParse();
	extern void freeBasicParse();
	extern char *include_filenames[];
	extern char *include_exec_path;
	extern int linenumber;
	extern int column;
	extern char *lexingfilename;
	extern int numparsewarnings;
	extern int parsewarningtable[];
	extern int parsewarningtablelinenumber[];
	extern int parsewarningtablecolumn[];
	extern int parsewarningtablelexingfilenumber[];
}

QVector<CompileMessage> ProgramCheck::compile(const QString &code, const QString &folder,
		const QString &sourceFile) {
	QVector<CompileMessage> out;

	// INCLUDE "x.kbs" is opened relative to the current folder, as in a run
	const QString saved = QDir::currentPath();
	if (!folder.isEmpty() && QDir(folder).exists()) QDir::setCurrent(folder);

	if (initializeBasicParse() == 0) {
		static QByteArray execPath = QCoreApplication::applicationDirPath().toUtf8();
		include_exec_path = execPath.data();
		basic256_include_begin(sourceFile.toUtf8().constData());
		QByteArray text = (code + QLatin1Char('\n')).toUtf8();
		const int result = basicParse(text.data());

		for (int i = 0; i < numparsewarnings; i++) {
			CompileMessage m;
			m.error = false;
			if (parsewarningtablelexingfilenumber[i] != 0)
				m.file = QString::fromUtf8(include_filenames[parsewarningtablelexingfilenumber[i]]);
			m.line = parsewarningtablelinenumber[i];
			m.byteColumn = parsewarningtablecolumn[i];
			m.text = Interpreter::compileWarningText(parsewarningtable[i]);
			out.append(m);
		}
		if (result != COMPERR_NONE) {
			CompileMessage m;
			m.error = true;
			m.file = lexingfilename ? QString::fromUtf8(lexingfilename) : QString();
			m.line = linenumber;
			m.byteColumn = column;
			m.text = Interpreter::compileErrorText(result, column);
			out.append(m);
		}
		freeBasicParse();
	}

	QDir::setCurrent(saved);
	return out;
}
