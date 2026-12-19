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

#include <math.h>
#include <iostream>

#include <QProcess>
#include <QDesktopServices>
#include <QMutex>
#include <QWaitCondition>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QApplication>
#include <QFileDialog>
#include <QClipboard>
#include <QTimer>
#include <QPointer>
#include <QEventLoop>
#include <QDebug>


#include "RunController.h"
#include "MainWindow.h"
#include "BasicProject.h"
#include "Settings.h"
#include "EditorTheme.h"
#include "md5.h"
#include "Sleeper.h"

#ifdef WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <servprov.h>
#include <string>
#include <cstdlib>
//	#include <mmsystem.h>
#else
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#endif

#ifdef LINUX
// sys/soundcard.h instead of linux/soundcard.h in Debian so that we don't
// FTBFS on kfreebsd (See Debian bug #594164).
#include <sys/soundcard.h>
#endif


extern QMutex* mymutex;
extern QMutex* mydebugmutex;
extern QWaitCondition* waitCond;
extern QWaitCondition* waitDebugCond;

extern MainWindow * mainwin;
extern int guiState;
extern BasicEdit * editwin;
extern BasicOutputPane * outwin;
extern BasicGraph * graphwin;
extern VariableWin * varwin;
extern BasicKeyboard * basicKeyboard;
extern Error *error;

SoundSystem *sound;


#ifdef Q_OS_WASM
// --- SAY via the browser's Web Speech API ---------------------------------
// Qt for WebAssembly ships no TextToSpeech backend at all (so
// BASIC256_ENABLE_TTS is OFF for wasm and QTextToSpeech is never
// linked/constructed); drive window.speechSynthesis directly instead.
//
// SAY blocks on desktop. On WASM the thing that blocks is the *interpreter
// thread* -- OP_SAY does emit(speakWords) then waitCond->wait(), and a worker
// thread is allowed to block (RULE 2). speakWords() itself runs on the MAIN
// thread and must NOT block or spin: without Asyncify the main thread only
// delivers browser events -- speechSynthesis's onend AND the Stop button --
// when it returns to the event loop. So speakWords() is fire-and-forget, and
// the onend/onerror callback wakes the interpreter via basic256SayFinished().
// (The earlier version spun a QEventLoop on the main thread here, which froze
// the whole tab: onend could never fire and Stop could never be delivered.)
//
// NB (same trap as WasmAudioSink::onended): makeDynCall does not expand
// inside EM_JS on this Qt 6.11.1/emsdk 4.0.7 toolchain, so the JS callbacks
// call the extern "C" EMSCRIPTEN_KEEPALIVE export directly, typeof-guarded.
#include <emscripten.h>
#include <emscripten/em_js.h>
#include "WasmLaunch.h"

EM_JS(void, wasmSay, (const char* utf8), {
    var text = UTF8ToString(utf8);
    var synth = window.speechSynthesis;
    var wake = function() {
        if (typeof _basic256SayFinished !== "undefined") { _basic256SayFinished(); }
        else if (typeof Module !== "undefined" && Module._basic256SayFinished) { Module._basic256SayFinished(); }
    };
    // Kill any timers still running from a prior utterance so at most one set
    // ever exists (normally its own onend already cleared them -- SAY is
    // serialized, the interpreter can't start the next one until this one wakes
    // it, so there is no live overlap; this is belt-and-suspenders).
    var clearTimers = function() {
        if (Module.__b256SayKeepAlive) { clearInterval(Module.__b256SayKeepAlive); Module.__b256SayKeepAlive = 0; }
        if (Module.__b256SayWatchdog)  { clearInterval(Module.__b256SayWatchdog);  Module.__b256SayWatchdog = 0; }
    };
    clearTimers();
    if (!synth) {
        wake();  // no Web Speech support -- wake immediately so SAY doesn't hang
        return;
    }

    // Safari/WebKit proper, excluding the Chromium and Firefox wrappers that
    // also carry AppleWebKit in their UA string on iOS.
    var isWebKit = /AppleWebKit/.test(navigator.userAgent) &&
                   !/Chrome|Chromium|CriOS|Edg|FxiOS/.test(navigator.userAgent);

    var finished = false;
    var done = function() {
        if (finished) return;   // onend, onerror and the watchdog all land here
        finished = true;
        clearTimers();
        // getVoices() is async (voiceschanged); we deliberately use the default
        // voice rather than block for a specific one.
        wake();
    };

    var speakNow = function() {
        var u = new SpeechSynthesisUtterance(text);
        u.onend = done;
        u.onerror = done;
        try { synth.speak(u); } catch (e) { done(); return; }

        // Chrome silently stops speaking after ~15s and may never fire onend on
        // a long utterance; a periodic pause()+resume() under that window keeps
        // it going (the standard Web Speech keepalive). Never on WebKit:
        // pause() is broken there and can wedge the queue for good, which is
        // itself a way to lose onend -- exactly what killed a multi-sentence
        // SAY on iPad while a short one survived.
        if (!isWebKit) {
            Module.__b256SayKeepAlive = setInterval(function() {
                if (synth.speaking) { synth.pause(); synth.resume(); }
            }, 10000);
        }

        // Watchdog: do not trust the events to arrive at all. iOS discards an
        // utterance queued without a live user activation and fires NEITHER
        // onend nor onerror, which parks the interpreter in OP_SAY forever
        // (the reported "SAY freezes the program but Stop still works").
        // Poll the engine instead -- once speech has started and then stopped,
        // or if it never starts within the grace period, wake the interpreter.
        var ticks = 0, everSpoke = false;
        Module.__b256SayWatchdog = setInterval(function() {
            ticks++;
            if (synth.speaking || synth.pending) { everSpoke = true; return; }
            if (everSpoke || ticks >= 12) done();   // 12 ticks == 3s to get going
        }, 250);
    };

    // The voice list loads asynchronously: on a cold page getVoices() is []
    // until the engine fires voiceschanged, and an utterance handed to speak()
    // during that window is accepted and then silently produces no sound at
    // all -- no onend, no onerror. That is why SAY worked only once the page
    // had been reloaded: the second load found the list already warm. Wait for
    // it, but never longer than 1.5s, so a browser that reports no voices ever
    // (and may still speak with an engine default) is not blocked by this.
    var withVoices = function(go) {
        var have = 0;
        try { have = synth.getVoices ? synth.getVoices().length : 1; } catch (e) { have = 1; }
        if (have > 0) { go(); return; }
        var ran = false;
        var once = function() { if (ran) return; ran = true; go(); };
        try { synth.addEventListener("voiceschanged", once); } catch (e) {}
        setTimeout(once, 1500);
    };

    // Do not cancel and speak in the same turn -- a long-standing WebKit bug
    // leaves the queue wedged and the new utterance then reports nothing ever.
    // Only cancel when there is genuinely something to stop, and let it settle
    // first. (The previous unconditional synth.cancel() immediately before
    // speak() ran into this on every single SAY.)
    //
    // On WebKit do not cancel at all. WasmMediaUnlock speaks a silent primer
    // from the first gesture, and on a cold page that primer is exactly the
    // utterance the empty voice list swallows -- it then sits in the queue as
    // pending, so this branch was taken on the FIRST SAY of every run,
    // cancelled it, and wedged the queue as the comment above describes.
    // Queueing behind it instead is safe: SAY is serialized by the
    // interpreter, so the primer is the only thing that can be ahead of us.
    if (!isWebKit && (synth.speaking || synth.pending)) {
        synth.cancel();
        withVoices(function() { setTimeout(speakNow, 120); });
    } else {
        withVoices(speakNow);
    }
});

EM_JS(void, wasmSayCancel, (), {
    if (Module.__b256SayKeepAlive) { clearInterval(Module.__b256SayKeepAlive); Module.__b256SayKeepAlive = 0; }
    if (Module.__b256SayWatchdog)  { clearInterval(Module.__b256SayWatchdog);  Module.__b256SayWatchdog = 0; }
    if (window.speechSynthesis) { window.speechSynthesis.cancel(); }
});

extern "C" EMSCRIPTEN_KEEPALIVE void basic256SayFinished()
{
    // onend/onerror (main thread): the utterance is finished or was cancelled --
    // wake the interpreter thread blocked in OP_SAY's waitCond->wait(). mymutex
    // makes this safe if the wait has not quite started yet (standard condition-
    // variable pattern); a wakeAll with no waiter is a harmless no-op, so onend
    // and onerror both routing here needs no extra guard.
    mymutex->lock();
    waitCond->wakeAll();
    mymutex->unlock();
}
#endif // Q_OS_WASM


RunController::RunController() {
	sound = NULL;
	speech = NULL;
	guiHeartbeat = NULL;
	i = new Interpreter(mainwin->locale, graphwin->graphics, basicKeyboard);

	replacewin = NULL;

	//signals for the Interperter (i)
	QObject::connect(i, SIGNAL(debugNextStep()), this, SLOT(debugNextStep()));
	QObject::connect(i, SIGNAL(debugStoppedOnError()), this, SLOT(debugStoppedOnError()));
	QObject::connect(i, SIGNAL(dialogAlert(QString)), this, SLOT(dialogAlert(QString)));
	QObject::connect(i, SIGNAL(dialogConfirm(QString, int)), this, SLOT(dialogConfirm(QString, int)));
	QObject::connect(i, SIGNAL(dialogPrompt(QString, QString)), this, SLOT(dialogPrompt(QString, QString)));
	QObject::connect(i, SIGNAL(dialogAllowPortInOut(QString)), this, SLOT(dialogAllowPortInOut(QString)));
	QObject::connect(i, SIGNAL(dialogAllowSystem(QString)), this, SLOT(dialogAllowSystem(QString)));
	QObject::connect(i, SIGNAL(dialogAllowFile(QString,QString)), this, SLOT(dialogAllowFile(QString,QString)));
	QObject::connect(i, SIGNAL(dialogOpenFileDialog(QString,QString,QString)), this, SLOT(dialogOpenFileDialog(QString,QString,QString)));
	QObject::connect(i, SIGNAL(dialogSaveFileDialog(QString,QString,QString)), this, SLOT(dialogSaveFileDialog(QString,QString,QString)));
	QObject::connect(i, SIGNAL(offerDownload(QString,QByteArray)), this, SLOT(offerDownload(QString,QByteArray)));

	//QObject::connect(i, SIGNAL(executeSystem(QString)), this, SLOT(executeSystem(QString)));
	QObject::connect(i, SIGNAL(goutputReady()), this, SLOT(goutputReady()));
	QObject::connect(i, SIGNAL(resizeGraphWindow(int, int, qreal)), this, SLOT(resizeGraphWindow(int, int, qreal)));
	QObject::connect(i, SIGNAL(mainWindowsVisible(int, bool)), this, SLOT(mainWindowsVisible(int, bool)));
	QObject::connect(i, SIGNAL(outputReady(QString)), this, SLOT(outputReady(QString)));
	QObject::connect(i, SIGNAL(outputError(QString)), this, SLOT(outputError(QString)));
	//QObject::connect(i, SIGNAL(stopRun()), this, SLOT(stopRun()));
	QObject::connect(i, SIGNAL(stopRunFinalized(bool)), this, SLOT(stopRunFinalized(bool)));
	QObject::connect(i, SIGNAL(speakWords(QString)), this, SLOT(speakWords(QString)));
	QObject::connect(i, SIGNAL(outputLocate(int, int)), this, SLOT(outputLocate(int, int)));
	QObject::connect(i, SIGNAL(outputColor(int, int)), this, SLOT(outputColor(int, int)));
	QObject::connect(i, SIGNAL(outputFont(QString, int, int, bool)), this, SLOT(outputFont(QString, int, int, bool)));
	QObject::connect(i, SIGNAL(getTextCol()), this, SLOT(getTextCol()));
	QObject::connect(i, SIGNAL(getTextRow()), this, SLOT(getTextRow()));
	QObject::connect(i, SIGNAL(outputBackground(int)), this, SLOT(outputBackground(int)));
	QObject::connect(i, SIGNAL(outputScreen(int, int, bool)), this, SLOT(outputScreen(int, int, bool)));
	QObject::connect(i, SIGNAL(getTextChar(int, int)), this, SLOT(getTextChar(int, int)));

	QObject::connect(i, SIGNAL(playSound(QString, bool)), this, SLOT(playSound(QString, bool)));
	QObject::connect(i, SIGNAL(playSound(std::vector<std::vector<double>>, bool)), this, SLOT(playSound(std::vector<std::vector<double>>, bool)));
	QObject::connect(i, SIGNAL(loadSoundFromArray(QString, QByteArray*)), this, SLOT(loadSoundFromArray(QString, QByteArray*)));
	QObject::connect(i, SIGNAL(soundStop(int)), this, SLOT(soundStop(int)));
	QObject::connect(i, SIGNAL(soundPlay(int)), this, SLOT(soundPlay(int)));
	QObject::connect(i, SIGNAL(soundPause(int)), this, SLOT(soundPause(int)));
	QObject::connect(i, SIGNAL(soundSeek(int, double)), this, SLOT(soundSeek(int, double)));
	QObject::connect(i, SIGNAL(soundFade(int, double, int, int)), this, SLOT(soundFade(int, double, int, int)));
	QObject::connect(i, SIGNAL(soundVolume(int, double)), this, SLOT(soundVolume(int, double)));
	//QObject::connect(i, SIGNAL(soundExit()), this, SLOT(soundExit()));
	QObject::connect(i, SIGNAL(soundPlayerOff(int)), this, SLOT(soundPlayerOff(int)));
	QObject::connect(i, SIGNAL(soundSystem(int)), this, SLOT(soundSystem(int)));

	QObject::connect(i, SIGNAL(getClipboardImage()), this, SLOT(getClipboardImage()));
	QObject::connect(i, SIGNAL(getClipboardString()), this, SLOT(getClipboardString()));
	QObject::connect(i, SIGNAL(setClipboardImage(QImage)), this, SLOT(setClipboardImage(QImage)));
	QObject::connect(i, SIGNAL(setClipboardString(QString)), this, SLOT(setClipboardString(QString)));

	QObject::connect(i, SIGNAL(outputClear()), this, SLOT(outputClear()));
	QObject::connect(i, SIGNAL(getInput()), outwin, SLOT(getInput()));

	// for debugging and controlling the variable watch window
	QObject::connect(i, SIGNAL(varWinAssign(Variables**, int, int)), varwin,
		SLOT(varWinAssign(Variables**, int, int)), Qt::BlockingQueuedConnection);
	QObject::connect(i, SIGNAL(varWinAssign(Variables**, int, int, int, int)), varwin,
		SLOT(varWinAssign(Variables**, int, int, int, int)), Qt::BlockingQueuedConnection);
	QObject::connect(i, SIGNAL(varWinAssign(Variables**, int, int, QString)), varwin,
		SLOT(varWinAssign(Variables**, int, int, QString)), Qt::BlockingQueuedConnection);
	QObject::connect(i, SIGNAL(varWinDropLevel(int)), varwin,
		SLOT(varWinDropLevel(int)), Qt::BlockingQueuedConnection);
	QObject::connect(i, SIGNAL(varWinRebuildBegin()), varwin,
		SLOT(varWinRebuildBegin()), Qt::BlockingQueuedConnection);
	QObject::connect(i, SIGNAL(varWinRebuildEnd()), varwin,
		SLOT(varWinRebuildEnd()), Qt::BlockingQueuedConnection);

	QObject::connect(this, SIGNAL(runHalted()), i, SLOT(runHalted()));

	QObject::connect(outwin, SIGNAL(inputEntered(QString)), this, SLOT(inputEntered(QString)));


}

RunController::~RunController() {
	if(replacewin!=NULL) replacewin->close();
	stopRun();
	i->wait();
	delete i;
}


void
RunController::speakWords(QString text) {
	// USE QtTestToSpeech API for ALL PLATFORMS
	
	// List the available engines.
	//QStringList engines = QTextToSpeech::availableEngines();
	//qDebug() << "Available engines:";
	//for (auto engine : engines) {
	//	qDebug() << "  " << engine;
	//}

	// List the available locales.
	//qDebug() << "Available locales:";
	//for (auto locale : speech->availableLocales()) {
	//	qDebug() << "  " << locale;
	//}
	// Set locale.
	//speech->setLocale(speech->availableLocales()[0]);
	// List the available voices.
	//qDebug() << "Available voices:";
	//for (auto voice : speech->availableVoices()) {
	//qDebug() << "  " << voice.name();
	//}
	// Display properties.
	//qDebug() << "Locale:" << speech->locale();
	//qDebug() << "Pitch:" << speech->pitch();
	//qDebug() << "Rate:" << speech->rate();
	//qDebug() << "Voice:" << speech->voice().name();
	//qDebug() << "Volume:" << speech->volume();
	
#ifdef Q_OS_WASM
	if (text.length() != 0) {
		// Fire-and-forget: start speaking and return immediately so the main
		// thread keeps servicing the browser event loop -- it must NOT block or
		// spin here, or speechSynthesis's onend and the Stop button could never
		// be delivered (that froze the tab in the first version). The interpreter
		// thread stays blocked in OP_SAY's waitCond->wait(); basic256SayFinished()
		// (onend/onerror) wakes it, and Stop wakes it via stopRun() (which also
		// calls wasmSayCancel() to silence speech). Return so we do NOT fall
		// through to the unconditional wake at the end of this function.
		wasmSay(text.toUtf8().constData());
		return;
	}
	// empty text: nothing to speak -- fall through to wake the interpreter now.
#elif defined(BASIC256_ENABLE_TTS)
	if (text.length() != 0) {
		// Say something.
		speech->say(text);

		// wait for speech to start or error
		if(i && !i->isStopping() && !i->isStopped() && speech && speech->state()==QTextToSpeech::Ready){
			while (speech->state()==QTextToSpeech::Ready) {
				QEventLoop *loop = new QEventLoop();
				QObject::connect(speech, SIGNAL(stateChanged(QTextToSpeech::State)), loop, SLOT(quit()));
				while(i && !i->isStopping() && !i->isStopped() && speech && speech->state() == QTextToSpeech::Ready){
					loop->processEvents(QEventLoop::AllEvents, 500);
				}
				delete (loop);
			}
		}
		// wait for started speech to finish
		if(i && !i->isStopping() && !i->isStopped() && speech && speech->state()==QTextToSpeech::Speaking){
			QEventLoop *loop = new QEventLoop();
			QObject::connect(speech, SIGNAL(stateChanged(QTextToSpeech::State)), loop, SLOT(quit()));
			while(i && !i->isStopping() && !i->isStopped() && speech && speech->state() == QTextToSpeech::Speaking){
				loop->processEvents(QEventLoop::AllEvents, 500);
			}
			delete (loop);
		}
	}
	if (speech && speech->state() == QTextToSpeech::Error) {
		qCritical() << "TTS state is Error after say() (reason" << int(speech->errorReason()) << "):" << speech->errorString();
	}
#else
	(void)text;
	error->q(ERROR_NOTAVAILABLE);
#endif
	//tell the interpreter we are finally done
	mymutex->lock();
	waitCond->wakeAll();
	mymutex->unlock();
}
 
void
RunController::executeSystem(QString text) {
	// need to implement system as a function to return process output
	// and to handle input
	// (dead code today -- its only wiring, above, is commented out -- but
	// gated the same as OP_SYSTEM/Interpreter::cleanup()'s sys->kill() since
	// Qt for WebAssembly's QProcess has a deleted default constructor: it
	// cannot be instantiated at all there, not even as a local variable.)
#ifdef BASIC256_ENABLE_PROCESS
	QProcess sy;

	QStringList parts = QProcess::splitCommand(text);
	if (!parts.isEmpty()) {
		sy.start(parts.takeFirst(), parts);
	}
	if (sy.waitForStarted()) {
		if (!sy.waitForFinished()) {
			//QByteArray result = sy.readAll();
		}
	}
#else
	(void)text;
#endif

	mymutex->lock();
	waitCond->wakeAll();
	mymutex->unlock();
}


RunController::RunTarget
RunController::resolveRunTarget(BasicEdit *current, bool forceCurrentFile) {
	RunTarget t;
	t.editor = current;
	t.editorShowsCode = true;
	t.projectMode = false;
	t.code = current->toPlainText();
	t.sourceFile = current->filename;
	t.folder = current->path;
	t.title = current->title;

	const BasicProject *project = BasicProject::active();
	if (!project || current->filename.isEmpty() || !project->contains(current->filename)) return t;

	// A file of the active project: Run means the project, whichever of its
	// files is in front, so main runs with the project root as the current
	// folder. That folder is also what Interpreter::run() hands FileSecurity
	// as the program root, so the whole project may be read without asking.
	t.projectMode = true;
	t.folder = project->root();
	if (forceCurrentFile) {
		// a module tried on its own: its own text and name, but the project's
		// folder and INCLUDE search, so its paths mean what they do in a run
		return t;
	}
	t.sourceFile = project->mainFile();
	t.title = project->name();
	BasicEdit *mainEditor = mainwin->editorForFile(project->mainFile());
	if (mainEditor) {
		t.editor = mainEditor;
		t.code = mainEditor->toPlainText();
		return t;
	}
	// main is not open (its tab was closed): run what is on disk. The current
	// tab stays the editor, but its line numbers are not the run's.
	t.editorShowsCode = false;
	QFile f(project->mainFile());
	if (!f.open(QIODevice::ReadOnly)) {
		t.code.clear();
		t.error = tr("Unable to read the project's main file '%1'").arg(project->mainRelative());
		return t;
	}
	t.code = QString::fromUtf8(f.readAll());
	f.close();
	return t;
}

bool
RunController::compileTarget(const RunTarget &target) {
	if (!target.error.isEmpty()) {
		outputError(tr("COMPILE ERROR") + QStringLiteral(": ") + target.error + QStringLiteral(".\n"));
		return false;
	}
	if (!target.folder.isEmpty())
		QDir::setCurrent(target.folder);
	return i->compileProgram((target.code + "\n").toUtf8().data(), target.sourceFile) >= 0;
}

// Point the interpreter's line signals at the editor the run belongs to. Not
// connected when that editor does not hold the code being run (a project
// whose main has no open tab): its line numbers would land on the wrong file.
void
RunController::connectRunEditor(const RunTarget &target) {
	currentEditor = target.editor;
	currentEditorShowsCode = target.editorShowsCode;
	i->programTitle = target.title;
	if (!target.editorShowsCode) return;
	QObject::connect(i, SIGNAL(goToLine(int)), currentEditor, SLOT(goToLine(int)));
	QObject::connect(i, SIGNAL(seekLine(int)), currentEditor, SLOT(seekLine(int)), Qt::BlockingQueuedConnection);
}

bool
RunController::projectMainMissing(bool forceCurrentFile) const {
#ifndef Q_OS_WASM
	if (guiState != GUISTATENORMAL || forceCurrentFile || !editwin) return false;
	const BasicProject *project = BasicProject::active();
	if (!project || editwin->filename.isEmpty() || !project->contains(editwin->filename)) return false;
	if (mainwin->editorForFile(project->mainFile())) return false;   // its tab is run
	return !QFileInfo(project->mainFile()).isFile();
#else
	(void)forceCurrentFile;
	return false;
#endif
}

bool
RunController::saveProjectBeforeRun() {
#ifndef Q_OS_WASM
	if (guiState != GUISTATENORMAL || !editwin) return true;
	const BasicProject *project = BasicProject::active();
	if (!project || editwin->filename.isEmpty() || !project->contains(editwin->filename)) return true;
	SETTINGS;
	if (!settings.value(SETTINGSPROJECTSAUTOSAVE, SETTINGSPROJECTSAUTOSAVEDEFAULT).toBool()) return true;
	// saveProject() has said what could not be saved
	return mainwin->saveProject();
#else
	return true;
#endif
}

void
RunController::noteUnsavedProjectFiles(const RunTarget &target) {
#ifndef Q_OS_WASM
	if (guiState != GUISTATENORMAL || !target.projectMode) return;
	const BasicProject *project = BasicProject::active();
	if (!project) return;
	SETTINGS;
	if (settings.value(SETTINGSPROJECTSAUTOSAVE, SETTINGSPROJECTSAUTOSAVEDEFAULT).toBool()) return;
	// The file that runs is compiled from its tab, unsaved changes and all
	// (main, or the current file for Run Current File); every other file
	// comes from disk through INCLUDE.
	QStringList stale;
	const QStringList unsaved = mainwin->unsavedProjectFiles();
	for (const QString &f : unsaved) {
		if (target.editorShowsCode && BasicProject::samePath(f, target.sourceFile)) continue;
		stale << project->relative(f);
	}
	if (stale.isEmpty()) return;
	outputReady(tr("Note: unsaved changes in %1 are not used by this run.").arg(stale.join(QStringLiteral(", "))) + QStringLiteral("\n"));
#else
	(void)target;
#endif
}

void
RunController::startDebug() {
	if (i->isStopped()) {
#ifndef Q_OS_WASM
		if (projectMainMissing(false)) {
			mainwin->askForNewProjectMain([this](bool chosen) { if (chosen) startDebug(); });
			return;
		}
		if (!saveProjectBeforeRun()) return;
#endif
		// The debugger steps through the program that runs, which in a project
		// is main: give it a tab first if it has none, so breakpoints and the
		// stepping highlight are in the right file. Done before the run state
		// changes, so the new tab is made read-only along with the others.
		if (editwin) {
			const RunTarget probe = resolveRunTarget(editwin);
			if (probe.projectMode && !probe.editorShowsCode && probe.error.isEmpty() && BasicProject::active())
				mainwin->loadFile(BasicProject::active()->mainFile());
		}
		mainwin->setRunState(RUNSTATEDEBUG);
		mainwin->setDebugInCall(false);
		// ensure that there is a valid editor selected
		// and use currentEditor to avoid accidental change of current editor by a lazy signal/slot mechanism
		if(!editwin){
			stopRunFinalized(false);
			return;
		}
		const RunTarget target = resolveRunTarget(editwin);
		connectRunEditor(target);

		i->debugMode = 1;
		i->debugShowAllVariables = false;
		outwin->resetOutputFormat();
		outputClear();
		noteUnsavedProjectFiles(target);
		if (!compileTarget(target)) {
			i->debugMode = 0;
			stopRunFinalized(false);
			return;
		}
		sound = new SoundSystem();
#ifdef BASIC256_ENABLE_TTS
		speech = new QTextToSpeech();
		QObject::connect(speech, &QTextToSpeech::errorOccurred, [](QTextToSpeech::ErrorReason reason, const QString &errorString) {
			qCritical() << "TTS error (reason" << int(reason) << "):" << errorString;
		});
#endif
		i->initialize();
		currentEditor->updateBreakPointsList();
		i->debugBreakPoints = currentEditorShowsCode ? currentEditor->breakPoints : nullptr;
		//set focus to graphiscs window
		graphwin->setFocus();
		//if graphiscs window is floating
		graphwin->parentWidget()->parentWidget()->parentWidget()->parentWidget()->activateWindow();
		//if graphiscs window is hidden, then the main window will have the focus, which is ok
		varwin->clear();
		if (replacewin) replacewin->close();
		startGuiHeartbeat();
		i->start();
	}
}

void
RunController::debugNextStep() {
	// show step buttons for next debug step; Step Out only means something
	// inside a GOSUB, subroutine or function. The interpreter is parked, so
	// the depth it recorded is safe to read.
	mainwin->setRunState(RUNSTATEDEBUG);
	mainwin->setDebugInCall(i->debugCallDepth() > 0);
	showEditorForDebug();
}

void
RunController::debugStoppedOnError() {
	// a Debug run hit a fatal error: the interpreter waits on the error line
	// with its variables intact until the user presses Stop
	mainwin->setRunState(RUNSTATEDEBUGERROR);
	showEditorForDebug();
}

void
RunController::showEditorForDebug() {
	// A program that hides the Edit window (EDITVISIBLE 0, common in games and
	// GUI programs) left the user at a breakpoint with no way to see which
	// line it stopped on. Whenever the debugger stops, bring the editor back
	// and scroll the stopped line into view; the program can hide it again.
	if (guiState != GUISTATENORMAL || !currentEditor) return;
	const bool wasHidden = !mainwin->editwin_visible_act->isChecked();
	if (wasHidden) mainWindowsVisible(0, true);
	// the editor may have just been shown: size and scroll once its layout is done
	QPointer<BasicEdit> e = currentEditor;
	QTimer::singleShot(0, this, [this, e, wasHidden]() {
		if (wasHidden) mainwin->makeRoomForEditor();
		if (e) e->ensureCursorVisible();
	});
}

void
RunController::pauseRun() {
	// Pause a Run, or a Debug run going to a breakpoint, at the next line of
	// the main program. Pausing a normal Run turns it into a Debug run from
	// there on: the variable window is filled in at the stop and kept up to
	// date afterwards, and breakpoints work.
	if (i->isStopping() || i->debugMode == 1) return;
	mydebugmutex->lock();
	if (i->debugMode == 0) {
		if (currentEditor && currentEditorShowsCode) {
			currentEditor->updateBreakPointsList();
			i->debugBreakPoints = currentEditor->breakPoints;
		}
		i->debugShowAllVariables = true;
	}
	i->debugMode = 1;
	mydebugmutex->unlock();
	mainwin->statusBar()->showMessage(tr("Pausing..."));
}


void
RunController::startRun() {
	runProgram(false);
}

void
RunController::startRunCurrentFile() {
	runProgram(true);
}

void
RunController::runProgram(bool forceCurrentFile) {
	if (i->isStopped()) {
#ifndef Q_OS_WASM
		if (projectMainMissing(forceCurrentFile)) {
			mainwin->askForNewProjectMain([this, forceCurrentFile](bool chosen) { if (chosen) runProgram(forceCurrentFile); });
			return;
		}
		if (!saveProjectBeforeRun()) return;
#endif
		mainwin->setRunState(RUNSTATERUN);
		// ensure that there is a valid editor selected
		// and use currentEditor to avoid accidental change of current editor by a lazy signal/slot mechanism
		if(!editwin){
			stopRunFinalized(false);
			return;
		}
		const RunTarget target = resolveRunTarget(editwin, forceCurrentFile);
		connectRunEditor(target);

		i->debugMode = 0;
		i->debugShowAllVariables = false;
		outwin->resetOutputFormat();
		outputClear();
		noteUnsavedProjectFiles(target);
		// Start Compile
		if (!compileTarget(target)) {
			stopRunFinalized(false);
			return;
		}
		// now setup and start the run
		sound = new SoundSystem();
#ifdef BASIC256_ENABLE_TTS
		speech = new QTextToSpeech();
		QObject::connect(speech, &QTextToSpeech::errorOccurred, [](QTextToSpeech::ErrorReason reason, const QString &errorString) {
			qCritical() << "TTS error (reason" << int(reason) << "):" << errorString;
		});
#endif
		i->initialize();
		//set focus to graphiscs window
		graphwin->setFocus();
		//if graphiscs window is floating
		graphwin->parentWidget()->parentWidget()->parentWidget()->parentWidget()->activateWindow();
		//if graphiscs window is hidden, then the main window will have the focus, which is ok
		varwin->clear();
		if (replacewin) replacewin->close();
		startGuiHeartbeat();
		i->start();
#ifdef Q_OS_WASM
		WasmLaunch::consoleLog(WasmLaunch::ConsoleLevel::Log, "run started: " + currentEditor->title);
#endif
	 }
}


void
RunController::inputEntered(QString text) {
	i->setInputString(text); //set the input from user
	graphwin->setFocus();
	mymutex->lock();
	waitCond->wakeAll(); // continue OP_INPUT from interpreter
	mymutex->unlock();
}

void
RunController::outputClear() {
	mymutex->lock();
	outwin->clearOutput();
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::outputReady(QString text) {
	mymutex->lock();
	if (guiState == GUISTATESILENT) {
		std::cout << text.toStdString();
		std::cout.flush();
	} else {
		mainWindowsVisible(2,true);
		outwin->outputText(text);
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::outputError(QString text) {
	mymutex->lock();
	if (guiState == GUISTATESILENT) {
		std::cerr << text.toStdString();
		std::cerr.flush();
	} else {
		mainWindowsVisible(2,true);
		outwin->outputText(text, EditorTheme::current().outputError);
	}
#ifdef Q_OS_WASM
	// The Text Output window is drawn on a canvas; the console is where a
	// test or the developer tools can see the message. The WASM build is
	// English only, so the untranslated prefixes tell warnings from errors.
	WasmLaunch::consoleLog(text.startsWith(QStringLiteral("WARNING")) || text.startsWith(QStringLiteral("COMPILE WARNING"))
		? WasmLaunch::ConsoleLevel::Warn : WasmLaunch::ConsoleLevel::Error, text);
#endif
	waitCond->wakeAll();
	mymutex->unlock();
}

// REFRESH (and every drawing statement outside FASTGRAPHICS) parks the
// interpreter thread in waitForGraphics() on waitCond, and only goutputReady()
// below can release it. Delivering that queued signal relies on the GUI thread
// waking for a posted event, which on Windows QEventDispatcherWin32 gates
// behind a compare-and-swap: if its wake-up message is ever consumed without
// the flag being cleared, posted events stop waking the loop entirely and the
// interpreter hangs until some real input message arrives -- the "animation
// freezes until you move the mouse" bug. The browser build never sees this; it
// runs the identical handshake on a different dispatcher.
//
// A bare timer with no connected slot is enough: the timer message itself
// wakes the dispatcher, which then drains the posted-event queue. Worst-case
// stall drops from indefinite to one tick.
void
RunController::startGuiHeartbeat() {
	if (!guiHeartbeat) {
		guiHeartbeat = new QTimer(this);
		guiHeartbeat->setTimerType(Qt::PreciseTimer);
	}
	guiHeartbeat->start(16);
}

void
RunController::stopGuiHeartbeat() {
	if (guiHeartbeat) guiHeartbeat->stop();
}

void
RunController::goutputReady() {
	mymutex->lock();
	graphwin->updateScreenImage();
	waitCond->wakeAll();
	mymutex->unlock();
	graphwin->update(); // faster than repaint()
}

void
RunController::stepThrough() {
	i->debugMode = 1; // step through debugging
	mainwin->setRunState(RUNSTATEDEBUG);
	mydebugmutex->lock();
	waitDebugCond->wakeAll();
	mydebugmutex->unlock();
}
void

RunController::stepBreakPoint() {
	i->debugMode = 2; // run to break point debugging
	mainwin->setRunState(RUNSTATERUNDEBUG);
	mydebugmutex->lock();
	waitDebugCond->wakeAll();
	mydebugmutex->unlock();
}

void
RunController::stepOver() {
	// run the current line, including any GOSUB, subroutine or function it
	// calls, and stop at the next line at this call depth or shallower (or
	// at a breakpoint on the way)
	i->debugMode = 3;
	mainwin->setRunState(RUNSTATERUNDEBUG);
	mydebugmutex->lock();
	waitDebugCond->wakeAll();
	mydebugmutex->unlock();
}

void
RunController::stepOut() {
	// run until the current GOSUB, subroutine or function has returned and
	// stop at the next line of its caller (or at a breakpoint on the way)
	i->debugMode = 4;
	mainwin->setRunState(RUNSTATERUNDEBUG);
	mydebugmutex->lock();
	waitDebugCond->wakeAll();
	mydebugmutex->unlock();
}

void RunController::stopRun() {
	//qDebug() << "in RunController::stopRun()";
	if(!i->isStopping()){
		// event when the user clicks on the stop button
		//mainwin->setRunState(RUNSTATESTOPPING);

		i->setStatus(R_STOPPING);//no more ops

		// Cut short a PAUSE or a FRAMERATE wait. The status flag above is only
		// read between opcodes, so a program parked inside a long PAUSE would
		// otherwise ignore Stop until the sleep ran out on its own.
		i->wakeSleeper();
		
		// wait for speech to stop
#ifdef Q_OS_WASM
		wasmSayCancel();
#elif defined(BASIC256_ENABLE_TTS)
		if(speech && speech->state()==QTextToSpeech::Speaking) {
			speech->stop();
		}
#endif

		// Stop being in input
		outwin->stopInput(); //make output window readonly
			
		// wake up interpreter that may be in a wait
		mymutex->lock();
		waitCond->wakeAll();
		mymutex->unlock();

		mydebugmutex->lock();
		i->debugMode = 0;
		waitDebugCond->wakeAll();
		mydebugmutex->unlock();

		// Stop any sound the interpreter is currently blocked on. A plain
		// SOUND statement blocks the interpreter thread inside
		// Sound::wait()'s own QEventLoop (waiting for that specific sound's
		// exitWaitingLoop() signal), which mymutex/waitCond above does not
		// reach at all -- previously the only thing that could stop it was
		// Interpreter::cleanup()'s sound->exit() call, which can't run until
		// Sound::wait() already returns, so Stop had no effect until that
		// wait's own 60-second safety timer expired. Calling exit() here
		// (safe: SoundSystem lives on this same thread) sets isStopping on
		// every active Sound and emits exitWaitingLoop() immediately,
		// breaking that wait right away instead of on a delay.
		if(sound) sound->exit();

		//emit(runHalted());
	}
}

void RunController::stopRunFinalized(bool ok) {
	// event when the interperter actually finishes the run
	stopGuiHeartbeat();
	//qDebug() << "in RunController::stopRunFinalized(" << ok << ")";
	if(sound){
		delete sound;
		sound = NULL;
	}
	QObject::disconnect(i, SIGNAL(goToLine(int)), 0, 0);
	QObject::disconnect(i, SIGNAL(seekLine(int)), 0, 0);

	mainwin->setRunState(RUNSTATESTOP);
	mainwin->ifGuiStateClose(ok);
	i->setStatus(R_STOPPED);
#ifdef Q_OS_WASM
	WasmLaunch::consoleLog(WasmLaunch::ConsoleLevel::Log, ok ? QStringLiteral("run ended") : QStringLiteral("run ended with an error"));
#endif
}

void RunController::showOnlineDocumentation() {
	QDesktopServices::openUrl(QUrl("https://doc.basic256.org"));
}

// The documentation language that matches the IDE's interface language.
// localecode is what the translator was loaded with (-l, or the system
// locale); like QTranslator, a code with a region ("nl_BE") falls back to
// its language part. Only languages that have a documentation section with
// a page for every keyword are used; any other language gets English.
QString RunController::documentationLanguage() {
	static const QStringList documented = {"de", "es", "fr", "hi", "it", "nl", "pt", "ru"};
	QString lang = mainwin->localecode.section('_', 0, 0).section('-', 0, 0).toLower();
	return documented.contains(lang) ? lang : QString("en");
}

void RunController::showOnlineContextDocumentation() {
	if(editwin){
		// doc.basic256.org fronts the Basic256-Docs Docusaurus site, serving the
		// same pages at the root (no /Basic256-Docs/ base path). Pages live at
		// /docs/<language>/<page>; which page belongs to the word under the
		// cursor comes from the language metadata (so "colour" opens color,
		// "end case" opens case and "red" the colour constants). A variable,
		// a label or a blank opens the home page rather than a missing one.
		QString page = editwin->getCurrentDocPage();
		if(page.isEmpty()){
			QDesktopServices::openUrl(QUrl("https://doc.basic256.org"));
		}else{
			QDesktopServices::openUrl(QUrl("https://doc.basic256.org/docs/" + documentationLanguage() + "/" + page));
		}
	}
}

void
RunController::showPreferences() {
	SETTINGS;
	QString prefpass = settings.value(SETTINGSPREFPASSWORD,"").toString();
	if (prefpass.length()!=0) {
		// Async (RULE 2): QInputDialog::getText()'s exec() never returns on
		// the WASM main thread without Asyncify -- prompt non-modally and
		// continue in the completion slot(s) instead of blocking here.
		QInputDialog *dialog = new QInputDialog(mainwin);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(tr("BASIC-256 Advanced Preferences and Settings"));
		dialog->setLabelText(tr("Password:"));
		dialog->setTextEchoMode(QLineEdit::Password);
		QObject::connect(dialog, &QInputDialog::textValueSelected, this, [this, prefpass](const QString &text){
			char *digest = MD5(text.toUtf8().data()).hexdigest();
			bool advanced = (QString::compare(digest, prefpass)==0);
			free(digest);
			showPreferencesWindow(advanced);
		});
		// Cancelling getText() used to still open Preferences non-advanced
		// (an empty string almost never matches the password digest) --
		// match that on the reject path too, rather than opening nothing.
		QObject::connect(dialog, &QDialog::rejected, this, [this](){
			showPreferencesWindow(false);
		});
		// open() forces window-modal instead of exec()'s old application-modal
		// default, which on Windows leaves the main window's title bar close
		// button live -- force it back to application-modal.
		dialog->setWindowModality(Qt::ApplicationModal);
		dialog->show();
	} else {
		showPreferencesWindow(true);
	}
}

void RunController::showPreferencesWindow(bool advanced) {
	// Async (RULE 2): QDialog::exec() never returns on the WASM main
	// thread without Asyncify -- PreferencesWin already manages its own
	// close via clickSaveButton()/clickCancelButton() calling close(), so
	// open() + WA_DeleteOnClose is a drop-in replacement, no completion
	// callback needed.
	PreferencesWin *w = new PreferencesWin(mainwin, advanced);
	w->setAttribute(Qt::WA_DeleteOnClose);
	// See the password dialog above: force application-modal, matching
	// exec()'s old default, instead of open()'s window-modal.
	w->setWindowModality(Qt::ApplicationModal);
	w->show();
}


void RunController::showReplace() {
	if (!replacewin) replacewin = new ReplaceWin();
	replacewin->setReplaceMode(true);
	if(editwin){
		QTextCursor cursor = editwin->textCursor();
		if(cursor.hasSelection()){
			replacewin->findText->setText(cursor.selectedText());
		}
		replacewin->findText->selectAll();
		replacewin->show();
		replacewin->raise();
		replacewin->activateWindow();
	}else{
		replacewin->close();
	}
}

void RunController::showFind() {
	if (!replacewin) replacewin = new ReplaceWin();
	replacewin->setReplaceMode(false);
	if(editwin){
		QTextCursor cursor = editwin->textCursor();
		if(cursor.hasSelection()){
			replacewin->findText->setText(cursor.selectedText());
		}
		replacewin->findText->selectAll();
		replacewin->show();
		replacewin->raise();
		replacewin->activateWindow();
	}else{
		replacewin->close();
	}
}

void RunController::findAgain() {
	if (!replacewin) replacewin = new ReplaceWin();
	replacewin->setReplaceMode(false);
	replacewin->show();
	replacewin->raise();
	replacewin->activateWindow();
	replacewin->findAgain();
}

void
RunController::mainWindowsVisible(int w, bool v) {
	if (w==0) {
		mainwin->editwin_visible_act->setChecked(v);
		mainwin->editwin_visible_act->triggered(v);
	}
	if (w==1) {
		mainwin->graphwin_visible_act->setChecked(v);
		mainwin->graphwin_visible_act->triggered(v);
	}
	if (w==2) {
		mainwin->outwin_visible_act->setChecked(v);
		mainwin->outwin_visible_act->triggered(v);
	}
	if (w==3) {
		mainwin->main_toolbar_visible_act->setChecked(v);
		mainwin->main_toolbar_visible_act->triggered(v);
	}
	if (w==4) {
		mainwin->graphwin_toolbar_visible_act->setChecked(v);
		mainwin->graphwin_toolbar_visible_act->triggered(v);
	}
	if (w==5) {
		mainwin->outwin_toolbar_visible_act->setChecked(v);
		mainwin->outwin_toolbar_visible_act->triggered(v);
	}
	if (w==6) {
		// MAXIMIZE: exactly what the window's own maximize and restore buttons
		// do, so the state is saved with the geometry like any other. -f fills
		// the work area with setGeometry() and leaves the window in the normal
		// state, so MAXIMIZE 0 there finds nothing to restore and does nothing.
		// Both calls would also show a window that is hidden, so --silent --
		// where the window is built but deliberately never shown -- is skipped.
		if (mainwin->isVisible()) {
			if (v) {
				mainwin->showMaximized();
			} else {
				mainwin->showNormal();
			}
		}
	}

}

/*
void RunController::mainWindowsResize(int w, int width, int height) {
	// only resize graphics window now - may add other windows later
	mymutex->lock();
	if (w==1) graphwin->resize(width, height);
	if (w==2) outwin->resize(width, height);
	waitCond->wakeAll();
	mymutex->unlock();
}
*/

void RunController::resizeGraphWindow(int width, int height, qreal scale) {
	mymutex->lock();
	graphwin->resize(width, height, scale);
	if (guiState == GUISTATEGRAPH) {
		int canvasW = (int)(qAbs((qreal)width  * scale * graphwin->getZoom()));
		int canvasH = (int)(qAbs((qreal)height * scale * graphwin->getZoom()));
		mainwin->resizeToFitGraph(canvasW, canvasH);
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void
RunController::dialogAlert(QString prompt) {
	// Async (RULE 2): QDialog::exec() never returns on the WASM main
	// thread without Asyncify. The interpreter thread is blocked in
	// waitCond->wait(mymutex) (see the emit() call site in Interpreter.cpp)
	// until wakeAll()/unlock() run -- deferred into the dialog's finished
	// completion slot instead of running immediately after exec() returns.
	mymutex->lock();
	QMessageBox *msgBox = new QMessageBox(mainwin);
	msgBox->setAttribute(Qt::WA_DeleteOnClose);
	msgBox->setText(prompt);
	msgBox->setStandardButtons(QMessageBox::Ok);
	msgBox->setDefaultButton(QMessageBox::Ok);
	QObject::connect(msgBox, &QMessageBox::finished, this, [this](int){
		waitCond->wakeAll();
		mymutex->unlock();
	});
	// QDialog::open() forces window-modal, which on Windows does not
	// disable the main window's native title bar -- closing the main
	// window while this dialog is up would re-enter closeEvent()->
	// stopRun()->mymutex->lock() on this same thread while mymutex is
	// still held here, deadlocking the whole app. exec() used to avoid
	// this by defaulting to application-modal; set it explicitly and
	// show() instead of open() to get the same blocking without exec().
	msgBox->setWindowModality(Qt::ApplicationModal);
	msgBox->show();
}

void
RunController::dialogConfirm(QString prompt, int dflt) {
	mymutex->lock();
	QMessageBox *msgBox = new QMessageBox(mainwin);
	msgBox->setAttribute(Qt::WA_DeleteOnClose);
	msgBox->setText(prompt);
	msgBox->setStandardButtons(QMessageBox::Yes|QMessageBox::No);
	if (dflt!=-1) {
		if (dflt!=0) {
			msgBox->setDefaultButton(QMessageBox::Yes);
		} else {
			msgBox->setDefaultButton(QMessageBox::No);
		}
	}
	QObject::connect(msgBox, &QMessageBox::finished, this, [this](int result){
		i->returnInt = (result==QMessageBox::Yes) ? 1 : 0;
		waitCond->wakeAll();
		mymutex->unlock();
	});
	// See dialogAlert() above: force application-modal (exec()'s old
	// default) instead of open()'s window-modal, or the main window's
	// close button stays live and deadlocks the app on mymutex.
	msgBox->setWindowModality(Qt::ApplicationModal);
	msgBox->show();
}

void
RunController::dialogOpenFileDialog(QString prompt, QString path, QString filter) {
	mymutex->lock();
#ifdef Q_OS_WASM
	// No real filesystem path to return on WASM (see MainWindow/BasicEdit's
	// getOpenFileContent()-based file open/save) -- getOpenFileName() would
	// also hit the same exec()-not-supported abort, and its content-based
	// WASM replacement doesn't fit this opcode's "return a path string"
	// contract at all (BASIC's OPEN/READ/WRITE need a real path
	// afterwards). Report "cancelled" (empty string) rather than crash;
	// this BASIC-language file-picker opcode remains unavailable on WASM.
	(void)prompt; (void)path; (void)filter;
	i->setInputString("");
#else
	QString filename = QFileDialog::getOpenFileName(mainwin, prompt, path, filter);
	i->setInputString(filename);
#endif
	waitCond->wakeAll();
	mymutex->unlock();
}

void
RunController::dialogSaveFileDialog(QString prompt, QString path, QString filter) {
	mymutex->lock();
#ifdef Q_OS_WASM
	// Same reasoning as dialogOpenFileDialog() above.
	(void)prompt; (void)path; (void)filter;
	i->setInputString("");
#else
	QString filename = QFileDialog::getSaveFileName(mainwin, prompt, path, filter);
	i->setInputString(filename);
#endif
	waitCond->wakeAll();
	mymutex->unlock();
}

// A finished GIF recording in the browser: the file was written to the
// page's own file system, which the user cannot open, so it is also offered
// as a download - the browser's save, like the editor's Save.  Queued and
// not waited for, so it is safe at the end of a run that was stopped.  The
// desktop never emits it.
void
RunController::offerDownload(QString fileName, QByteArray data) {
#ifdef Q_OS_WASM
	QFileDialog::saveFileContent(data, fileName);
#else
	(void)fileName; (void)data;
#endif
}

void
RunController::dialogPrompt(QString prompt, QString dflt) {
	mymutex->lock();
	QInputDialog *in = new QInputDialog(mainwin);
	in->setAttribute(Qt::WA_DeleteOnClose);
	in->setLabelText(prompt);
	in->setTextValue(dflt);
	QObject::connect(in, &QDialog::finished, this, [this, in, dflt](int result){
		if (result==QDialog::Accepted) {
			i->setInputString(in->textValue());
		} else {
			i->setInputString(dflt);
		}
		waitCond->wakeAll();
		mymutex->unlock();
	});
	// See dialogAlert() above: force application-modal (exec()'s old
	// default) instead of open()'s window-modal, or the main window's
	// close button stays live and deadlocks the app on mymutex.
	in->setWindowModality(Qt::ApplicationModal);
	in->show();
}

void RunController::playSound(std::vector<std::vector<double>> sounddata, bool player){
	mymutex->lock();
	sound->playSound(sounddata, player);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::playSound(QString s, bool player){
	mymutex->lock();
	sound->playSound(s, player);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::loadSoundFromArray(QString s, QByteArray* arr){
	mymutex->lock();
	sound->loadSoundFromArray(s, arr);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundStop(int n){
	mymutex->lock();
	sound->stop(n);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundPlayerOff(int n){
	mymutex->lock();
	sound->playerOff(n);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundPlay(int n){
	mymutex->lock();
	sound->play(n);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundPause(int n){
	mymutex->lock();
	sound->pause(n);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundSeek(int n, double pos){
	mymutex->lock();
	sound->seek(n, pos);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundFade(int n, double v, int ms, int delay){
	mymutex->lock();
	sound->fade(n, v, ms, delay);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundVolume(int n, double v){
	mymutex->lock();
	sound->volume(n, v);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::soundSystem(int n){
	mymutex->lock();
	sound->system(n);
	waitCond->wakeAll();
	mymutex->unlock();
}


//void RunController::soundExit(){
//    mymutex->lock();
//    qDebug() << "soundExit ";
//    sound->exit();
//    waitCond->wakeAll();
//    mymutex->unlock();
//}

void RunController::dialogAllowPortInOut(QString msg) {
	mymutex->lock();
	QMessageBox message(mainwin);
	message.setWindowTitle(tr("Confirmation"));
	message.setText(tr("Do you want to allow a PORTIN/PORTOUT command?"));
	message.setInformativeText(msg);
	message.setIcon(QMessageBox::Warning);
//  message.setStandardButtons(QMessageBox::Yes | QMessageBox::No | QMessageBox::Ignore);
	message.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
	message.setDefaultButton(QMessageBox::No);
	QCheckBox *check=new QCheckBox (tr("Do not ask me again"));
	message.setCheckBox(check);
	int ret = message.exec();
	if (ret==QMessageBox::Yes) {
		i->returnInt = SETTINGSALLOWYES;
		if(message.checkBox()->isChecked()) i->settingsAllowPort = SETTINGSALLOWYES; // no further conf needed
	} else if (ret==QMessageBox::No){
		i->returnInt = SETTINGSALLOWNO;
		if(message.checkBox()->isChecked()) i->settingsAllowPort = SETTINGSALLOWNO;
//  } else if (ret==QMessageBox::Ignore){
//      i->returnInt = -1;
//      if(message.checkBox()->isChecked()) i->settingsAllowPort = -1;
	} else {
		i->returnInt = SETTINGSALLOWNO;
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::dialogAllowFile(QString what, QString path) {
	mymutex->lock();
	QMessageBox message(mainwin);
	message.setWindowTitle(tr("Confirmation"));
	message.setText(tr("This program wants to %1 a location outside its own folder.").arg(what));
	message.setInformativeText(path);
	message.setIcon(QMessageBox::Warning);
	// Deliberately no "do not ask me again": that writes a permanent global
	// yes, and one careless click would open every future program's access to
	// the whole disk.  A lasting answer belongs in Preferences, which can be
	// password protected.  The widest answer offered here ends with the run.
	QPushButton *no = message.addButton(tr("Don't allow"), QMessageBox::RejectRole);
	QPushButton *once = message.addButton(tr("Allow once"), QMessageBox::AcceptRole);
	QPushButton *run = message.addButton(tr("Allow for this run"), QMessageBox::AcceptRole);
	message.setDefaultButton(no);
	message.setEscapeButton(no);
	message.exec();
	if (message.clickedButton() == once) {
		i->returnInt = SETTINGSALLOWYES;
	} else if (message.clickedButton() == run) {
		i->returnInt = SETTINGSALLOWRUN;
	} else {
		i->returnInt = SETTINGSALLOWNO;
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::dialogAllowSystem(QString msg) {
	mymutex->lock();
	QMessageBox message(mainwin);
	message.setWindowTitle(tr("Confirmation"));
	message.setText(tr("Do you want to allow a SYSTEM command?"));
	if(msg.length()>50){
		message.setDetailedText(msg);
		msg.truncate(45);
		msg.append("...");
		message.setInformativeText(msg);
	}else{
		message.setInformativeText(msg);
	}
	message.setIcon(QMessageBox::Warning);
//  message.setStandardButtons(QMessageBox::Yes | QMessageBox::No | QMessageBox::Ignore);
	message.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
	message.setDefaultButton(QMessageBox::No);
	QCheckBox *check=new QCheckBox (tr("Do not ask me again"));
	message.setCheckBox(check);
	int ret = message.exec();
	if (ret==QMessageBox::Yes) {
		i->returnInt = SETTINGSALLOWYES;
		if(message.checkBox()->isChecked()) i->settingsAllowSystem = SETTINGSALLOWYES; // no further conf needed
	} else if (ret==QMessageBox::No){
		i->returnInt = SETTINGSALLOWNO;
		if(message.checkBox()->isChecked()) i->settingsAllowSystem = SETTINGSALLOWNO;
//  } else if (ret==QMessageBox::Ignore){
//      i->returnInt = -1;
//      if(message.checkBox()->isChecked()) i->settingsAllowSystem = -1;
	} else {
		i->returnInt = SETTINGSALLOWNO;
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::getClipboardImage(){
	mymutex->lock();
	QClipboard *clipboard = QGuiApplication::clipboard();
	i->returnImage = clipboard->image();
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::getClipboardString(){
	mymutex->lock();
	QClipboard *clipboard = QGuiApplication::clipboard();
	i->setInputString(clipboard->text());
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::setClipboardImage(QImage img){
	mymutex->lock();
	QClipboard *clipboard = QGuiApplication::clipboard();
	clipboard->setImage(img);
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::setClipboardString(QString s){
	mymutex->lock();
	QClipboard *clipboard = QGuiApplication::clipboard();
	clipboard->setText(s);
	waitCond->wakeAll();
	mymutex->unlock();
}

// LOCATE, TEXTCOLOR and TEXTFONT only make sense when there is a pane to draw
// on. Under --silent the output is a plain stdout stream, so they are accepted
// and ignored rather than made an error.
void RunController::outputLocate(int c, int r){
	mymutex->lock();
	if (guiState != GUISTATESILENT) {
		outwin->locateCursor(c, r);
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::outputColor(int fg, int bg){
	mymutex->lock();
	if (guiState != GUISTATESILENT) {
		outwin->setOutputColor(QColor::fromRgba((QRgb) fg), QColor::fromRgba((QRgb) bg));
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::outputFont(QString family, int size, int weight, bool italic){
	mymutex->lock();
	if (guiState != GUISTATESILENT) {
		outwin->setOutputFont(family, size, weight, italic);
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

// With no pane - under --silent - the cursor is always at the origin.
void RunController::getTextCol(){
	mymutex->lock();
	int col = 0, row = 0;
	if (guiState != GUISTATESILENT) {
		outwin->cursorColRow(&col, &row);
	}
	i->returnInt = col;
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::getTextRow(){
	mymutex->lock();
	int col = 0, row = 0;
	if (guiState != GUISTATESILENT) {
		outwin->cursorColRow(&col, &row);
	}
	i->returnInt = row;
	waitCond->wakeAll();
	mymutex->unlock();
}

void RunController::outputBackground(int bg){
	mymutex->lock();
	if (guiState != GUISTATESILENT) {
		outwin->setOutputBackground(QColor::fromRgba((QRgb) bg));
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

// TEXTSCREEN. Under --silent there is no pane to turn into a screen, so it is
// accepted and ignored like the rest of the text output statements.
void RunController::outputScreen(int cols, int rows, bool square){
	mymutex->lock();
	if (guiState != GUISTATESILENT) {
		outwin->setScreenSize(cols, rows, square);
	}
	waitCond->wakeAll();
	mymutex->unlock();
}

// TEXTCHAR. Empty off the screen, and empty whenever there is no screen to
// read - under --silent, or in the flowing pane, which has no cells.
void RunController::getTextChar(int col, int row){
	mymutex->lock();
	QString ch;
	if (guiState != GUISTATESILENT) {
		ch = outwin->charAt(col, row);
	}
	i->returnString = ch;
	waitCond->wakeAll();
	mymutex->unlock();
}

