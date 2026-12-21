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

#ifndef __PROJECTFILEOPS_H
#define __PROJECTFILEOPS_H

#include <functional>

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

class BasicProject;

// What the Project window does to the files of a project, in one place and
// without a single dialog, so the rules (names, case, the trash) are the same
// for every menu item and drop, and can be tested on their own
// (tests/ProjectFileOpsTest.cpp).
//
// Every operation takes the project it works in, and refuses a target that
// is not inside its folder: a source to copy may be anywhere, but nothing is
// ever written, moved or deleted outside the project. project.json and the
// project folder itself are never renamed, moved or deleted.
//
// Names compare as the file system does (BasicProject::caseInsensitiveFs()):
// on Windows and macOS Physics.kbs and physics.kbs are the same file.
//
// QtCore only.
namespace ProjectFileOps {

	// What a file is, by its extension: the Project window's icons, its
	// double-click and where Add Existing Files puts a file all ask this.
	// Text is md, txt, csv, json, ini and xml, or any extension whose MIME
	// type is a kind of text/plain.
	enum class Kind { Folder, Program, Image, Sound, Text, Other };
	Kind kindOf(const QString &path);

	// "" when name may be given to a new or renamed file or folder,
	// otherwise the reason it may not, as a sentence for the dialog
	QString validateName(const QString &name);
	// dir already holds an entry called name, by the file system's case rule
	bool existsLike(const QString &dir, const QString &name);
	// name, or the first of "name (2).ext", "name (3).ext"... that dir does
	// not hold yet
	QString uniqueName(const QString &dir, const QString &name);

	// What to do when a copy or move finds the name taken in the target
	enum class Choice { Replace, KeepBoth, Skip, Cancel };
	using ConflictPolicy = std::function<Choice(const QString &existingPath)>;

	struct Result {
		bool ok = true;
		QString error;					// translated, when !ok
		bool cancelled = false;			// a ConflictPolicy said Cancel
		// every FILE moved or renamed, old absolute path -> new one; a
		// folder's files are listed one by one, so each open tab can follow
		QHash<QString, QString> moved;
		QStringList created;			// what now exists that did not before
		QStringList removed;			// what moveToTrash()/removePermanently() took away
	};

	// a new file with content, its folder made if need be; never overwrites
	Result createFile(const BasicProject &project, const QString &path, const QByteArray &content);
	Result createFolder(const BasicProject &project, const QString &path);
	// copies (folders with everything in them) into targetDir; the sources
	// are left where they are
	Result copyInto(const BasicProject &project, const QStringList &sources, const QString &targetDir,
	                const ConflictPolicy &policy);
	// moves files and folders of the project into another of its folders
	Result move(const BasicProject &project, const QStringList &sources, const QString &targetDir,
	            const ConflictPolicy &policy);
	// a new name in the same folder; a change of case only works too
	Result rename(const BasicProject &project, const QString &path, const QString &newName);
	// stops at the first that fails, with error naming it; removed lists the
	// ones that went
	Result moveToTrash(const BasicProject &project, const QStringList &paths);
	Result removePermanently(const BasicProject &project, const QStringList &paths);

}

#endif	// __PROJECTFILEOPS_H
