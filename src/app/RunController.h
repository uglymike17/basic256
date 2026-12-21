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


#ifndef __RUNCONTROLLER_H
#define __RUNCONTROLLER_H

#include <qglobal.h>

#include <QtWidgets/QTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStatusBar>
#ifdef BASIC256_ENABLE_TTS
#include <QtTextToSpeech/QTextToSpeech>
#else
class QTextToSpeech;
#endif
#include <QThread>
#include <QLocale>
class QTimer;   // guiHeartbeat below is only ever a pointer

#include "BasicEdit.h"
#include "BasicOutputPane.h"
#include "BasicGraph.h"
#include "Interpreter.h"
#include "ReplaceWin.h"

class RunController : public QObject
{
  Q_OBJECT
 public:
  RunController();
  ~RunController();
  ReplaceWin *replacewin;
  
 signals:
  void runHalted();
 
 public slots:
  void speakWords(QString);
  void executeSystem(QString);
  void inputEntered(QString text);
  void outputReady(QString text);
  void outputError(QString text);
  void outputClear();
  void outputLocate(int, int);
  void outputColor(int, int);
  void outputFont(QString, int, int, bool);
  void getTextCol();
  void getTextRow();
  void outputBackground(int);
  void outputScreen(int, int, bool);
  void getTextChar(int, int);
  void goutputReady();
  void resizeGraphWindow(int, int, qreal);
  void startDebug();
  void debugNextStep();
  void debugStoppedOnError();
  void showEditorForDebug();
  void pauseRun();
  void startRun();
  // Run > Run Current File: in a project, the tab in front rather than main,
  // still from the project root with project INCLUDE rules
  void startRunCurrentFile();
  void stopRun();				// user pressed the stop button
  void stopRunFinalized(bool ok);		// called when interperter finally finished stoprun and pass if there was an error or not
  void stepThrough();
  void stepBreakPoint();
  void stepOver();
  void stepOut();
  void showOnlineDocumentation();
  void showOnlineContextDocumentation();
  QString documentationLanguage();
  void showPreferences();
  void showReplace();
  void showFind();
  void findAgain();
  void mainWindowsVisible(int, bool);
  void dialogAlert(QString);
  void dialogConfirm(QString, int);
  void dialogPrompt(QString, QString);
  void dialogAllowPortInOut(QString);
  void dialogAllowSystem(QString);
  void dialogAllowFile(QString, QString);
  void dialogOpenFileDialog(QString, QString, QString);
  void dialogSaveFileDialog(QString, QString, QString);
  void offerDownload(QString, QByteArray);	// WASM: GIFEND hands the browser its file
  void playSound(QString, bool);
  void playSound(std::vector<std::vector<double>>, bool);
  void loadSoundFromArray(QString, QByteArray*);
  void soundStop(int);
  void soundPlay(int);
  void soundPause(int);
  void soundSeek(int, double);
  void soundFade(int, double, int, int);
  void soundVolume(int, double);
  //void soundExit();
  void soundPlayerOff(int);
  void soundSystem(int);
  void getClipboardImage();
  void getClipboardString();
  void setClipboardImage(QImage);
  void setClipboardString(QString);
  

 private:
  void showPreferencesWindow(bool advanced);

  // Decides what a Run means. Project mode: the current editor's file is inside the
  // active project -> run the project's main with the project root as current folder.
  // Otherwise: today's behaviour.
  struct RunTarget {
    QString code;
    QString sourceFile;    // absolute; "" for an unsaved program
    QString folder;        // becomes the current folder ("" = leave it)
    QString title;
    BasicEdit *editor;     // the tab errors and the debugger point at
    bool editorShowsCode;  // editor holds code, so its line numbers are the run's
    bool projectMode;
    QString error;         // set when there is nothing to run (main unreadable)
  };
  // forceCurrentFile (Run Current File): in project mode run current itself,
  // still from the project root and with project INCLUDE rules
  RunTarget resolveRunTarget(BasicEdit *current, bool forceCurrentFile = false);
  void runProgram(bool forceCurrentFile);
  // compile what target names; false (and the run stopped) on any error
  bool compileTarget(const RunTarget &target);
  void connectRunEditor(const RunTarget &target);
  // Run/Debug in the full IDE on a file of the project, whose main file has
  // neither a tab nor a file on disk any more (renamed or deleted outside
  // the IDE): the user is asked for a new main instead of getting a compile
  // error, and the run starts again once one is chosen
  bool projectMainMissing(bool forceCurrentFile) const;
  // Before Run/Debug of a project in the full IDE: with the preference
  // "Save project files automatically before Run" on (the default), save the
  // project first -- false if that failed, and the run must not start.
  bool saveProjectBeforeRun();
  // With it off: say which unsaved tabs the run does not see, since a run
  // reads its included files from disk
  void noteUnsavedProjectFiles(const RunTarget &target);
  // false while the run's editor is not showing the code being run (a project
  // run of a main that has no tab): its breakpoints are not the run's
  bool currentEditorShowsCode = true;
  Interpreter *i;
  bool paused;
  run_status oldStatus;
  QString bytefilename;
  QLocale *locale;
  BasicEdit *currentEditor;
  QTextToSpeech *speech;
  // Keeps the Windows GUI event loop ticking while a program runs -- see
  // startGuiHeartbeat() for why the refresh handshake needs it.
  QTimer *guiHeartbeat;
  void startGuiHeartbeat();
  void stopGuiHeartbeat();
};



#endif
