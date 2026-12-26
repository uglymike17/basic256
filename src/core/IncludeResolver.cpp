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

#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <share.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QString>
#include <QStringList>

#include "BasicProject.h"
#include "IncludeResolver.h"

// Per-compile state. Compiles only ever happen on the GUI thread --
// Interpreter::compileProgram() is called from RunController::startRun() and
// startDebug(), and ProgramCheck::compile() from the live check's timer -- and
// never two at once (the parser itself lives in C globals), so plain file
// statics need no locking. If compiling ever moves off the GUI thread this has
// to move with the parser's own globals.
static bool s_projectMode = false;
static QString s_root;					// canonical project root
static QString s_modules;				// the project's modules folder
static QSet<QString> s_included;		// normalised canonical paths, for include-once

// Windows and macOS file systems ignore letter case, so two spellings of one
// file must count as one for include-once. (The same rule as BasicProject and
// FileSecurity.)
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#define B256_CASE_INSENSITIVE_FS 1
static const Qt::CaseSensitivity s_cs = Qt::CaseInsensitive;
static QString normalised(const QString &canonicalPath) { return canonicalPath.toLower(); }
#else
static const Qt::CaseSensitivity s_cs = Qt::CaseSensitive;
static QString normalised(const QString &canonicalPath) { return canonicalPath; }
#endif

// _wfopen on Windows: plain fopen() there takes the ANSI code page, so an
// INCLUDE of a file (or from a folder) with letters outside it -- "Démo Été"
// on a non-Western system, any Cyrillic or Devanagari name everywhere -- could
// never be opened. The lexer hands us UTF-8, which _wfopen takes after
// conversion. Elsewhere the file system's own encoding is what QFile uses.
static FILE *openFile(const QString &path) {
#ifdef Q_OS_WIN
	// _wfsopen with _SH_DENYNO shares the file the way fopen() does (the
	// _s variants open it exclusively for writing)
	return _wfsopen(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(path).utf16()), L"r", _SH_DENYNO);
#else
	return fopen(QFile::encodeName(path).constData(), "r");
#endif
}

static char *mallocUtf8(const QString &s) {
	const QByteArray b = s.toUtf8();
	char *r = (char *)malloc(b.size() + 1);
	if (r) memcpy(r, b.constData(), b.size() + 1);
	return r;
}

#ifdef B256_CASE_INSENSITIVE_FS
// True when a part of written (a path relative to base, as the program spelt
// it) differs in letter case from the entry on disk. Such a program works here
// but fails on Linux, a Raspberry Pi and in the browser, where the file system
// tells "Physics.kbs" from "physics.kbs". Every folder named in the INCLUDE is
// checked, not only the file name: "modules/x.kbs" against a Modules folder
// fails on Linux just the same.
static bool caseDiffers(const QString &base, const QString &written) {
	QDir dir(base);
	const QStringList parts = written.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	for (const QString &part : parts) {
		if (part == QLatin1String(".") || part == QLatin1String("..")) {
			if (!dir.cd(part)) return false;
			continue;
		}
		const QStringList entries = dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
		bool found = false;
		for (const QString &e : entries) {
			if (e.compare(part, Qt::CaseInsensitive) == 0) {
				if (e != part) return true;
				found = true;
				break;
			}
		}
		if (!found || !dir.cd(part)) return false;	// the last part is the file itself
	}
	return false;
}
#endif

extern "C" void basic256_include_begin(const char *sourceFileUtf8) {
	s_included.clear();
	s_projectMode = false;
	s_root.clear();
	s_modules.clear();

	const QString source = sourceFileUtf8 ? QString::fromUtf8(sourceFileUtf8) : QString();
	const BasicProject *project = BasicProject::active();
	if (!project || source.isEmpty() || !project->contains(source)) return;

	s_projectMode = true;
	s_root = project->root();
	s_modules = project->folder(QStringLiteral("modules"));
	// the program itself counts as included, so a module that includes it back
	// does nothing instead of compiling it a second time
	s_included.insert(normalised(BasicProject::canonical(source)));
}

QStringList bundledIncludeFolders(const QString &execPath) {
	QStringList folders;
	// The bundled module library ships next to the executable (see the
	// packaging scripts and BASIC256.nsi). This lets a program pull in a
	// shipped module by bare name -- e.g. include "math.kbs" -- from anywhere,
	// not only when it sits beside the module file.
	if (!execPath.isEmpty()) folders << execPath << execPath + QStringLiteral("/Modules");
#ifdef BASIC256_DATADIR
	// A system-wide install keeps it in the data directory instead; the path
	// is set by CMakeLists.txt.
	folders << QStringLiteral(BASIC256_DATADIR "/Modules");
#endif
#ifdef __EMSCRIPTEN__
	// Browser build: there is no executable folder to be next to. Modules/
	// is baked into the virtual filesystem at a fixed /Modules by the
	// --embed-file link option (CMakeLists.txt, EMSCRIPTEN block), so look
	// there by absolute path rather than trusting what applicationDirPath()
	// reports under Emscripten. Keeps "include \"math.kbs\"" meaning the
	// same thing in the browser as it does on the desktop.
	folders << QStringLiteral("/Modules");
#endif
	return folders;
}

// The search single-file programs have always had, in the same order and with
// the name stored exactly as written. Kept separate from the project search
// below so that it plainly cannot change.
static FILE *openLegacy(const char *nameUtf8, const char *execPathUtf8, char **keyOut) {
	const QString name = QString::fromUtf8(nameUtf8);
	const QString exec = execPathUtf8 ? QString::fromUtf8(execPathUtf8) : QString();

	// 1. relative to the current folder (the program's own, set by the caller)
	FILE *f = openFile(name);
	// 2. the executable's folder and the bundled module library
	if (!f) {
		const QStringList folders = bundledIncludeFolders(exec);
		for (const QString &folder : folders) {
			f = openFile(folder + QLatin1Char('/') + name);
			if (f) break;
		}
	}
	if (f) {
		// byte for byte what the program wrote, as the lexer stored it before
		const size_t n = strlen(nameUtf8) + 1;
		*keyOut = (char *)malloc(n);
		if (*keyOut) memcpy(*keyOut, nameUtf8, n);
	}
	return f;
}

extern "C" FILE *basic256_open_include(const char *nameUtf8, const char *execPathUtf8,
                                       char **keyOut, int *skipOut, int *caseWarnOut) {
	*keyOut = NULL;
	*skipOut = 0;
	*caseWarnOut = 0;
	if (!nameUtf8) return NULL;

	if (!s_projectMode) return openLegacy(nameUtf8, execPathUtf8, keyOut);

	// Project mode: every name starts at the project root -- one rule for
	// INCLUDE and for assets alike, whichever file the INCLUDE is in. The
	// modules folder comes second so that include "physics.kbs" finds
	// Modules/physics.kbs; the bundled library comes after the project, so a
	// project module of the same name shadows it, which is intended.
	const QString name = QString::fromUtf8(nameUtf8);
	const QString exec = execPathUtf8 ? QString::fromUtf8(execPathUtf8) : QString();

	QStringList bases;
	if (QDir::isAbsolutePath(name)) {
		bases << QString();
	} else {
		bases << s_root << s_modules;
		bases << bundledIncludeFolders(exec);
	}

	for (const QString &base : bases) {
		// ".." is allowed (a project may share code with a sibling folder);
		// cleanPath() resolves it against the base
		const QString candidate = base.isEmpty() ? QDir::cleanPath(name)
			: QDir::cleanPath(base + QLatin1Char('/') + name);
		const QFileInfo fi(candidate);
		if (!fi.isFile()) continue;

		const QString canonicalPath = BasicProject::canonical(fi.absoluteFilePath());
#ifdef B256_CASE_INSENSITIVE_FS
		if (!base.isEmpty() && caseDiffers(base, name)) *caseWarnOut = 1;
#endif
		// include-once: a file already in this compile (or the program itself)
		// is skipped, which also turns an include cycle into nothing at all
		// instead of COMPERR_INCLUDEDEPTH
		const QString key = normalised(canonicalPath);
		if (s_included.contains(key)) {
			*skipOut = 1;
			return NULL;
		}

		FILE *f = openFile(canonicalPath);
		if (!f) continue;
		s_included.insert(key);

		// errors then read "in included file 'Modules/physics.kbs'"; a file
		// outside the project is named by its full path
		const bool inside = canonicalPath.startsWith(s_root + QLatin1Char('/'), s_cs);
		*keyOut = mallocUtf8(inside ? QDir(s_root).relativeFilePath(canonicalPath) : canonicalPath);
		return f;
	}
	return NULL;
}
