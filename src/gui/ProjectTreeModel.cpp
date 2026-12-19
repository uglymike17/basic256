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

#include <QStringList>

#include "BasicProject.h"
#include "ProjectTreeModel.h"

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
