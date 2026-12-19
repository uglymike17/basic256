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


#ifndef __BASICEDIT_H
#define __BASICEDIT_H

#include <qglobal.h>

#include <QtWidgets/QApplication>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QMainWindow>
#include <QKeyEvent>
#include <QList>
#include <functional>
#include <QMimeData>

#include <QMimeDatabase>

#include "ViewWidgetIFace.h"

class CodeCompleter;
class CodeHinter;
class ProgramDiagnostics;
class ProgramSymbols;

class BasicEdit : public QPlainTextEdit, public ViewWidgetIFace
{
	Q_OBJECT

	public:
        BasicEdit(const QString &defaulttitle = QString());
		~BasicEdit();

        void saveFile(bool);
		// the bundled Examples/ folder, or "" when there is none (a dev build)
		static QString examplesDir();
		// true when file lies inside examplesDir() -- those are never overwritten
		static bool isInExamples(const QString &file);
		void findString(QString, bool, bool, bool);
        void replaceString(QString, QString, bool, bool, bool, bool);
		// docs page for the keyword, constant or module function under the
		// cursor ("case", "colorconstants", "modules#the-math-module"), or ""
		// when the cursor is on anything else
		QString getCurrentDocPage();
		void lineNumberAreaPaintEvent(QPaintEvent *event);
        void lineNumberAreaMouseClickEvent(QMouseEvent *event);
        void lineNumberAreaMouseWheelEvent(QWheelEvent *event);
		int lineNumberAreaWidth();
        QList<int> *breakPoints;
        void updateBreakPointsList();
		void setFont(QFont);
        int runState; //0 - stop, 1-run, 2-debug
        QString title;
        QString windowtitle;
        QString filename;
        QString path;
        QAction *action;
        // Where Save and Save As start for a program that has never been
        // saved; when unset or "" they start in the current folder, as they
        // always have. MainWindow points it at the open project's Modules
        // folder, so BasicEdit itself needs to know nothing about projects.
        std::function<QString()> defaultSaveDir;
        // labels, functions, subroutines and variables the program defines
        // (and the files it includes), kept up to date as it is edited
        ProgramSymbols *programSymbols() const { return symbols; }
        void setTitle(QString newTitle);
        void dropEvent(QDropEvent *event);
        void dragEnterEvent(QDragEnterEvent *event);
        bool undoButton;
        bool redoButton;
        bool copyButton;
        bool isBreakPoint();


	public slots:
		void saveProgram();
        void saveAllStep(int);
		void saveAsProgram();
        void cursorMove();
		void goToLine(int);
		void seekLine(int);
		void slotPrint();
		void beautifyProgram();
		void slotWhitespace(bool);
		void slotWrap(bool);
		// Repaint the pane, its gutter and its highlighting from EditorTheme.
		void applyTheme();
        void highlightCurrentLine();
		int  indentSelection();
		void unindentSelection();
        void clearBreakPoints();
        void toggleBreakPoint();
        void updateTitle();
        void setEditorRunState(int);
        void fileChangedOnDiskSlot(QString);
        // Read the file again into the editor, as one undoable change, and
        // mark it unmodified; false if it could not be read. The answer
        // "Yes" to "the file has changed, reload it?" and MainWindow, which
        // has just rewritten project.json itself, both use it.
        bool reloadFromDisk();


	signals:
		void changeStatusBar(QString);
        void updateWindowTitle(BasicEdit*);
        void addFileToRecentList(QString);
        void updateEditorButtons();
        void setCurrentEditorTab(BasicEdit*);
        // Emitted around writeFile()'s own write so MainWindow can drop the file
        // from its QFileSystemWatcher while we save it and pick it back up after.
        // Must be driven from the write itself, not from saveProgram(): the
        // overwrite prompt is non-modal (WASM RULE 2), so saveProgram() returns
        // long before the user answers it and the write actually happens.
        void unwatchFile(QString);
        void watchFile(QString);
        // the editor has just written its text to this file (Save, Save As,
        // Save All)
        void fileWritten(QString);


	protected:
		void keyPressEvent(QKeyEvent *);
        void resizeEvent(QResizeEvent *event);

	private:
		ProgramSymbols *symbols;
		CodeCompleter *completer = nullptr;
		CodeHinter *hinter = nullptr;
		ProgramDiagnostics *diagnostics = nullptr;
		// line being typed in (0-based block), whose problems wait until the
		// cursor leaves it; -1 = none
		int editingLine = -1;
		bool hideDiagnostic(int line) const;
		// the folder this program's INCLUDEs are found from
		QString includeFolder() const;
		// the breakpoint is one bit of the block's user state, which the
		// syntax highlighter shares (EditSyntaxHighlighter::BlockState)
		static bool hasBreakPoint(const QTextBlock &block);
		static void setBreakPoint(QTextBlock block, bool on);
		int currentLine;
		int startPos;
		int linePos;
        QWidget *lineNumberArea;
        int rightClickBlockNumber;
        int lastLineNumberAreaWidth = -1;
        bool fileChangedOnDiskFlag; //used to mark this event during running a program
        void handleFileChangedOnDisk();
#ifndef Q_OS_WASM
        void writeFile();
        void warnExamplesReadOnly();
#endif

	private slots:
        void updateLineNumberAreaWidth(int newBlockCount);
        void updateLineNumberArea(const QRect &, int);
        void slotUndoAvailable(bool);
        void slotRedoAvailable(bool);
        void slotCopyAvailable(bool);
        void actionWasTriggered();
};


#endif
