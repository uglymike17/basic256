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

#include <QApplication>
#include <QFileInfo>
#include <QFont>
#include <QImageReader>
#include <QMimeData>
#include <QStringList>
#include <QStyle>
#include <QUrl>

#include "BasicIcons.h"
#include "BasicProject.h"
#include "ProjectFileOps.h"
#include "ProjectTreeModel.h"

extern BasicIcons *basicIcons;

ProjectTreeModel::ProjectTreeModel(const QString &root, QObject *parent)
	: QSortFilterProxyModel(parent), m_fs(new QFileSystemModel(this)),
	  m_root(root), m_rootPrefix(root + QLatin1Char('/')) {
	// level2 before level10, and Ball before apple
	m_collator.setNumericMode(true);
	m_collator.setCaseSensitivity(Qt::CaseInsensitive);

	m_fs->setReadOnly(true);
	// A folder's own icon (desktop.ini on Windows, .directory on Linux) is
	// not what the project shows. DontWatchForChanges must stay off: the
	// watcher is what makes a file saved from another program show up.
	m_fs->setOption(QFileSystemModel::DontUseCustomDirectoryIcons);
	m_fs->setRootPath(root);
	setSourceModel(m_fs);
	setRecursiveFilteringEnabled(false);
	sort(0, Qt::AscendingOrder);
}

QModelIndex ProjectTreeModel::rootIndex() const {
	return mapFromSource(m_fs->index(m_root));
}

QModelIndex ProjectTreeModel::indexForPath(const QString &absPath) const {
	if (absPath.isEmpty()) return QModelIndex();
	return mapFromSource(m_fs->index(absPath));
}

QString ProjectTreeModel::filePath(const QModelIndex &index) const {
	return m_fs->filePath(mapToSource(index));
}

bool ProjectTreeModel::isDir(const QModelIndex &index) const {
	return m_fs->isDir(mapToSource(index));
}

QString ProjectTreeModel::key(const QString &absPath) {
	return BasicProject::caseInsensitiveFs() ? absPath.toLower() : absPath;
}

bool ProjectTreeModel::inProject(const QString &path) const {
	return key(path).startsWith(key(m_rootPrefix));
}

void ProjectTreeModel::refreshPaths(const QStringList &paths) {
	for (const QString &p : paths) {
		if (p.isEmpty()) continue;
		const QModelIndex src = m_fs->index(p);
		if (!src.isValid()) continue;
		const QModelIndex idx = mapFromSource(src);
		if (idx.isValid()) emit dataChanged(idx, idx);
	}
}

void ProjectTreeModel::setMainFile(const QString &absPath) {
	const QString path = absPath.isEmpty() ? QString() : BasicProject::canonical(absPath);
	const QString k = key(path);
	if (k == m_mainKey) return;
	const QStringList changed = { m_mainPath, path };
	m_mainKey = k;
	m_mainPath = path;
	refreshPaths(changed);
}

void ProjectTreeModel::setPlayingFile(const QString &absPath) {
	const QString k = key(absPath);
	if (k == m_playingKey) return;
	const QStringList changed = { m_playingPath, absPath };
	m_playingKey = k;
	m_playingPath = absPath;
	refreshPaths(changed);
}

void ProjectTreeModel::setModifiedFiles(const QSet<QString> &absPaths) {
	QHash<QString, QString> now;		// key -> path
	for (const QString &p : absPaths) now.insert(key(p), p);
	// only the rows whose marker comes or goes are repainted
	QStringList changed;
	for (auto it = now.cbegin(); it != now.cend(); ++it)
		if (!m_modified.contains(it.key())) changed << it.value();
	for (auto it = m_modified.cbegin(); it != m_modified.cend(); ++it)
		if (!now.contains(it.key())) changed << it.value();
	m_modified = now;
	refreshPaths(changed);
}

QString ProjectTreeModel::toolTipFor(const QString &path, bool isMain) const {
	const QFileInfo fi(path);
	QString rel = path.mid(m_rootPrefix.size());
	QString tip = rel.toHtmlEscaped();
	const QString kb = QString::number((fi.size() + 1023) / 1024) + QStringLiteral(" KB");
	switch (ProjectFileOps::kindOf(path)) {
		case ProjectFileOps::Kind::Image: {
			// QImageReader::size() reads the header, not the whole picture,
			// which matters for a tooltip shown while the mouse moves on
			const QSize size = QImageReader(path).size();
			if (size.isValid()) {
				const QSize thumb = size.scaled(QSize(128, 128), Qt::KeepAspectRatio).boundedTo(size);
				tip += QStringLiteral("<br><img src=\"%1\" width=%2 height=%3><br>")
					.arg(QUrl::fromLocalFile(path).toString()).arg(thumb.width()).arg(thumb.height());
				tip += QStringLiteral("%1 %2 %3 px, %4").arg(size.width()).arg(QChar(0x00D7)).arg(size.height()).arg(kb);
			} else {
				tip += QStringLiteral("<br>") + kb;
			}
			break;
		}
		case ProjectFileOps::Kind::Sound:
			tip += QStringLiteral("<br>") + kb;
			break;
		default:
			break;
	}
	if (isMain) tip += QStringLiteral("<br><b>") + tr("Main file %1 Run starts here").arg(QChar(0x2014)).toHtmlEscaped() + QStringLiteral("</b>");
	// <qt> makes it rich text even when it has no tag of its own
	return QStringLiteral("<qt>") + tip + QStringLiteral("</qt>");
}

QVariant ProjectTreeModel::data(const QModelIndex &index, int role) const {
	if (index.column() != 0 || (role != Qt::DisplayRole && role != Qt::FontRole
			&& role != Qt::DecorationRole && role != Qt::ToolTipRole))
		return QSortFilterProxyModel::data(index, role);
	const QModelIndex src = mapToSource(index);
	const QString path = m_fs->filePath(src);
	if (!inProject(path)) return QSortFilterProxyModel::data(index, role);
	const QString k = key(path);
	const bool isMain = !m_mainKey.isEmpty() && k == m_mainKey;
	const bool dir = m_fs->isDir(src);

	switch (role) {
		case Qt::DisplayRole: {
			QString name = m_fs->fileName(src);
			// U+25CF BLACK CIRCLE, as an unsaved tab would have its '*'
			if (!dir && m_modified.contains(k)) name += QStringLiteral("  ") + QChar(0x25CF);
			return name;
		}
		case Qt::FontRole: {
			// The main file in bold. (An italic for a .kbs outside Modules
			// that is not main was tried and left out: most projects have
			// some, and a column of italics read as noise.)
			if (!isMain) return QSortFilterProxyModel::data(index, role);
			QFont f = QApplication::font();
			f.setBold(true);
			return f;
		}
		case Qt::DecorationRole: {
			QStyle *style = QApplication::style();
			if (dir) return style->standardIcon(QStyle::SP_DirIcon);
			if (isMain) return basicIcons->projectMainIcon;	// as its tab
			switch (ProjectFileOps::kindOf(path)) {
				case ProjectFileOps::Kind::Program: return basicIcons->documentIcon;
				case ProjectFileOps::Kind::Image: return basicIcons->previewIcon;
				case ProjectFileOps::Kind::Sound:
					// while it plays, the icon says how to stop it
					return style->standardIcon(!m_playingKey.isEmpty() && k == m_playingKey
						? QStyle::SP_MediaStop : QStyle::SP_MediaVolume);
				default: return m_iconProvider.icon(QFileInfo(path));
			}
		}
		case Qt::ToolTipRole:
			return toolTipFor(path, isMain);
	}
	return QSortFilterProxyModel::data(index, role);
}

bool ProjectTreeModel::isClutter(const QString &name) {
	if (name.startsWith(QLatin1Char('.'))) return true;
	if (name.endsWith(QLatin1Char('~')) || name.endsWith(QLatin1String(".bak"), Qt::CaseInsensitive)) return true;
	static const QStringList junk = { "Thumbs.db", "desktop.ini", ".DS_Store", "__MACOSX" };
	return junk.contains(name, Qt::CaseInsensitive);
}

bool ProjectTreeModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const {
	const QModelIndex idx = m_fs->index(sourceRow, 0, sourceParent);
	const QString path = m_fs->filePath(idx);
	// Every row outside the project is let through: the ancestors of the root
	// are rows of QFileSystemModel too, and a filtered-out ancestor would
	// leave the root with no index in the proxy -- and the tree empty. None
	// of them is shown, as the view's root index is the project root.
	const Qt::CaseSensitivity cs = BasicProject::caseInsensitiveFs() ? Qt::CaseInsensitive : Qt::CaseSensitive;
	if (!path.startsWith(m_rootPrefix, cs)) return true;
	return !isClutter(m_fs->fileName(idx));
}

bool ProjectTreeModel::lessThan(const QModelIndex &left, const QModelIndex &right) const {
	// folders first, then files, each A to Z
	const bool leftDir = m_fs->isDir(left);
	const bool rightDir = m_fs->isDir(right);
	if (leftDir != rightDir) return leftDir;
	return m_collator.compare(m_fs->fileName(left), m_fs->fileName(right)) < 0;
}

// --- Drag and drop ---------------------------------------------------------

const QString ProjectTreeModel::PathsMimeType = QStringLiteral("application/x-basic256-project-paths");

bool ProjectTreeModel::isManifest(const QString &path) const {
	return BasicProject::samePath(path, m_rootPrefix + QStringLiteral(BASICPROJECT_MANIFEST));
}

QStringList ProjectTreeModel::draggedPaths(const QMimeData *data) {
	if (!data || !data->hasFormat(PathsMimeType)) return QStringList();
	return QString::fromUtf8(data->data(PathsMimeType)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

QString ProjectTreeModel::dropFolder(const QModelIndex &parent) const {
	const QString path = parent.isValid() ? filePath(parent) : QString();
	if (path.isEmpty() || !(inProject(path) || BasicProject::samePath(path, m_root))) return m_root;
	if (!QFileInfo(path).isDir()) return QFileInfo(path).absolutePath();
	return path;
}

Qt::ItemFlags ProjectTreeModel::flags(const QModelIndex &index) const {
	Qt::ItemFlags f = QSortFilterProxyModel::flags(index) & ~(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
	if (!index.isValid() || !m_dragDrop) return f;
	const QString path = filePath(index);
	const bool isRoot = BasicProject::samePath(path, m_root);
	if (!isRoot && !inProject(path)) return f;
	if (m_fs->isDir(mapToSource(index))) f |= Qt::ItemIsDropEnabled;
	// project.json stays where it is, and the project folder is not an item
	if (!isRoot && !isManifest(path)) f |= Qt::ItemIsDragEnabled;
	return f;
}

QStringList ProjectTreeModel::mimeTypes() const {
	return QStringList() << PathsMimeType << QStringLiteral("text/plain");
}

QMimeData *ProjectTreeModel::mimeData(const QModelIndexList &indexes) const {
	// one entry a row: the view may list a row once for each column
	QStringList paths, quoted;
	QSet<QString> seen;
	for (const QModelIndex &idx : indexes) {
		const QString path = filePath(idx.siblingAtColumn(0));
		if (path.isEmpty() || !inProject(path) || isManifest(path) || seen.contains(key(path))) continue;
		seen.insert(key(path));
		paths << path;
		quoted << QLatin1Char('"') + path.mid(m_rootPrefix.size()) + QLatin1Char('"');
	}
	if (paths.isEmpty()) return nullptr;
	// No text/uri-list, on purpose: MainWindow::dropEvent() opens a
	// uri-list as a file, and the editor would take it over text/plain.
	QMimeData *data = new QMimeData();
	data->setData(PathsMimeType, paths.join(QLatin1Char('\n')).toUtf8());
	data->setText(quoted.join(QLatin1Char('\n')));
	return data;
}

Qt::DropActions ProjectTreeModel::supportedDragActions() const {
	// the editor inserts the text whichever it is
	return Qt::CopyAction | Qt::MoveAction;
}

Qt::DropActions ProjectTreeModel::supportedDropActions() const {
	// inside the tree a drop moves; a copy is what Add Existing Files is for
	return Qt::MoveAction;
}

bool ProjectTreeModel::canDropMimeData(const QMimeData *data, Qt::DropAction action, int, int,
                                       const QModelIndex &parent) const {
	if (!m_dragDrop || action != Qt::MoveAction) return false;
	const QStringList sources = draggedPaths(data);
	if (sources.isEmpty()) return false;
	const QString target = dropFolder(parent);
	bool anyMoves = false;
	for (const QString &s : sources) {
		// another project's files (a drag from a second IDE), project.json,
		// and a folder into itself or one of its own folders: not here
		if (!inProject(s) || isManifest(s)) return false;
		if (BasicProject::samePath(s, target) || key(target).startsWith(key(s) + QLatin1Char('/'))) return false;
		if (!BasicProject::samePath(QFileInfo(s).absolutePath(), target)) anyMoves = true;
	}
	// all of them are in that folder already
	return anyMoves;
}

bool ProjectTreeModel::dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                                    const QModelIndex &parent) {
	if (!m_moveHandler || !canDropMimeData(data, action, row, column, parent)) return false;
	const QStringList sources = draggedPaths(data);
	const QString target = dropFolder(parent);
	// After the drag: the move may ask questions, and a dialog opened
	// while the drag is still being delivered is a nested event loop
	// inside the platform's own. With this model as the context the call
	// is dropped if the project is closed first.
	const MoveHandler handler = m_moveHandler;
	QMetaObject::invokeMethod(this, [handler, sources, target]() { handler(sources, target); }, Qt::QueuedConnection);
	return true;
}

bool ProjectTreeModel::removeRows(int, int, const QModelIndex &) {
	return false;
}
