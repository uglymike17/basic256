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
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRandomGenerator>

#include "BasicProject.h"
#include "ProjectFileOps.h"

namespace ProjectFileOps {

// a class only so lupdate files the messages under one context
struct Tr {
	Q_DECLARE_TR_FUNCTIONS(ProjectFileOps)
};

static Qt::CaseSensitivity fsCase() {
	return BasicProject::caseInsensitiveFs() ? Qt::CaseInsensitive : Qt::CaseSensitive;
}

static QString native(const QString &path) {
	return QDir::toNativeSeparators(path);
}

// child is inside folder (not folder itself), by canonical paths and case rule
static bool isUnder(const QString &child, const QString &folder) {
	return BasicProject::canonical(child).startsWith(BasicProject::canonical(folder) + QLatin1Char('/'), fsCase());
}

// project.json and the project folder itself: never renamed, moved or deleted
static QString protectedProblem(const BasicProject &project, const QString &path) {
	if (BasicProject::samePath(path, project.manifestPath()))
		return Tr::tr("project.json holds the project's settings and cannot be renamed, moved or deleted.");
	if (BasicProject::samePath(path, project.root()))
		return Tr::tr("The project folder itself cannot be renamed, moved or deleted here.");
	return QString();
}

static QString outsideProblem(const QString &path) {
	return Tr::tr("%1 is not inside the project folder.").arg(native(path));
}

// every file below folder (hidden ones too: they move with it)
static QStringList filesUnder(const QString &folder) {
	QStringList files;
	QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
	while (it.hasNext()) files << it.next();
	return files;
}

// what moving or renaming from to to does to each file, for Result::moved
static void mapMoved(const QString &from, const QString &to, QHash<QString, QString> *moved) {
	const QString src = BasicProject::canonical(from);
	if (QFileInfo(src).isDir()) {
		for (const QString &f : filesUnder(src)) moved->insert(f, to + f.mid(src.size()));
	} else {
		moved->insert(src, to);
	}
}

static bool removeAny(const QString &path) {
	const QFileInfo fi(path);
	if (fi.isDir() && !fi.isSymLink()) return QDir(path).removeRecursively();
	return QFile::remove(path);
}

static bool copyAny(const QString &from, const QString &to, QString *error) {
	const QFileInfo fi(from);
	if (!fi.isDir()) {
		if (QFile::copy(from, to)) return true;
		*error = Tr::tr("Unable to copy %1 to %2.").arg(native(from), native(to));
		return false;
	}
	if (!QDir().mkpath(to)) {
		*error = Tr::tr("Unable to create the folder %1.").arg(native(to));
		return false;
	}
	const QFileInfoList entries = QDir(from).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
	for (const QFileInfo &e : entries) {
		if (!copyAny(e.absoluteFilePath(), to + QLatin1Char('/') + e.fileName(), error)) return false;
	}
	return true;
}

// QDir::rename() moves a file or folder within one drive; across drives (or
// file systems) it fails, and the move becomes a copy and a delete
static bool moveAny(const QString &from, const QString &to, QString *error) {
	if (QDir().rename(from, to)) return true;
	if (!copyAny(from, to, error)) {
		removeAny(to);
		return false;
	}
	if (!removeAny(from)) {
		*error = Tr::tr("%1 was copied to %2 but could not be removed from where it was.").arg(native(from), native(to));
		return false;
	}
	return true;
}

Kind kindOf(const QString &path) {
	const QFileInfo fi(path);
	if (fi.isDir()) return Kind::Folder;
	const QString ext = fi.suffix().toLower();
	if (ext == QLatin1String("kbs")) return Kind::Program;
	static const QStringList images = { "png", "jpg", "jpeg", "gif", "bmp", "svg", "webp" };
	static const QStringList sounds = { "wav", "mp3", "ogg", "flac", "m4a" };
	static const QStringList texts = { "md", "txt", "csv", "json", "ini", "xml" };
	if (images.contains(ext)) return Kind::Image;
	if (sounds.contains(ext)) return Kind::Sound;
	if (texts.contains(ext)) return Kind::Text;
	if (ext.isEmpty()) return Kind::Other;
	// By the extension only: the tree asks for every row it paints, and
	// reading each file's first bytes for that would make it crawl.
	static const QMimeDatabase db;
	if (db.mimeTypeForFile(fi, QMimeDatabase::MatchExtension).inherits(QStringLiteral("text/plain")))
		return Kind::Text;
	return Kind::Other;
}

QString validateName(const QString &name) {
	// Stricter than any one system needs, because a project is meant to be
	// copied between them: what Windows refuses is refused everywhere.
	// BasicProject::nameProblem() (project names) shares the reserved names;
	// the rest of its rules (no dots, 64 characters) are for folders a
	// student names once, and would not let a file be called physics.kbs.
	if (name.isEmpty()) return Tr::tr("Type a name.");
	if (name.size() > 128) return Tr::tr("The name can be at most 128 characters long.");
	for (const QChar c : name) {
		if (c.unicode() < 0x20 || c.unicode() == 0x7f) return Tr::tr("The name cannot contain control characters.");
	}
	static const QString forbidden = QStringLiteral("/\\:*?\"<>|");
	for (const QChar c : name) {
		if (forbidden.contains(c))
			return Tr::tr("The name cannot contain any of these characters: %1").arg(QStringLiteral("/ \\ : * ? \" < > |"));
	}
	if (name.startsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char(' ')))
		return Tr::tr("The name cannot start or end with a space.");
	// a leading dot hides the file; Windows silently drops a trailing one
	if (name.startsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char('.')))
		return Tr::tr("The name cannot start or end with a dot.");
	if (BasicProject::isReservedName(name.section(QLatin1Char('.'), 0, 0)))
		return Tr::tr("'%1' is a reserved name on Windows; choose another.").arg(name);
	return QString();
}

bool existsLike(const QString &dir, const QString &name) {
	// The listing, not QFileInfo::exists(): on Linux a name that differs only
	// in case is another file, and on Windows asking the file system would
	// answer for the other spelling without saying so.
	const QStringList entries = QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
	for (const QString &e : entries) {
		if (e.compare(name, fsCase()) == 0) return true;
	}
	return false;
}

QString uniqueName(const QString &dir, const QString &name) {
	if (!existsLike(dir, name)) return name;
	// "sound.wav" -> "sound (2).wav"; a folder or a name without an
	// extension just gets the number
	const int dot = name.lastIndexOf(QLatin1Char('.'));
	const bool hasExt = dot > 0 && !QFileInfo(dir + QLatin1Char('/') + name).isDir();
	const QString base = hasExt ? name.left(dot) : name;
	const QString ext = hasExt ? name.mid(dot) : QString();
	for (int n = 2; ; n++) {
		const QString candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
		if (!existsLike(dir, candidate)) return candidate;
	}
}

static Result failed(const QString &error, Result r = Result()) {
	r.ok = false;
	r.error = error;
	return r;
}

Result createFile(const BasicProject &project, const QString &path, const QByteArray &content) {
	if (!project.contains(path)) return failed(outsideProblem(path));
	const QFileInfo fi(path);
	if (existsLike(fi.absolutePath(), fi.fileName()))
		return failed(Tr::tr("There is already a file or folder called '%1' here.").arg(fi.fileName()));
	if (!QDir().mkpath(fi.absolutePath()))
		return failed(Tr::tr("Unable to create the folder %1.").arg(native(fi.absolutePath())));
	QFile f(path);
	// NewOnly: never overwrite, even should the file appear in between
	if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(content) != content.size() || !f.flush())
		return failed(Tr::tr("Unable to write %1.").arg(native(path)));
	Result r;
	r.created << path;
	return r;
}

Result createFolder(const BasicProject &project, const QString &path) {
	if (!project.contains(path)) return failed(outsideProblem(path));
	const QFileInfo fi(path);
	if (existsLike(fi.absolutePath(), fi.fileName()))
		return failed(Tr::tr("There is already a file or folder called '%1' here.").arg(fi.fileName()));
	if (!QDir().mkpath(path))
		return failed(Tr::tr("Unable to create the folder %1.").arg(native(path)));
	Result r;
	r.created << path;
	return r;
}

// What copyInto() and move() share: the name is taken in the target.
// Fills *target with where the item goes and returns true to go ahead;
// false leaves this one out -- *stop then says whether the whole operation
// ends (Cancel, or an error in r).
static bool resolveConflict(const BasicProject &project, const QString &source, const QString &targetDir,
                            const ConflictPolicy &policy, QString *target, Result *r, bool *stop) {
	const QString name = QFileInfo(source).fileName();
	*target = targetDir + QLatin1Char('/') + name;
	if (!existsLike(targetDir, name)) return true;
	switch (policy ? policy(*target) : Choice::Cancel) {
		case Choice::Cancel:
			r->cancelled = true;
			*stop = true;
			return false;
		case Choice::Skip:
			return false;
		case Choice::KeepBoth:
			*target = targetDir + QLatin1Char('/') + uniqueName(targetDir, name);
			return true;
		case Choice::Replace:
			break;
	}
	// Replace: what is there goes first. Never the source itself (a file
	// copied onto itself), nor a folder that holds the source (replacing
	// Assets with its own Assets/Assets would delete what is being moved),
	// nor what the project cannot lose.
	if (BasicProject::samePath(*target, source) || isUnder(source, *target)) return false;
	const QString problem = protectedProblem(project, *target);
	if (!problem.isEmpty()) {
		*r = failed(problem, *r);
		*stop = true;
		return false;
	}
	if (!removeAny(*target)) {
		*r = failed(Tr::tr("Unable to replace %1.").arg(native(*target)), *r);
		*stop = true;
		return false;
	}
	return true;
}

Result copyInto(const BasicProject &project, const QStringList &sources, const QString &targetDir,
                const ConflictPolicy &policy) {
	Result r;
	if (!project.contains(targetDir)) return failed(outsideProblem(targetDir));
	if (!QFileInfo(targetDir).isDir() && !QDir().mkpath(targetDir))
		return failed(Tr::tr("Unable to create the folder %1.").arg(native(targetDir)));
	for (const QString &source : sources) {
		if (!QFileInfo::exists(source))
			return failed(Tr::tr("%1 is no longer there.").arg(native(source)), r);
		if (BasicProject::samePath(source, targetDir) || isUnder(targetDir, source))
			return failed(Tr::tr("A folder cannot be copied into itself."), r);
		QString target;
		bool stop = false;
		if (!resolveConflict(project, source, targetDir, policy, &target, &r, &stop)) {
			if (stop) return r;
			continue;
		}
		QString error;
		if (!copyAny(source, target, &error)) {
			removeAny(target);
			return failed(error, r);
		}
		r.created << target;
	}
	return r;
}

Result move(const BasicProject &project, const QStringList &sources, const QString &targetDir,
            const ConflictPolicy &policy) {
	Result r;
	if (!project.contains(targetDir)) return failed(outsideProblem(targetDir));
	if (!QFileInfo(targetDir).isDir()) return failed(Tr::tr("%1 is not a folder.").arg(native(targetDir)));
	for (const QString &source : sources) {
		QString problem = protectedProblem(project, source);
		if (problem.isEmpty() && !project.contains(source)) problem = outsideProblem(source);
		if (problem.isEmpty() && !QFileInfo::exists(source))
			problem = Tr::tr("%1 is no longer there.").arg(native(source));
		if (problem.isEmpty() && (BasicProject::samePath(source, targetDir) || isUnder(targetDir, source)))
			problem = Tr::tr("A folder cannot be moved into itself or into one of its own folders.");
		if (!problem.isEmpty()) return failed(problem, r);
		// already there: nothing to do
		if (BasicProject::samePath(QFileInfo(source).absolutePath(), targetDir)) continue;
		QString target;
		bool stop = false;
		if (!resolveConflict(project, source, targetDir, policy, &target, &r, &stop)) {
			if (stop) return r;
			continue;
		}
		// listed before the move, while the files are still where they were
		QHash<QString, QString> moved;
		mapMoved(source, target, &moved);
		QString error;
		if (!moveAny(source, target, &error)) return failed(error, r);
		r.moved.insert(moved);
		r.created << target;
	}
	return r;
}

Result rename(const BasicProject &project, const QString &path, const QString &newName) {
	QString problem = protectedProblem(project, path);
	if (problem.isEmpty() && !project.contains(path)) problem = outsideProblem(path);
	if (problem.isEmpty()) problem = validateName(newName);
	if (!problem.isEmpty()) return failed(problem);
	const QFileInfo fi(path);
	const QString oldName = fi.fileName();
	if (newName == oldName) return Result();
	const QString parent = fi.absolutePath();
	const QString target = parent + QLatin1Char('/') + newName;
	// physics.kbs -> Physics.kbs where case does not count: the "other" name
	// is this file, and renaming straight to it either fails or does nothing
	const bool caseOnly = BasicProject::caseInsensitiveFs() && newName.compare(oldName, Qt::CaseInsensitive) == 0;
	if (!caseOnly && existsLike(parent, newName))
		return failed(Tr::tr("There is already a file or folder called '%1' here.").arg(newName));

	Result r;
	mapMoved(path, target, &r.moved);
	bool done;
	if (caseOnly) {
		// by way of a name nothing else has
		const QString temp = parent + QStringLiteral("/.~rename-") + QString::number(QRandomGenerator::global()->generate(), 16);
		done = QDir().rename(path, temp);
		if (done && !QDir().rename(temp, target)) {
			QDir().rename(temp, path);
			done = false;
		}
	} else {
		done = QDir().rename(path, target);
	}
	if (!done) return failed(Tr::tr("Unable to rename %1 to '%2'.").arg(native(path), newName));
	r.created << target;
	return r;
}

// what moveToTrash() and removePermanently() check before touching path
static QString removeProblem(const BasicProject &project, const QString &path) {
	QString problem = protectedProblem(project, path);
	if (problem.isEmpty() && !project.contains(path)) problem = outsideProblem(path);
	return problem;
}

Result moveToTrash(const BasicProject &project, const QStringList &paths) {
	Result r;
	for (const QString &path : paths) {
		const QString problem = removeProblem(project, path);
		if (!problem.isEmpty()) return failed(problem, r);
		// fails where there is no trash: some Linux desktops, network drives
		if (!QFile::moveToTrash(path))
			return failed(Tr::tr("%1 could not be moved to the trash.").arg(native(path)), r);
		r.removed << path;
	}
	return r;
}

Result removePermanently(const BasicProject &project, const QStringList &paths) {
	Result r;
	for (const QString &path : paths) {
		const QString problem = removeProblem(project, path);
		if (!problem.isEmpty()) return failed(problem, r);
		if (!removeAny(path)) return failed(Tr::tr("Unable to delete %1.").arg(native(path)), r);
		r.removed << path;
	}
	return r;
}

}	// namespace ProjectFileOps
