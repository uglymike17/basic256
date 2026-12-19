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

class BasicProject;
class ProjectTreeModel;
class QLabel;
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

public slots:
	void setRunState(int state);					// connected to MainWindow::setEditorRunState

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
	void applyPending();
	void collectExpanded(const QModelIndex &parent, QStringList *out) const;
};

#endif	// __PROJECTWIN_H
