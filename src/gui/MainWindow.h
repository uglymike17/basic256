/** Copyright (C) 2006, Ian Paul Larsen.
 **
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


#ifndef __MAINWINDOW_H
#define __MAINWINDOW_H

#include <qglobal.h>

#include <functional>
#include <memory>

#include <QUrl>



#include <QtWidgets/QMainWindow>
#include <QtWidgets/QGridLayout>
#include <QtGui/QAction>
#include <QtGui/QActionGroup>
#include <QtWidgets/QMessageBox>
#include <QtGui/QShortcut>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QFontDialog>
#include <QtWidgets/QFileDialog>
#include <QClipboard>
#include <QFileSystemWatcher>

#include "BasicDock.h"
#include "BasicWidget.h"
#include "BasicOutputPane.h"
#include "BasicEdit.h"
#include "BasicGraph.h"
#include "VariableWin.h"
#include "ProjectWin.h"
#include "PreferencesWin.h"
#include "RunController.h"
#include "Settings.h"
#include "BasicProject.h"

#ifdef Q_OS_WASM
class QTimer;   // wasmSessionTimer below is only ever a pointer
#endif

// ProjectHost: what the Project window asks of the IDE (see ProjectWin.h)
class MainWindow : public QMainWindow, public ProjectHost
{
    Q_OBJECT
public:
  	MainWindow(QWidget * parent, Qt::WindowFlags f, QString localestring, int guistate, bool fullscreen = false);
	~MainWindow();
	void ifGuiStateRun();
    void ifGuiStateClose(bool ok);
	void closeEvent(QCloseEvent *);
    void changeEvent(QEvent *);
    void setRunState(int);
    void setDebugInCall(bool);	// the debugger stopped inside a GOSUB/CALL/function (enables Step Out)
    void dropEvent(QDropEvent *event);
    void dragEnterEvent(QDragEnterEvent *event);
    // a .kbs (or any text file), or a project folder / its project.json
    bool loadFile(QString);
#ifndef Q_OS_WASM
    // Projects (folders with a project.json). Desktop only: the browser build
    // has no folders to open.
    //
    // Open the project at folderOrManifest: the same project again brings its
    // main file to the front; another open project is closed first (and the
    // open given up if that close is cancelled). Returns false when the
    // project cannot be loaded.
    bool openProject(const QString &folderOrManifest);
    void newProjectDialog();                    // File > New Project...
    bool openProjectDialog();                   // File > Open Project...
    // save every modified tab of the project, then project.json if it changed;
    // false if anything is still unsaved
    bool saveProject();
    // the files of the open project whose tabs have unsaved changes (absolute)
    QStringList unsavedProjectFiles() const;
    // ask once about the project's unsaved tabs (Save All / Discard / Cancel),
    // then close them and the project; onDone(false) if the user cancelled.
    // Tabs that are not part of the project stay open.
    void closeProject(std::function<void(bool closed)> onDone);
    bool isProjectFile(BasicEdit *e) const;     // e->filename is inside the open project
    // File > Set as Project Main File, for the current tab
    void setCurrentAsProjectMain();
    // make absPath (a .kbs inside the project) the main file and save
    // project.json at once; false, after saying why, if that failed
    bool setProjectMain(const QString &absPath, const QString &what);
    // Run found the project's main file gone (and no tab holding it): ask
    // whether to choose another .kbs of the project as main; onDone(true)
    // once a new main is set and saved
    void askForNewProjectMain(std::function<void(bool chosen)> onDone);
    // File > Recent Projects: ProjectHistory/0.. hold project.json paths,
    // newest first; the menu is rebuilt from them each time it opens
    void updateRecentProjects();
    void addProjectToRecentList(const QString &manifestPath);
    void emptyRecentProjects();
    // Projects/<stateKey>: the project's open tabs (in tab order, relative to
    // the root, with their cursor positions), the active one and when it was
    // last opened. Stored when the project or the IDE is closed, restored
    // when it is opened; restore is false if no file could be opened.
    void storeProjectSession();
    bool restoreProjectSession();
    const BasicProject *project() const { return m_project.get(); }
#endif
    // the open tab editing file (canonical compare), or null
    BasicEdit *editorForFile(const QString &file) const;
#ifdef Q_OS_WASM
    void loadFileContent(QString fileName, const QByteArray &content);
    void hidePlayerChrome();
    // Re-open whatever the last visit left in the editor. Returns false when
    // there is nothing worth restoring, so the caller falls back to a blank
    // document. Call before enableWasmSessionAutosave().
    bool restoreWasmSession();
    // Start mirroring the editor into /persist. Only the full IDE calls this;
    // a URL-launched player must not overwrite the user's own session.
    void enableWasmSessionAutosave();
#endif
    void resizeToFitGraph(int canvasW, int canvasH);

    

	// Main IU Widgets
	BasicWidget * editwin_widget;
	BasicWidget * outwin_widget;
	BasicWidget * graphwin_widget;
	BasicWidget * varwin_widget;

	// file menu and choices
	QMenu * filemenu;
    QMenu * filemenu_recentfiles;
    QAction * filemenu_new_act;
	QAction * filemenu_open_act;
	QAction * filemenu_openexample_act;
	QAction * filemenu_save_act;
    QAction * filemenu_saveas_act;
    QAction * filemenu_saveall_act;
    QAction * filemenu_print_act;
    QAction * filemenu_exit_act;
    QAction * filemenu_close_act;
    QAction * filemenu_closeall_act;
    // project items: desktop only, so null in the browser build
    QAction * filemenu_newproject_act = nullptr;
    QAction * filemenu_openproject_act = nullptr;
    QAction * filemenu_saveproject_act = nullptr;
    QAction * filemenu_closeproject_act = nullptr;
    QAction * filemenu_setmain_act = nullptr;
    QMenu * filemenu_recentprojects = nullptr;
    QAction * recentprojects_act[SETTINGSGROUPHISTN] = {};
    QAction * recentprojects_empty_act = nullptr;

    // recent files submenu
    QAction * recentfiles_act[SETTINGSGROUPHISTN];
    QAction * recentfiles_empty_act;

	// edit menu and choices
	QMenu * editmenu;
	QAction *undoact;
	QAction *redoact;
	QAction *cutact;
	QAction *copyact;
	QAction *pasteact;
	QAction *selectallact;
	QAction *findact;
	QAction *findagain;
	QAction *replaceact;
	QAction *beautifyact;
	QAction *prefact;

	// view menu
	QMenu *viewmenu;
	QAction *editwin_visible_act;
	QAction *outwin_visible_act;
	QAction *graphwin_visible_act;
	QAction *varwin_visible_act;
	QAction *projwin_visible_act;
	QAction *edit_whitespace_act;
	QAction *edit_wrap_act;
	QAction *graph_grid_visible_act;
	QAction *fontact;
	QAction *main_toolbar_visible_act;
	QAction *outwin_toolbar_visible_act;
	QAction *graphwin_toolbar_visible_act;
    QMenu *viewmenu_theme;
    QActionGroup *viewmenu_theme_group;
    QAction *viewmenu_theme_system;
    QAction *viewmenu_theme_light;
    QAction *viewmenu_theme_dark;
    QMenu * viewmenu_zoom;
    QActionGroup *viewmenu_zoom_group;
    QAction *viewmenu_zoom_1_4;
    QAction *viewmenu_zoom_1_2;
    QAction *viewmenu_zoom_1_1;
    QAction *viewmenu_zoom_2_1;
    QAction *viewmenu_zoom_3_1;
    QAction *viewmenu_zoom_4_1;

	// run menu
	QMenu *runmenu;
	QAction * runact;
	QAction * runcurrentact = nullptr;	// Run Current File: only while a project is open
	QAction * debugact;
	QAction * stepact;
	QAction * stepoveract;
	QAction * stepoutact;
	bool debugInCall = false;
	QAction * bpact;
	QAction * pauseact;
    QAction * stopact;
    QAction * clearbreakpointsact;

    // window menu
    QMenu *windowmenu;

    // help menu
    QAction * onlinehact;
    QAction * docact;
    QAction * helpthis;
    QAction * checkupdate;

    RunController *rc;
    QFont editorFont;
    // false => editorFont is derived from the system font on every launch (so it
    // tracks the system text size, like the menus); true => the user picked one in
    // Options > Font and it is pinned. See MainWindow::defaultEditorFont().
    bool fontUserSet = false;
    static QFont defaultEditorFont();


	QString localecode;
	QLocale *locale;
	
signals:
    void setEditorRunState(int);
    void saveAllStep(int);

public:
    // ProjectHost
    bool canModifyFiles() const override;
    void openInEditor(const QString &absPath) override;
    void insertAtCursor(const QString &text) override;
    void setMainFile(const QString &absPath) override;
    bool prepareFilesForChange(const QStringList &absPaths, bool willDelete) override;
    void filesMoved(const QHash<QString, QString> &oldToNew) override;
    void filesDeleted(const QStringList &absPaths) override;
    void requestNewProject() override;
    void requestOpenProject() override;
    void requestOpenProject(const QString &folderOrManifest) override;

public slots:
  void updateStatusBar(QString);
  void updateWindowTitle(BasicEdit *);
  void newProgram();
  void updateEditorButtons();
  void showReleasesPage(void);
  void makeRoomForEditor();

private:
	BasicDock * outwin_dock;
	BasicDock * graphwin_dock;
	QScrollArea * graph_scroll;
	BasicDock * varwin_dock;
	// the Project window: shown when a project is opened, hidden when it is
	// closed, and never in the run modes or the browser
	BasicDock * projwin_dock;
	ProjectWin * projwin;
    QTabWidget *editwintabs;


	QToolBar *main_toolbar;
    
	// SEE GUISTATE* Constants
	void configureGuiState();
    bool guiFullScreen;
	
	void loadCustomizations();
	void saveCustomizations();
    void clampEditorWidth();
    void clampGraphDock();
    void finishCloseAllPrograms(bool doit, std::function<void(bool)> onDone);
    BasicEdit* newEditor(QString title);
#ifdef Q_OS_WASM
    // Browser session persistence -- see the block above saveWasmSession() in
    // MainWindow.cpp. Null unless enableWasmSessionAutosave() has been called.
    QTimer *wasmSessionTimer;
    void saveWasmSession();
#endif
    int untitledNumber;
    int runState;
    // the open project, null = none. BasicProject::active() points at it.
    std::unique_ptr<BasicProject> m_project;
#ifndef Q_OS_WASM
    // a project waiting for the open one to close (see openProject())
    std::unique_ptr<BasicProject> m_pendingProject;
    // set while one project is closed to make way for another: no empty
    // Untitled tab is made in between
    bool m_replacingProject = false;
    bool activateProject(std::unique_ptr<BasicProject> project, const QStringList &warnings);
    void finishCloseProject();
    // a tab has written path; for project.json the manifest is read again
    void projectFileWritten(const QString &path);
    // m_project->reload(), then everything that shows the manifest; on a
    // broken project.json says why and keeps the settings in use
    bool reloadProjectManifest();
#endif
    // enable/show the project menu items for the open project, the current
    // tab and the run state (no-op in the browser build)
    void updateProjectActions();
    // the tab's icon and tooltip, which show whether the file is the open
    // project's main, another file of it, or not in it
    QIcon tabIconFor(BasicEdit *e) const;
    void decorateTab(int i);
    void updateTabDecorations();
    // tell the Project window which of the project's files have unsaved
    // changes in a tab (its "  ●" markers)
    void updateProjectModifiedMarkers();
    // the open tabs of these files, or of files below these folders
    QList<BasicEdit *> tabsAtOrUnder(const QStringList &absPaths) const;
    // loadFile() without the project check: opens s as a program
    // confirmed: the user chose this file before (a restored project
    // session), so the "not a text file / not .kbs, load anyway?" questions
    // are not asked again
    bool loadProgramFile(QString s, bool confirmed = false);
    // Set just before calling qApp->quit() from closeEvent()'s async completion
    // callback. QApplication's handling of the resulting QEvent::Quit calls
    // closeAllWindows(), which re-invokes closeEvent() on this same window
    // *before* the event loop actually exits -- without this flag that
    // re-entrant call would ignore() the event again (same as the original,
    // not-yet-confirmed call), which makes closeAllWindows() report failure,
    // which makes Qt abort the quit, leaving us to schedule another
    // qApp->quit() and loop forever. Once set, closeEvent() just accepts.
    bool quitConfirmed;
    QFileSystemWatcher *fileSystemWatcher;

	// void pointer to the run controller
	// can't specify type because of circular reference
	//void *rcvoidpointer;		

private slots:
    void updateRecent();
    void updateWindowMenu();
    void emptyRecent();
    void addFileToRecentList(QString);
    void about();
    void openRecent();
    void dialogFontSelect();
    void themeGroupActionEvent(QAction*);
    // Repaint every editor tab and the output pane from the current theme.
    void applyEditorTheme();
    void activeEditorPrint();
    void activeEditorSaveProgram();
    void activeEditorSaveAsProgram();
    void unwatchFile(QString);
    void watchFile(QString);
    void activeEditorUndo();
    void activeEditorRedo();
    void activeEditorCut();
    void activeEditorCopy();
    void activeEditorPaste();
    void activeEditorSelectAll();
    void activeEditorBeautifyProgram();
    void activeEditorClearBreakPoints();
    void currentEditorTabChanged(int);
    void closeEditorTab(int);
#ifdef Q_OS_WASM
    void scheduleWasmSessionSave();
#endif
    void loadProgram();
    void openExample();
    void activeEditorCloseTab();
    void closeAllPrograms(std::function<void(bool)> onDone);
    void closeAllProgramsSlot();
    void setCurrentEditorTab(BasicEdit*);
    void saveAll();
    void updateBreakPointsAction();
    void zoomGroupActionEvent(QAction*);
    void graphDockMoved();
};

#endif
