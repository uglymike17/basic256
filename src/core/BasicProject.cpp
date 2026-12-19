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

#include <cmath>

#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>

#include "BasicProject.h"
#include "Version.h"

const BasicProject *BasicProject::s_active = nullptr;

// Windows and macOS compare paths without regard to case -- the same rule
// FileSecurity::isAllowed() uses for the program root, so that "is this file
// in the project" and "may this file be used without asking" never disagree.
bool BasicProject::caseInsensitiveFs() {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
	return true;
#else
	return false;
#endif
}
static const Qt::CaseSensitivity cs = BasicProject::caseInsensitiveFs() ? Qt::CaseInsensitive : Qt::CaseSensitive;

// The manifest must be called exactly project.json. Asking the file system
// whether "project.json" exists is not enough on Windows and macOS, where
// PROJECT.JSON would answer yes too, so look at the name the folder holds.
static bool hasManifest(const QString &dir) {
	const QStringList entries = QDir(dir).entryList(QStringList() << QStringLiteral(BASICPROJECT_MANIFEST),
		QDir::Files | QDir::Hidden);
	return entries.contains(QStringLiteral(BASICPROJECT_MANIFEST));
}

// The folder of a project path, or "" when the path is not a project.
static QString projectFolderOf(const QString &path) {
	if (path.isEmpty()) return QString();
	QFileInfo fi(path);
	if (fi.isDir()) {
		const QString dir = fi.absoluteFilePath();
		return hasManifest(dir) ? dir : QString();
	}
	if (fi.isFile() && fi.fileName() == QStringLiteral(BASICPROJECT_MANIFEST) && hasManifest(fi.absolutePath()))
		return fi.absolutePath();
	return QString();
}

static const char *defaultFolder(const QString &role) {
	if (role == QLatin1String("modules")) return "Modules";
	if (role == QLatin1String("assets")) return "Assets";
	if (role == QLatin1String("docs")) return "Documentation";
	return nullptr;
}

bool BasicProject::isProjectPath(const QString &path) {
	return !projectFolderOf(path).isEmpty();
}

QString BasicProject::nameOf(const QString &folderOrManifest) {
	const QString dir = projectFolderOf(folderOrManifest);
	if (dir.isEmpty()) return QString();
	QFile f(dir + QStringLiteral("/" BASICPROJECT_MANIFEST));
	if (f.open(QIODevice::ReadOnly)) {
		const QString name = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("name")).toString();
		if (!name.trimmed().isEmpty()) return name;
	}
	return QFileInfo(dir).fileName();
}

bool BasicProject::isValidRelativePath(const QString &p) {
	if (p.isEmpty()) return false;
	// '/' only: a backslash would work on Windows and nowhere else
	if (p.contains(QLatin1Char('\\'))) return false;
	if (p.startsWith(QLatin1Char('/')) || QDir::isAbsolutePath(p)) return false;
	// "C:main.kbs" is drive-relative on Windows, and a colon is not portable anyway
	if (p.contains(QLatin1Char(':'))) return false;
	const QStringList parts = p.split(QLatin1Char('/'));
	for (const QString &s : parts) {
		if (s == QLatin1String("..")) return false;
	}
	return true;
}

QString BasicProject::canonical(const QString &absPath) {
	QFileInfo fi(absPath);
	QString c = fi.canonicalFilePath();
	if (!c.isEmpty()) return c;
	// not there (yet): canonicalise the folder and put the name back on
	const QString folder = QFileInfo(fi.absolutePath()).canonicalFilePath();
	if (!folder.isEmpty()) return folder + QLatin1Char('/') + fi.fileName();
	return QDir::cleanPath(fi.absoluteFilePath());
}

bool BasicProject::samePath(const QString &a, const QString &b) {
	if (a.isEmpty() || b.isEmpty()) return false;
	return canonical(a).compare(canonical(b), cs) == 0;
}

std::unique_ptr<BasicProject> BasicProject::load(const QString &folderOrManifest,
                                                 QString *error, QStringList *warnings) {
	QString dummy;
	if (!error) error = &dummy;
	error->clear();

	const QString folder = projectFolderOf(folderOrManifest);
	if (folder.isEmpty()) {
		*error = tr("'%1' is not a BASIC-256 project (it has no %2).")
			.arg(QDir::toNativeSeparators(folderOrManifest), QStringLiteral(BASICPROJECT_MANIFEST));
		return nullptr;
	}

	std::unique_ptr<BasicProject> p(new BasicProject());
	p->m_root = QFileInfo(folder).canonicalFilePath();
	if (p->m_root.isEmpty()) p->m_root = QDir::cleanPath(folder);
	if (!readManifest(p->m_root, &p->m_manifest, error, warnings)) return nullptr;
	return p;
}

bool BasicProject::reload(QString *error) {
	QString dummy;
	if (!error) error = &dummy;
	error->clear();
	// Read into a copy and only take it if every check passes: a broken
	// project.json leaves the settings in use as they were.
	QJsonObject m;
	if (!readManifest(m_root, &m, error, nullptr)) return false;
	m_manifest = m;
	m_dirty = false;
	return true;
}

bool BasicProject::readManifest(const QString &root, QJsonObject *manifest,
                                QString *error, QStringList *warnings) {
	const QString manifestFile = root + QLatin1Char('/') + QStringLiteral(BASICPROJECT_MANIFEST);
	QFile f(manifestFile);
	if (!f.open(QIODevice::ReadOnly)) {
		*error = tr("Unable to read %1.").arg(QDir::toNativeSeparators(manifestFile));
		return false;
	}
	QJsonParseError pe;
	const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
	f.close();
	if (pe.error != QJsonParseError::NoError) {
		*error = tr("project.json is not valid JSON: %1 at character %2.").arg(pe.errorString()).arg(pe.offset);
		return false;
	}
	if (!doc.isObject()) {
		*error = tr("project.json is not valid: it must hold a JSON object.");
		return false;
	}
	*manifest = doc.object();
	const QJsonObject &m = *manifest;

	if (m.value(QStringLiteral("format")).toString() != QLatin1String(BASICPROJECT_FORMAT)) {
		*error = tr("project.json is not a BASIC-256 project file: \"format\" must be \"%1\".")
			.arg(QStringLiteral(BASICPROJECT_FORMAT));
		return false;
	}

	const QJsonValue fv = m.value(QStringLiteral("formatVersion"));
	const double fvd = fv.toDouble(0);
	if (!fv.isDouble() || fvd < 1 || std::floor(fvd) != fvd) {
		*error = tr("project.json is not valid: \"formatVersion\" must be a whole number of 1 or more.");
		return false;
	}
	if (fvd > BASICPROJECT_FORMATVERSION) {
		*error = tr("This project was made with a newer version of BASIC-256 (project format %1).")
			.arg(QString::number((qint64)fvd));
		return false;
	}

	const QJsonValue mv = m.value(QStringLiteral("main"));
	if (!mv.isString()) {
		*error = tr("project.json is not valid: \"main\" must name the program to run.");
		return false;
	}
	const QString mainRel = mv.toString();
	if (!isValidRelativePath(mainRel)) {
		*error = tr("project.json is not valid: the main file '%1' must be a path inside the project folder, written with '/'.")
			.arg(mainRel);
		return false;
	}
	const QFileInfo mainInfo(QDir::cleanPath(root + QLatin1Char('/') + mainRel));
	if (!mainInfo.exists()) {
		*error = tr("The project's main file '%1' was not found.").arg(mainRel);
		return false;
	}
	if (!mainInfo.isFile()) {
		*error = tr("The project's main file '%1' is not a file.").arg(mainRel);
		return false;
	}
	if (warnings && !mainRel.endsWith(QLatin1String(".kbs"), Qt::CaseInsensitive)) {
		warnings->append(tr("The project's main file '%1' does not end in .kbs.").arg(mainRel));
	}

	const QJsonValue folders = m.value(QStringLiteral("folders"));
	if (!folders.isUndefined() && !folders.isNull()) {
		if (!folders.isObject()) {
			*error = tr("project.json is not valid: \"folders\" must be a JSON object.");
			return false;
		}
		const QJsonObject fo = folders.toObject();
		for (const char *role : { "modules", "assets", "docs" }) {
			const QJsonValue v = fo.value(QLatin1String(role));
			if (v.isUndefined() || v.isNull()) continue;
			if (!v.isString() || !isValidRelativePath(v.toString())) {
				*error = tr("project.json is not valid: folders.%1 must be a path inside the project folder, written with '/'.")
					.arg(QLatin1String(role));
				return false;
			}
		}
	}

	const QJsonValue minv = m.value(QStringLiteral("minVersion"));
	if (warnings && minv.isString() && !minv.toString().isEmpty()) {
		// encoded as Version.h's VERSIONSIGNATURE: major*1000000 + minor*10000 + patch*100
		const QStringList parts = minv.toString().split(QLatin1Char('.'));
		bool ok = parts.size() >= 1 && parts.size() <= 3;
		int signature = 0;
		const int scale[3] = { 1000000, 10000, 100 };
		for (int i = 0; ok && i < parts.size(); i++) {
			const int n = parts.at(i).toInt(&ok);
			if (ok && (n < 0 || (i > 0 && n > 99))) ok = false;
			signature += n * scale[i];
		}
		if (!ok) {
			warnings->append(tr("The project's minVersion '%1' is not a version number like 2.4.0.").arg(minv.toString()));
		} else if (signature > VERSIONSIGNATURE) {
			warnings->append(tr("This project needs BASIC-256 %1 or newer; some of it may not work in this version.")
				.arg(minv.toString()));
		}
	}

	return true;
}

QString BasicProject::stateKey() const {
	const QString r = (cs == Qt::CaseInsensitive) ? m_root.toLower() : m_root;
	return QString::fromLatin1(QCryptographicHash::hash(r.toUtf8(), QCryptographicHash::Sha1).toHex());
}

QString BasicProject::root() const {
	return m_root;
}

QString BasicProject::manifestPath() const {
	return m_root + QLatin1Char('/') + QStringLiteral(BASICPROJECT_MANIFEST);
}

QString BasicProject::name() const {
	const QString n = m_manifest.value(QStringLiteral("name")).toString().trimmed();
	return n.isEmpty() ? QFileInfo(m_root).fileName() : n;
}

QString BasicProject::mainRelative() const {
	return m_manifest.value(QStringLiteral("main")).toString();
}

QString BasicProject::mainFile() const {
	return QDir::cleanPath(m_root + QLatin1Char('/') + mainRelative());
}

QString BasicProject::folder(const QString &role) const {
	const char *def = defaultFolder(role);
	if (!def) return QString();
	QString rel = m_manifest.value(QStringLiteral("folders")).toObject().value(role).toString();
	if (!isValidRelativePath(rel)) rel = QLatin1String(def);
	return QDir::cleanPath(m_root + QLatin1Char('/') + rel);
}

bool BasicProject::contains(const QString &absPath) const {
	if (absPath.isEmpty() || m_root.isEmpty()) return false;
	const QString c = canonical(absPath);
	return c.compare(m_root, cs) == 0 || c.startsWith(m_root + QLatin1Char('/'), cs);
}

QString BasicProject::relative(const QString &absPath) const {
	return QDir(m_root).relativeFilePath(canonical(absPath));
}

QJsonObject BasicProject::manifest() const {
	return m_manifest;
}

void BasicProject::setManifestValue(const QString &key, const QJsonValue &v) {
	if (m_manifest.value(key) == v) return;
	m_manifest.insert(key, v);
	m_dirty = true;
}

bool BasicProject::isDirty() const {
	return m_dirty;
}

bool BasicProject::save(QString *error) {
	// The loaded object is written back whole, so keys this version does not
	// know about (added by a newer BASIC-256, or by hand) survive a save.
	// QJsonDocument writes UTF-8 without a BOM and '\n' line endings.
	QByteArray json = QJsonDocument(m_manifest).toJson(QJsonDocument::Indented);
	if (!json.endsWith('\n')) json.append('\n');
	QSaveFile f(manifestPath());
	if (!f.open(QIODevice::WriteOnly) || f.write(json) != json.size() || !f.commit()) {
		if (error) *error = tr("Unable to save %1: %2").arg(QDir::toNativeSeparators(manifestPath()), f.errorString());
		return false;
	}
	m_dirty = false;
	return true;
}

void BasicProject::setActive(const BasicProject *p) {
	s_active = p;
}

const BasicProject *BasicProject::active() {
	return s_active;
}

QString BasicProject::nameProblem(const QString &name) {
	if (name.isEmpty()) return tr("Type a name for the project.");
	if (name.size() > 64) return tr("The name can be at most 64 characters long.");
	if (name.startsWith(QLatin1Char(' ')) || name.endsWith(QLatin1Char(' ')))
		return tr("The name cannot start or end with a space.");
	// The name becomes a folder name on every system BASIC-256 runs on, so it
	// is kept to what all of them accept and what a student can type again:
	// letters of any language, digits, space, '-' and '_'. Combining marks
	// count as part of a letter -- without them most Indian scripts (Hindi's
	// vowel signs, for one) could not be written at all. toUcs4() so a letter
	// outside the Basic Multilingual Plane is one character, not two halves.
	// No dots: "My.Game" is fine on disk but "..", a trailing dot (which
	// Windows silently drops) and extensions are not worth explaining.
	const QList<uint> chars = name.toUcs4();
	for (uint c : chars) {
		if (QChar::isLetter(c) || QChar::isMark(c) || QChar::isDigit(c)) continue;
		if (c == ' ' || c == '-' || c == '_') continue;
		return tr("The name can only contain letters, digits, spaces, '-' and '_'.");
	}
	if (isReservedName(name))
		return tr("'%1' is a reserved name on Windows; choose another.").arg(name);
	return QString();
}

bool BasicProject::isReservedName(const QString &baseName) {
	// Windows refuses these as file and folder names whatever the case (and
	// whatever the extension: con.txt is CON too), and a project made on
	// Linux with one of them could not be copied to a Windows PC.
	static const QStringList reserved = {
		"CON", "PRN", "AUX", "NUL",
		"COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
		"LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };
	return reserved.contains(baseName, Qt::CaseInsensitive);
}

QString BasicProject::create(const QString &parentDir, const QString &name,
                             const QString &templateId, QString *error) {
	QString problem = nameProblem(name);
	if (problem.isEmpty() && parentDir.isEmpty()) problem = tr("Choose a location for the project.");
	const QString templateRoot = QStringLiteral(":/templates/") + templateId;
	if (problem.isEmpty() && (templateId.isEmpty() || !QFileInfo(templateRoot).isDir()))
		problem = tr("There is no project template called '%1'.").arg(templateId);
	if (!problem.isEmpty()) {
		if (error) *error = problem;
		return QString();
	}

	const QString target = QDir::cleanPath(QDir(parentDir).absoluteFilePath(name));
	const QFileInfo targetInfo(target);
	if (targetInfo.exists()) {
		// An empty folder is accepted (made by hand, or by a cloud-sync client
		// a moment ago) -- but then it is not ours, and the rollback below must
		// leave it where it is.
		if (!targetInfo.isDir()) problem = tr("%1 already exists and is not a folder.").arg(QDir::toNativeSeparators(target));
		else if (!QDir(target).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
			problem = tr("The folder %1 already exists and is not empty.").arg(QDir::toNativeSeparators(target));
		if (!problem.isEmpty()) {
			if (error) *error = problem;
			return QString();
		}
	}

	// Everything made here is written down as it is made, so a failure half
	// way removes exactly that -- files first, then folders deepest first,
	// and a folder only with rmdir(), which cannot remove one that still holds
	// anything. Nothing that was there before is ever touched: not the
	// location (which may have been made here too, the first time "BASIC-256
	// Projects" is used), not an existing empty project folder.
	QStringList madeFiles, madeDirs;
	auto rollback = [&](const QString &why) -> QString {
		for (int i = madeFiles.size() - 1; i >= 0; i--) QFile::remove(madeFiles.at(i));
		for (int i = madeDirs.size() - 1; i >= 0; i--) QDir().rmdir(madeDirs.at(i));
		if (error) *error = why;
		return QString();
	};
	// mkpath() would make the whole chain but not say which part of it was
	// new; the rollback needs to know.
	auto makeDirs = [&](const QString &dir) -> bool {
		QStringList missing;
		for (QString d = QDir::cleanPath(dir); !QFileInfo(d).exists(); ) {
			missing.prepend(d);
			const QString up = QFileInfo(d).absolutePath();
			if (up == d) break;
			d = up;
		}
		for (const QString &d : std::as_const(missing)) {
			if (!QDir().mkdir(d)) return false;
			madeDirs.append(d);
		}
		return QFileInfo(dir).isDir();
	};
	auto writeNew = [&](const QString &path, const QByteArray &data) -> bool {
		// NewOnly: the folder was empty a moment ago, so a file already there
		// means something else is writing into it -- never overwrite that.
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
		madeFiles.append(path);
		return f.write(data) == data.size() && f.flush();
	};

	if (!makeDirs(target))
		return rollback(tr("Unable to create the folder %1.").arg(QDir::toNativeSeparators(target)));

	const QString date = QDate::currentDate().toString(Qt::ISODate);
	QDirIterator it(templateRoot, QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		const QString source = it.next();
		const QString rel = source.mid(templateRoot.size() + 1);
		// project.json is written below, from code, so the manifest format is
		// defined in one place; a template must not carry its own.
		if (rel == QLatin1String(BASICPROJECT_MANIFEST)) continue;
		QFile in(source);
		if (!in.open(QIODevice::ReadOnly))
			return rollback(tr("Unable to read the project template file %1.").arg(rel));
		QByteArray data = in.readAll();
		const QString suffix = QFileInfo(rel).suffix().toLower();
		if (suffix == QLatin1String("kbs") || suffix == QLatin1String("md") || suffix == QLatin1String("json")) {
			QString text = QString::fromUtf8(data);
			text.replace(QLatin1String("{{NAME}}"), name);
			text.replace(QLatin1String("{{DATE}}"), date);
			data = text.toUtf8();
		}
		const QString dest = target + QLatin1Char('/') + rel;
		if (!makeDirs(QFileInfo(dest).absolutePath()) || !writeNew(dest, data))
			return rollback(tr("Unable to write %1.").arg(QDir::toNativeSeparators(dest)));
	}

	// minVersion is the version that made the project: VERSIONSIGNATURE is
	// major*1000000 + minor*10000 + patch*100 (see load()).
	const QString minVersion = QStringLiteral("%1.%2.%3")
		.arg(VERSIONSIGNATURE / 1000000).arg(VERSIONSIGNATURE / 10000 % 100).arg(VERSIONSIGNATURE / 100 % 100);
	QJsonObject folders;
	folders.insert(QStringLiteral("modules"), QString::fromLatin1(defaultFolder(QStringLiteral("modules"))));
	folders.insert(QStringLiteral("assets"), QString::fromLatin1(defaultFolder(QStringLiteral("assets"))));
	folders.insert(QStringLiteral("docs"), QString::fromLatin1(defaultFolder(QStringLiteral("docs"))));
	QJsonObject m;
	m.insert(QStringLiteral("format"), QStringLiteral(BASICPROJECT_FORMAT));
	m.insert(QStringLiteral("formatVersion"), BASICPROJECT_FORMATVERSION);
	m.insert(QStringLiteral("name"), name);
	m.insert(QStringLiteral("main"), QStringLiteral("main.kbs"));
	m.insert(QStringLiteral("minVersion"), minVersion);
	m.insert(QStringLiteral("author"), QString());
	m.insert(QStringLiteral("description"), QString());
	m.insert(QStringLiteral("folders"), folders);
	QByteArray json = QJsonDocument(m).toJson(QJsonDocument::Indented);
	if (!json.endsWith('\n')) json.append('\n');
	const QString manifest = target + QStringLiteral("/" BASICPROJECT_MANIFEST);
	if (!writeNew(manifest, json))
		return rollback(tr("Unable to write %1.").arg(QDir::toNativeSeparators(manifest)));

	// Every template has a main.kbs; check it the way Open Project will, so a
	// broken template fails here (and is cleaned up) rather than leaving a
	// project behind that cannot be opened.
	QString loadError;
	if (!load(target, &loadError)) return rollback(loadError);
	return canonical(target);
}
