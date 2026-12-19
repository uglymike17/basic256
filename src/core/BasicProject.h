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

#ifndef __BASICPROJECT_H
#define __BASICPROJECT_H

#include <memory>

#include <QCoreApplication>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

// A project is a folder with a project.json manifest in its root. Every path
// a program in it uses -- INCLUDE, IMGLOAD, OPEN, SOUNDLOAD... -- is relative
// to that folder (the project root), wherever the program was started from.
//
// The manifest does not list files: the folder is the truth, so nothing here
// caches the file tree. IDE state (open tabs, the active one) is kept in
// QSettings, not in project.json, so that a project under version control
// does not change every time somebody opens it.
//
// QtCore only (no widgets): the interpreter, the live check and the command
// line all use it.

#define BASICPROJECT_FORMATVERSION 1
#define BASICPROJECT_MANIFEST "project.json"
#define BASICPROJECT_FORMAT "basic256-project"

class BasicProject {
	Q_DECLARE_TR_FUNCTIONS(BasicProject)

public:
	// folderOrManifest: a folder containing project.json, or the path of project.json.
	// Returns nullptr and fills *error (translated, one line) on failure.
	// Non-fatal problems are appended to *warnings.
	static std::unique_ptr<BasicProject> load(const QString &folderOrManifest,
	                                          QString *error, QStringList *warnings = nullptr);

	// True if path is a folder containing project.json, or a file named project.json.
	static bool isProjectPath(const QString &path);
	// The project's name as the Recent Projects menu shows it, without the
	// checks load() makes (a project whose main has gone is still listed):
	// the manifest's "name", else the folder name; "" when path is no project.
	static QString nameOf(const QString &folderOrManifest);

	QString root() const;            // canonical absolute path, no trailing '/'
	QString manifestPath() const;    // root + "/project.json"
	QString name() const;
	QString mainRelative() const;    // as in the manifest, e.g. "main.kbs"
	QString mainFile() const;        // absolute
	QString folder(const QString &role) const;   // absolute; role = "modules" | "assets" | "docs"

	bool    contains(const QString &absPath) const;   // canonical compare, case rules as FileSecurity
	QString relative(const QString &absPath) const;   // '/'-separated, relative to root

	QJsonObject manifest() const;
	void    setManifestValue(const QString &key, const QJsonValue &v);   // marks dirty
	bool    isDirty() const;
	bool    save(QString *error);                                         // QSaveFile
	// Read project.json again (edited in a tab) and check it as load() does,
	// keeping this object, so every pointer to it stays good. On failure
	// *error says why and the manifest in memory is left as it was.
	bool    reload(QString *error);

	// The project the interpreter and live check resolve paths against.
	// Owned by the caller (MainWindow); this is a non-owning pointer.
	// GUI thread only: set it before compiling and do not change it while a program runs.
	static void setActive(const BasicProject *p);
	static const BasicProject *active();

	// The same path rules main and folders.* follow in the manifest: relative,
	// '/'-separated, no ".." segment, not absolute and no drive letter.
	static bool isValidRelativePath(const QString &p);

	// New projects (File > New Project). nameProblem() is "" for a name that may
	// be used as a project and folder name, otherwise the reason it may not, as a
	// sentence for the dialog's live message. create() makes parentDir/name from
	// the template in :/templates/<templateId> and returns the new root, or ""
	// with *error set -- having removed everything it made.
	static QString nameProblem(const QString &name);
	// CON, PRN, AUX, NUL, COM1-9 or LPT1-9 in any case: names Windows will
	// not give a file or folder. baseName is the part before the first dot.
	static bool isReservedName(const QString &baseName);
	static QString create(const QString &parentDir, const QString &name,
	                      const QString &templateId, QString *error);

	// absPath canonicalised as far as the file system allows: a file that does
	// not exist yet (a Save As target) is resolved through its folder.
	// A name for this project's IDE state in the settings (open tabs and so
	// on, kept out of project.json so the folder's git history stays clean):
	// the SHA-1 of the root, case-folded where the file system ignores case,
	// so the same folder always finds the same state.
	QString stateKey() const;

	static QString canonical(const QString &absPath);
	// true where the file system ignores the case of names (Windows, macOS):
	// the one rule samePath(), contains() and the Project window all follow
	static bool caseInsensitiveFs();
	// a and b name the same file: canonical paths, the platform's case rule
	static bool samePath(const QString &a, const QString &b);

private:
	BasicProject() = default;
	// load()'s and reload()'s reading and checking of root/project.json
	static bool readManifest(const QString &root, QJsonObject *manifest,
	                         QString *error, QStringList *warnings);

	QString m_root;
	QJsonObject m_manifest;
	bool m_dirty = false;

	static const BasicProject *s_active;
};

#endif	// __BASICPROJECT_H
