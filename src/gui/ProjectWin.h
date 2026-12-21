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

#ifndef __PROJECTWIN_H
#define __PROJECTWIN_H

#include <QHash>
#include <QModelIndex>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "ProjectFileOps.h"

class AssetPreview;
class BasicProject;
class ProjectTreeModel;
class QAction;
class QAudioOutput;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QLabel;
class QMediaPlayer;
class QMimeData;
class QPushButton;
class QStackedWidget;
class QTreeView;

// What the Project window needs from the IDE around it. MainWindow
// implements it; the window itself knows nothing about tabs or menus.
// Several of these need an answer back ("may this open, changed file be
// renamed?"), which is why this is an interface and not a set of signals.
class ProjectHost {
public:
	virtual ~ProjectHost() = default;
	// no program running and the full IDE: anything that changes files,
	// opens tabs or inserts text may go ahead
	virtual bool canModifyFiles() const = 0;
	// open a program or text file of the project in a tab, as a file --
	// never as "open this project"
	virtual void openInEditor(const QString &absPath) = 0;
	// into the current tab at its cursor; nothing if there is none or it is read-only
	virtual void insertAtCursor(const QString &text) = 0;
	virtual void setMainFile(const QString &absPath) = 0;
	// Called BEFORE an operation touches paths that may be open in tabs.
	// Modified tabs: ask Save / Discard / Cancel once for all of them.
	// Returns false if the user cancelled.
	virtual bool prepareFilesForChange(const QStringList &absPaths, bool willDelete) = 0;
	// Called AFTER a rename or move (a folder counts too: map everything under it).
	virtual void filesMoved(const QHash<QString, QString> &oldToNew) = 0;
	// Called AFTER a delete: close those tabs without asking (already asked).
	virtual void filesDeleted(const QStringList &absPaths) = 0;
	virtual void requestNewProject() = 0;
	virtual void requestOpenProject() = 0;
	// a project folder (or its project.json) dropped on the empty window
	virtual void requestOpenProject(const QString &folderOrManifest) = 0;
};

// The contents of the Project dock: the open project's folder as a tree, or,
// with no project open, a few words on what a project is and two buttons to
// make or open one.
class ProjectWin : public QWidget {
	Q_OBJECT

public:
	explicit ProjectWin(ProjectHost *host, QWidget *parent = nullptr);
	~ProjectWin();

	void setProject(const BasicProject *p);			// nullptr = show the empty state
	// the project files whose tabs have unsaved changes (absolute paths)
	void setModifiedFiles(const QSet<QString> &absPaths);
	// select and show the file of the tab in front: its folders are opened,
	// nothing is closed, and the keyboard stays where it is
	void setCurrentFile(const QString &absPath);
	void refreshMainFile();							// after main changed
	// the open folders, relative to the root, for the project's session
	QStringList expandedFolders() const;
	void setExpandedFolders(const QStringList &rel);
	// a project with no stored session: its top-level folders start open
	void expandTopLevelFolders();
	void applyTheme();

signals:
	// the dock's title: "Project", or "Project — MyGame"
	void titleChanged(const QString &title);
	// for the status bar: a sound that plays, or could not be played
	void statusMessage(const QString &message);

public slots:
	void setRunState(int state);					// connected to MainWindow::setEditorRunState

protected:
	// the tree's own keys (Enter, Ctrl+C, F2, Del) -- see the constructor --
	// and files dropped on it from other programs (dropFromOutside())
	bool eventFilter(QObject *watched, QEvent *event) override;
	// a project folder dropped on the window while no project is open
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	ProjectHost *m_host;
	const BasicProject *m_project = nullptr;
	ProjectTreeModel *m_model = nullptr;
	bool m_running = false;
	QSet<QString> m_modified;
	// QFileSystemModel loads a folder only when asked, and later: what could
	// not be shown yet is kept here and tried again as folders arrive
	QSet<QString> m_pendingExpand;		// relative paths
	bool m_pendingTopLevel = false;
	QString m_pendingCurrent;

	AssetPreview *m_preview = nullptr;		// made the first time a picture is opened
	QMediaPlayer *m_player = nullptr;		// the same for a sound
	QAudioOutput *m_audio = nullptr;
	QString m_playing;						// the sound playing, or ""

	// The tree's menu items. They act on the selected items; with nothing
	// selected (a right click on empty space), on the project folder.
	QAction *m_actOpen;
	QAction *m_actOpenSystem;
	QAction *m_actShowIn;
	QAction *m_actInsertPath;
	QAction *m_actCopyPath;
	QAction *m_actSetMain;
	QAction *m_actNewModule;
	QAction *m_actNewFolder;
	QAction *m_actAddFiles;
	QAction *m_actRename;
	QAction *m_actDelete;

	QStackedWidget *m_stack;
	QWidget *m_emptyPage;
	QLabel *m_emptyLabel;
	QPushButton *m_newButton;
	QPushButton *m_openButton;
	QTreeView *m_tree;

	QString titleText() const;
	QString pathAt(const QModelIndex &index) const;
	// double-click, or Enter (fromKeyboard: a folder then opens or closes,
	// which a double-click does by itself)
	void activate(const QModelIndex &index, bool fromKeyboard);
	void updateEnabled();
	// the selected rows' paths; none = the project folder itself
	QStringList selectedPaths() const;
	QString relativePath(const QString &absPath) const;
	void showContextMenu(const QPoint &pos);
	// Open, by what the file is: a tab, the preview, the sound, or the
	// program the system opens it with
	void openPath(const QString &path);
	void openWithSystem(const QString &path);
	void showInFileManager(const QString &path);
	void previewImage(const QString &path);
	void toggleSound(const QString &path);
	void stopSound();
	void copyRelativePaths();
	void insertPaths();

	// New, Add, Rename and Delete (all through ProjectFileOps). The folder
	// they work in: the selected folder, or the project folder.
	QString targetFolder() const;
	void newModule();
	void newFolder();
	void addExistingFiles();
	void renameSelected();
	void deleteSelected();
	// asks for a name, says live why one cannot be used, and returns it
	// ("" = cancelled); dir is where it goes, current the name being renamed
	QString askName(const QString &title, const QString &label, const QString &dir,
	                const QString &initial, const QString &current = QString());
	// Replace / Keep Both / Skip for a name taken in the target, with "apply
	// to all"; one per copy or move, so "all" means the rest of that one
	ProjectFileOps::ConflictPolicy conflictAsker();
	// copies sources (from outside the project) into targetDir, or by kind
	// when routeByKind (dropped or added on empty space)
	void copyIntoProject(const QStringList &sources, const QString &targetDir, bool routeByKind);
	// items of the project dragged onto targetDir (ProjectTreeModel's MoveHandler)
	void moveIntoFolder(const QStringList &sources, const QString &targetDir);
	// a drag from another program over the tree; true when it was handled
	bool dropFromOutside(QObject *watched, QEvent *event);
	// the project folder a drag from another program carries, or ""
	static QString droppedProject(const QMimeData *mime);
	// where a file added on empty space goes: pictures and sounds to the
	// assets folder, programs to modules, .md to docs, the rest to the root
	QString folderForKind(const QString &file) const;
	void selectPath(const QString &absPath, bool expand);
	void showError(const QString &title, const QString &message);
	void applyPending();
	void collectExpanded(const QModelIndex &parent, QStringList *out) const;
};

#endif	// __PROJECTWIN_H
