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

#ifndef __INTERPRETER_H
#define __INTERPRETER_H

#include <QPixmap>
#include <QImage>
#include <QPen>
#include <QBrush>
#include <QFont>
#include <QThread>
#include <QFile>
#include <QDir>
#include <QSet>
#include <QTime>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QTransform>
#include <cmath>
#include "GraphicsBuffer.h"
#include "BasicKeyboard.h"
#include "Constants.h"
#include "DataElement.h"
#include "Error.h"
#include "Convert.h"
#include "Stack.h"
#include "Variables.h"
#include "Sound.h"
#include "Sleeper.h"
#include "BasicDownloader.h"
#include "FileSecurity.h"
#include "MediaLoader.h"
#include "SpriteLayer.h"
#include "GifRecorder.h"


#include <QElapsedTimer>
#include <QDebug>
#include <QProcess>


// Phase 3 feature flags: each browser-unavailable subsystem's
// real Qt headers are only included when its BASIC256_ENABLE_* flag is on;
// otherwise a forward declaration keeps the (pointer-only) member
// declarations below compiling, and the opcode bodies in Interpreter.cpp
// raise ERROR_NOTAVAILABLE instead of touching the real type.
#ifdef BASIC256_ENABLE_PRINTER
#include <QtPrintSupport/QPrinter>
#include <QtPrintSupport/QPrinterInfo>
#else
class QPrinter;
#endif

#ifdef BASIC256_ENABLE_SQL
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtSql/QSqlRecord>
#include <QtSql/QSqlError>
#else
class QSqlQuery;
#endif

#ifdef BASIC256_ENABLE_TCP
#include <QTcpSocket>
#include <QTcpServer>
#else
class QTcpSocket;
class QTcpServer;
#endif

#if defined(BASIC256_ENABLE_SERIAL)
    #include <QSerialPort>
#endif

enum run_status {R_STOPPED, R_RUNNING, R_STOPPING, R_PRESTOPPING};

#define NUMFILES 8
#define NUMSOCKETS 8
#define NUMDBCONN 8
#define NUMDBSET 8

#define STRINGMAXLEN 16777216

#define FILEWRITETIMEOUT		1			// on a file/serial write wait up to MS for the write to complete
#define FILEREADTIMEOUT			1			// on a file/serial read wait up to MS for data to be there
#define SERIALREADBUFFERSIZE	1024		// size of openserial read buffer

#define FORFRAMETYPE_INT 0
#define FORFRAMETYPE_FLOAT 1
#define FORFRAMETYPE_FOREACH_ARRAY 2
#define FORFRAMETYPE_FOREACH_MAP 3


struct byteCodeData
{
    unsigned int size;
    void *data;
};

// used by function calls, subroutine calls, and gosubs for return location
// used also by onerror
// used to track nested on-error and try/catch definitions
class addrStack {
public:
    addrStack(){
        size=0;
        pointer=0;
        stack.reserve(16);
    };
    ~addrStack(){};
    void push(int* address){
        if(pointer>=size) grow();
        stack[pointer]=address;
        pointer++;
    };
    int* pop(){
        if(pointer==0) return NULL;
        pointer--;
        return stack[pointer];
    };
    int* peek(){
        if(pointer==0) return NULL;
        return stack[pointer-1];
    };
    void drop(){
        if(pointer>0) pointer--;
    };
    int count(){
        return pointer;
    };
private:
    int size;
    int pointer;
    std::vector<int*> stack;
    void grow(){
        size=size+8;
        stack.resize(size);
    };
};

struct trycatchframe {
    trycatchframe *next;
    int *catchAddr;
    int recurseLevel;
    int stackSize;
    int callstackSize;	// return addresses to drop when the trap is sprung
};

// structure for the nested for statements
// if useInt then make loop integer safe
struct forframe {
    forframe *next;
    int *forAddr;   //FOR address
    int *nextAddr;  //NEXT address
    int forFrameType;		//0=integer, 1=float, 2=foreache if -
    int forVarnum;
    int forVarnumValue;		// -1 if not used (used to get map value in for each)
    double floatStart;
    double floatEnd;
    double floatStep;
    qint64 intStart;
    qint64 intEnd;
    qint64 intStep;
    DataElement* foreach_de;		// copy of data used for the foreach
    std::vector<DataElement>::iterator arrayIter;
    std::vector<DataElement>::iterator arrayIterEnd;
    std::map<std::string, DataElement*>::iterator mapIter;
    std::map<std::string, DataElement*>::iterator mapIterEnd;
};

class Interpreter : public QThread
{
	Q_OBJECT
	public:
		Interpreter(QLocale*, GraphicsBuffer*, BasicKeyboard*);
		~Interpreter();
		// sourceFile: the absolute path of the program being compiled ("" for an
		// unsaved one), which decides how its INCLUDEs are looked for
		int compileProgram(char *, const QString &sourceFile = QString());
		// the message for a COMPWARNING_* / COMPERR_* code (errorColumn: for syntax errors)
		static QString compileWarningText(int warning);
		static QString compileErrorText(int result, int errorColumn);
		static QString errorSymbolName();
		void initialize();
		bool isRunning();
		bool isStopped();
		bool isStopping();
		void setStatus(run_status);
		void wakeSleeper();				// cut a PAUSE/FRAMERATE wait short (called from the GUI thread on Stop)
		void setInputString(QString);	// used to return string vlues from runcontroller (into inputString)
		void cleanup();
		void run();
		int debugMode;					// 0=normal run, 1=step execution, 2=run to breakpoint,
										// 3=step over (stop at a line no deeper than the last stop),
										// 4=step out (stop at a line shallower than the last stop)
		int debugCallDepth();			// GOSUB/CALL/function depth at the last debugger stop
		QList<int> *debugBreakPoints;	// map of line numbers where break points ( pointer to breakpoint list in basicedit)
		bool debugShowAllVariables;		// set by Pause during a normal Run: fill the variable window at the next stop
		bool debugVariablesStale;		// assignments went unreported (fast Run to): rebuild the variable window at the next stop
		int returnInt;					// return value from runcontroller emit
		QString returnString;			// string return value, for TEXTCHAR
		QImage returnImage;				// return value from runcontroller emit
		int settingsAllowPort;
		int settingsAllowSystem;
		bool settingsNetListenAny;		// netlisten binds all interfaces, not just loopback
		QString programTitle;			// set by RunController before each run; used for the print doc name

	public slots:
		int execByteCode();
		void runHalted();

	signals:
		void debugNextStep();
		void debugStoppedOnError();
		void fastGraphics();
		//void stopRun();
		void stopRunFinalized(bool);
		void goutputReady();
		void outputReady(QString);
		void outputError(QString);
		void outputLocate(int, int);
		void outputColor(int, int);
		void outputFont(QString, int, int, bool);
		void getTextCol();
		void getTextRow();
		void outputBackground(int);
		void outputScreen(int, int, bool);
		void getTextChar(int, int);
		void getInput();
		void outputClear();
		void getKey();
		void playSounds(int, int*);
		void setVolume(int);
		void speakWords(QString);
		void goToLine(int);
		void seekLine(int);
		void varWinAssign(Variables**, int, int);
		void varWinAssign(Variables**, int, int, int, int);
		void varWinAssign(Variables**, int, int, QString);
		void varWinDropLevel(int);
		void varWinRebuildBegin();
		void varWinRebuildEnd();
		void varWinDimArray(Variables**, int, int, int);
		void resizeGraphWindow(int, int, qreal);
		void mainWindowsVisible(int, bool);
		void dialogAlert(QString);
		void dialogConfirm(QString, int);
		void dialogPrompt(QString, QString);
		void dialogOpenFileDialog(QString, QString, QString);
		void dialogSaveFileDialog(QString, QString, QString);
		void dialogAllowPortInOut(QString);
		void dialogAllowSystem(QString);
		void dialogAllowFile(QString, QString);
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
		void offerDownload(QString, QByteArray);	// WASM: a finished GIF the browser saves
		

	private:
		QLocale *locale;
		GraphicsBuffer *graphics;	// not owned -- passed in at construction
		BasicKeyboard *basicKeyboard;	// not owned -- passed in at construction
		Sleeper *sleeper;
		BasicDownloader *downloader;
		// the bytes of sounds and pictures a program names - see MediaLoader.h
		MediaLoader media;
		// SPRITEDIM's sprites and the layer they are drawn on - see SpriteLayer.h
		SpriteLayer sprites;
		// GIFBEGIN's recording - see GifRecorder.h and Interpreter_gif.cpp
		GifRecorder gif;
		GifRecorder::Result finishGifRecording();	// GIFEND, and the end of a run that left one open
		void registerSoundBytes(const QString &id, QByteArray *bytes);
		//int optype(int op);
		QString opname(int);
		void waitForGraphics();		// push the screen to the GUI now and wait for it (REFRESH)
		void autoRefresh();			// a drawing statement outside FASTGRAPHICS changed the screen
		// PAUSE/FRAMERATE: sleep until finish, showing playing sprites meanwhile
		bool sleepShowingAnimations(std::chrono::steady_clock::time_point finish);
		void flushGraphics();		// push the screen out if a drawing is still waiting to be shown
		void printError();
		void netSockClose(int);
		void netSockCloseAll();
		Variables *variables;
		Stack *stack;
		Stack *savestack;
		bool isError; //flag set if program stops because of an error
		Convert *convert;
		QIODevice **filehandle;
		int *filehandletype;		// 0=QFile (normal), 1=QFile (binary), 2=QSerialPort
		int *op;
		addrStack *callstack;
		addrStack *onerrorstack;
		int* onstopaddr;
		trycatchframe *trycatchstack; // used to track nested try/catch definitions
		void decreaserecurse();
		forframe *forstack;                     // stack FOR/NEXT for current recurse level
		std::vector <forframe*> forstacklevel;  // stack FOR/NEXT for each recurse level
		int forstacklevelsize;                  // size for forstacklevel stack
		// set from the GUI thread (Stop button) and read by the interpreter loop
		// - volatile so that loop re-reads it every opcode rather than caching
		// it in a register, which it is now free to do since the loop no longer
		// returns to runLoop() between opcodes
		volatile run_status status;
		bool fastgraphics;
		// FRAMERATE - the deadline the next FRAMERATE statement waits for, and
		// whether one has been set yet. Cleared at the start of every run and by
		// FRAMERATE 0.
		std::chrono::steady_clock::time_point frameDeadline;
		bool frameRateSet;
		// Screen updates outside FASTGRAPHICS. A drawing statement only sets
		// graphicsPending; the opcode loop pushes the screen out once
		// GRAPHICS_FRAME has passed since lastGraphicsUpdate, and anything that
		// can block (PAUSE, INPUT, END...) calls flushGraphics() first. Each
		// update is a round trip to the GUI thread, so doing one per statement
		// made drawing several times slower than the screen could show it.
		bool graphicsPending;
		std::chrono::steady_clock::time_point lastGraphicsUpdate;
		std::chrono::steady_clock::time_point lastDebugTrace;	// last editor line move while running to a breakpoint at full speed
		QString inputString;       // input string from user
		int inputType;				// data type to convert the input into
		double double_random_max;
		int64_t noiseSeed;			// seeds NOISE, set alongside srand by SEED
		int currentLine;
		void closeDatabase(int);
		int arraybase;			// 0 for 0..n-1, 1 for 1 to n array indexing
		// watch... functions trigger the variablewatch window to display
		void watchvariable(bool, int);
		void watchvariable(bool, int, int, int);
		void watchvariable(bool, int, QString);
		void watchdecurse(bool);
		// the field of a record for the field opcodes, or NULL with the
		// error queued; var, x and y only name the culprit in the message
		DataElement *recordField(DataElement *rec, int field, int var, int x = -1, int y = -1);
		// the element of an array or map the ARR_F opcodes address, or NULL
		// with the error queued; r and c come back for the watch window
		DataElement *recordElement(int var, DataElement *row, DataElement *col, int &r, int &c, QString &key);
		// pop the links of a field path (count on top) for the FP opcodes
		void popFieldPath(QVector<int> &links);
		// rec.field then down the links: the field itself, or NULL with the
		// error queued
		DataElement *recordFieldPath(DataElement *rec, int field, const QVector<int> &links, int var, int x = -1, int y = -1);
		void watchallvariables();
		bool skipWatch();
		void debugWait(bool);
		bool debugStopHere();
		// call depth (callstack->count(): GOSUB, CALL, functions, error
		// handlers) when the debugger last stopped - Step Over and Step Out
		// measure against it
		int debugStopDepth;

		// MAT ADD/SUB/MUL/TRN/INV - matrix arithmetic straight over the array
		// storage.  See the block comment above it in Interpreter.cpp for how
		// an array is read as a matrix and what the element arithmetic does.
		void matStatement(int, int, DataElement *, int, DataElement *, int);
		// Opcodes execByteCode() hands on, one group per Interpreter_<group>.cpp
		void execArrayOp(int opcode, int i);
		void execFileOp(int opcode);
		void execSoundOp(int opcode);
		void execGraphicsOp(int opcode);
		void execSpriteOp(int opcode);
		void execGifOp(int opcode);
		void execTextOutputOp(int opcode);
		void execDatabaseOp(int opcode);
		void execNetworkOp(int opcode);
		void execSystemOp(int opcode);
		
		void runLoop();

		QVector<QTcpSocket*> sockets;
		QTcpServer *listenServer;

		QDir directory;		// used by DIR function
		QStringList directoryEntries;
		int directoryIndex;
		QElapsedTimer runtimer; 				// used by MSEC function
		//SoundSystem *sound;
		int includeFileNumber;
		bool regexMinimal;			// flag to tell QRegularExpression to be greedy (false) or minimal (true)

		bool printing;
		QPrinter *printdocument;

		QPainter *painter;
		bool painter_pen_need_update;
		bool painter_brush_need_update;
		bool painter_last_compositionModeClear;
		QColor painter_brush_color; //last color value for comparison
		QColor painter_pen_color; //last color value for comparison
		void setGraph(QString id);
		QString drawto;
		bool setPainterTo(QPaintDevice *destination);
		QPen drawingpen;
		QBrush drawingbrush;
		bool CompositionModeClear;
		bool PenColorIsClear;
		bool drawingOnScreen;

		// WINDOW: a logical coordinate space mapped onto whatever surface is being
		// drawn to. windowTransform maps window units to that surface's pixels;
		// windowInverse maps back, for PIXEL and the mouse functions. Both stay
		// identity and unused while windowActive is false, so a program that never
		// says WINDOW behaves exactly as it always did.
		bool windowActive;
		double winX1, winY1, winX2, winY2;
		QTransform windowTransform;
		QTransform windowInverse;
		void updateWindowTransform(int w, int h);

		QFont font;
		QString defaultfontfamily;
		int defaultfontpointsize;
		int defaultfontweight;
		bool defaultfontitalic;

		bool painter_font_need_update;
		bool painter_custom_font_flag;

		QSqlQuery *dbSet[NUMDBCONN][NUMDBSET];		// allow NUMDBSET number of sets on a database connection

		int mediaplayer_id_legacy;

		QMap <QString, QImage*> images;
		int lastImageId;
		bool imageSmooth;

		int settingsDebugSpeed;
		bool settingsAllowSetting;
		int settingsSettingsAccess;
		int settingsSettingsMax;
		QString programName;
		int settingsPrinterResolution;
		int settingsPrinterPrinter;
		int settingsPrinterPaper;
		QString settingsPrinterPdfFile;
		int settingsPrinterOrient;
		QMap<QString, QMap<QString, QString>> fakeSettings;
		QProcess *sys;

		QString originalPath;				// used to restore IDE path afrer it may be changed at run time
		// which files a program may touch - see FileSecurity.h
		FileSecurity fileSecurity;
		int askAllowFile(const QString &what, const QString &resolved);
};


#endif
