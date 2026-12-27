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

#ifndef __INCLUDERESOLVER_H
#define __INCLUDERESOLVER_H

// Where an INCLUDE "name" is looked for. The lexer (LEX/basicParse.l) is
// generated C, so this is its C interface; the work is done in C++ with Qt's
// path handling (IncludeResolver.cpp).
//
// Two modes, chosen per compile by basic256_include_begin():
//   legacy  - no project, or the file being compiled is not inside the active
//             project: exactly the search single-file programs have always
//             had (the current folder, then bundledIncludeFolders()).
//   project - the file is inside BasicProject::active(): names are relative to
//             the project root, then its modules folder, then the bundled
//             library; each file is included once.

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Called by the C++ side right before basicParse(). sourceFileUtf8 is the absolute
   path of the program being compiled, or NULL/"" for an unsaved buffer. */
void basic256_include_begin(const char *sourceFileUtf8);

/* Open an include. Returns a FILE* or NULL.
   *keyOut  receives a malloc'd UTF-8 name used for include_filenames[] (file numbering
            and error messages). The lexer owns and frees it, as it does today.
   *skipOut is set to 1 when the file was already included and include-once applies:
            the function returns NULL, but this is NOT an error.
   *caseWarnOut is set to 1 when the file was found but the spelling's letter case
            differs from the name on disk. */
FILE *basic256_open_include(const char *nameUtf8, const char *execPathUtf8,
                            char **keyOut, int *skipOut, int *caseWarnOut);

#ifdef __cplusplus
}

#include <QStringList>

// The folders searched for an INCLUDE after the program's own, in order: the
// executable's folder and the places the bundled module library may be. Also
// used by the editor, so that it finds the same files as a run.
QStringList bundledIncludeFolders(const QString &execPath);
#endif

#endif	// __INCLUDERESOLVER_H
