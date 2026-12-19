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

#ifndef __PROJECTTREEMODEL_H
#define __PROJECTTREEMODEL_H

#include <QCollator>
#include <QFileIconProvider>
#include <QFileSystemModel>
#include <QHash>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QString>

// The Project window's tree: a QFileSystemModel of the disk, which watches
// the folder and loads it lazily, seen through this proxy, which adds what is
// particular to a project -- the clutter it hides, folders before files, and
// (in data()) the main file in bold and the other decorations.
//
// One model per open project: the Project window makes a new one when a
// project is opened, so nothing of the last project's folder lingers.
//
// The file model is read-only. Every change goes through ProjectFileOps,
// and the model notices it through its own watcher like any other change on
// disk.
class ProjectTreeModel : public QSortFilterProxyModel {
	Q_OBJECT

public:
	// root: the project root, canonical and '/'-separated (BasicProject::root())
	explicit ProjectTreeModel(const QString &root, QObject *parent = nullptr);

	QFileSystemModel *fileModel() const { return m_fs; }
	QString root() const { return m_root; }
	// the proxy index of the root, for QTreeView::setRootIndex()
	QModelIndex rootIndex() const;
	// the proxy index of a path in the project, or invalid
	QModelIndex indexForPath(const QString &absPath) const;
	QString filePath(const QModelIndex &index) const;
	bool isDir(const QModelIndex &index) const;

	// What data() decorates. Paths are absolute; the case rule of the file
	// system applies (BasicProject::caseInsensitiveFs()).
	void setMainFile(const QString &absPath);				// bold, the home icon
	void setModifiedFiles(const QSet<QString> &absPaths);	// "  ●": unsaved in a tab
	void setPlayingFile(const QString &absPath);			// a stop icon while it plays; "" = none

	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

	// dot files, editor backups and the files operating systems leave in
	// folders are not part of anybody's project
	static bool isClutter(const QString &fileName);

protected:
	bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;
	bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;

private:
	QFileSystemModel *m_fs;
	QString m_root;
	QString m_rootPrefix;		// m_root + "/"
	QCollator m_collator;
	QFileIconProvider m_iconProvider;
	QString m_mainKey, m_mainPath;
	QString m_playingKey, m_playingPath;
	QHash<QString, QString> m_modified;		// key() -> the path given

	// a path as the file system compares it: lower case where case is ignored
	static QString key(const QString &absPath);
	bool inProject(const QString &path) const;
	// repaint the rows of these paths, for a new main or marker
	void refreshPaths(const QStringList &paths);
	QString toolTipFor(const QString &path, bool isMain) const;
};

#endif	// __PROJECTTREEMODEL_H
