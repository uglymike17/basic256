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

#include <functional>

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

	// Dragging. A drag from the tree carries text/plain, the quoted paths
	// from the project folder one per line, which the editor inserts where
	// it is dropped; and PathsMimeType, the absolute paths, for a move
	// inside the tree. Never text/uri-list: MainWindow opens a dropped
	// uri-list as a file, so the drag would open the file it came from.
	//
	// A drop of PathsMimeType on a folder (or between the items of one, or
	// on empty space = the project folder) moves what it holds there. The
	// model only checks that the move makes sense; the move itself, with
	// its questions, is the Project window's (setMoveHandler()), and comes
	// after the drag has ended. Drops from other programs are not the
	// model's either: the Project window takes them before the view does.
	static const QString PathsMimeType;
	using MoveHandler = std::function<void(const QStringList &sources, const QString &targetDir)>;
	void setMoveHandler(const MoveHandler &handler) { m_moveHandler = handler; }
	// off while a program runs: nothing is dragged and nothing dropped
	void setDragDropEnabled(bool on) { m_dragDrop = on; }
	// the folder a drop at (row, parent) goes into
	QString dropFolder(const QModelIndex &parent) const;

	Qt::ItemFlags flags(const QModelIndex &index) const override;
	QStringList mimeTypes() const override;
	QMimeData *mimeData(const QModelIndexList &indexes) const override;
	Qt::DropActions supportedDragActions() const override;
	Qt::DropActions supportedDropActions() const override;
	bool canDropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
	                     const QModelIndex &parent) const override;
	bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
	                  const QModelIndex &parent) override;
	// a drag that ends as a move asks the view to take the rows away; the
	// files have already gone through MoveHandler, and the rows follow the
	// disk, so nothing is removed here
	bool removeRows(int row, int count, const QModelIndex &parent = QModelIndex()) override;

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
	MoveHandler m_moveHandler;
	bool m_dragDrop = true;

	// a path as the file system compares it: lower case where case is ignored
	static QString key(const QString &absPath);
	bool inProject(const QString &path) const;
	// repaint the rows of these paths, for a new main or marker
	void refreshPaths(const QStringList &paths);
	QString toolTipFor(const QString &path, bool isMain) const;
	bool isManifest(const QString &path) const;
	// the absolute paths a drag of ours carries; empty when it is not ours
	static QStringList draggedPaths(const QMimeData *data);
};

#endif	// __PROJECTTREEMODEL_H
