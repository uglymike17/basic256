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

// Tests for AnimatedImage, the frames and playback clock behind animated
// sprites. Built only with -DBASIC256_BUILD_TESTS=ON; CI runs it on Linux:
//
//   cmake -B build -DBASIC256_BUILD_TESTS=ON && cmake --build build --target AnimatedImageTest
//   QT_QPA_PLATFORM=offscreen build/AnimatedImageTest
//
// The pictures are TestSuite/gif/*.gif, made by make_test_gifs.py there;
// what each one holds is described at the top of that script. Playback runs
// on the test clock, so no test waits and none depends on the machine's speed.

#include <QImageReader>
#include <QtTest>

#include "AnimatedImage.h"

#ifndef TEST_GIF_DIR
#error "TEST_GIF_DIR must be defined by CMakeLists.txt"
#endif

class AnimatedImageTest : public QObject {
	Q_OBJECT

private:
	static QString gif(const char *name) {
		return QStringLiteral(TEST_GIF_DIR "/") + QLatin1String(name);
	}
	static QRgb at(const AnimatedImage &a, int frame, int x, int y) {
		return a.frame(frame).pixel(x, y);
	}
	// the frames a playback shows at 0, step, 2*step, ... ms
	static QList<int> walk(AnimatedImage &a, int steps, double step) {
		QList<int> seen;
		for (int i = 0; i < steps; i++) {
			seen << a.currentFrame();
			a.advanceTestClock(step);
		}
		return seen;
	}

private slots:
	void gifPluginIsThere() {
		QVERIFY2(QImageReader::supportedImageFormats().contains("gif"),
			"Qt's gif image format plugin is not loaded");
	}

	void staticGif() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("static.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 1);
		QCOMPARE(a.frame(0).size(), QSize(32, 32));
		QCOMPARE(a.frame(0).format(), QImage::Format_ARGB32_Premultiplied);
		QCOMPARE(at(a, 0, 4, 4), qRgb(255, 0, 0));
		QCOMPARE(at(a, 0, 28, 4), qRgb(0, 0, 255));
	}

	void simpleGif() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_simple.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 8);
		for (int i = 0; i < 8; i++) {
			QCOMPARE(a.frame(i).size(), QSize(64, 64));
			QCOMPARE(a.delay(i), 100);
		}
		QCOMPARE(a.fileLoopCount(), -1);	// NETSCAPE 0: forever
		QCOMPARE(a.filePlays(), 0);
		// frame 3 has four squares along the top, not five
		QCOMPARE(at(a, 3, 2 + 3 * 7 + 1, 3), qRgb(0, 0, 0));
		QCOMPARE(at(a, 3, 2 + 4 * 7 + 1, 3), qRgb(255, 255, 255));
		// and its block at (48,48)
		QCOMPARE(at(a, 3, 56, 56), qRgb(255, 0, 255));
	}

	void partialFramesAreComposited() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_partial.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 5);
		for (int i = 0; i < 5; i++) QCOMPARE(a.frame(i).size(), QSize(32, 32));
		// frame 1: red patch, left in place
		QCOMPARE(at(a, 1, 2, 2), qRgb(255, 0, 0));
		QCOMPARE(at(a, 1, 20, 20), qRgb(255, 255, 255));
		// frame 2: green patch on top
		QCOMPARE(at(a, 2, 2, 2), qRgb(255, 0, 0));
		QCOMPARE(at(a, 2, 10, 10), qRgb(0, 255, 0));
		// frame 3: the green patch was restored to background, the blue one is
		// drawn. Qt restores to the file's background colour (white here), as
		// the GIF89a specification words it; browsers clear the patch to
		// transparent instead. The frames are composited either way.
		QCOMPARE(at(a, 3, 10, 10), qRgb(255, 255, 255));
		QCOMPARE(at(a, 3, 18, 18), qRgb(0, 0, 255));
		QCOMPARE(at(a, 3, 2, 2), qRgb(255, 0, 0));
		// frame 4: the blue patch was restored to how frame 2 left it (white)
		QCOMPARE(at(a, 4, 2, 2), qRgb(255, 0, 0));
		QCOMPARE(at(a, 4, 10, 10), qRgb(255, 255, 255));
		QCOMPARE(at(a, 4, 18, 18), qRgb(255, 255, 255));
		QCOMPARE(at(a, 4, 26, 26), qRgb(255, 255, 0));
	}

	void transparentGif() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_transparent.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 4);
		QCOMPARE(a.frame(0).size(), QSize(48, 48));
		QCOMPARE(qAlpha(at(a, 0, 40, 40)), 0);
		QCOMPARE(at(a, 0, 8, 8), qRgb(0, 255, 255));
		QCOMPARE(qAlpha(at(a, 1, 8, 8)), 0);	// cleared by disposal 2
		QCOMPARE(at(a, 1, 40, 8), qRgb(0, 255, 255));
		QCOMPARE(at(a, 2, 40, 40), qRgb(0, 255, 255));
		QCOMPARE(at(a, 3, 8, 40), qRgb(0, 255, 255));
		QCOMPARE(qAlpha(at(a, 3, 40, 40)), 0);
	}

	void delaysAreNormalised() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_delays.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 4);
		QCOMPARE(a.delay(0), 50);
		QCOMPARE(a.delay(1), 100);	// 0 ms
		QCOMPARE(a.delay(2), 100);	// 10 ms
		QCOMPARE(a.delay(3), 200);
		QCOMPARE(a.fileLoopCount(), 0);	// no NETSCAPE block
		QCOMPARE(a.filePlays(), 1);
	}

	void loopCountFromFile() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_loop3.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 3);
		QCOMPARE(a.fileLoopCount(), 3);
		QCOMPARE(a.filePlays(), 4);	// played once, then repeated 3 times
		a.useTestClock();
		a.play(-1, AnimatedImage::Forward);
		a.advanceTestClock(4 * 300 - 1);
		QVERIFY(a.isPlaying());
		a.advanceTestClock(2);
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 2);
	}

	void missingAndDamagedFiles() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("no_such_file.gif")), AnimatedImage::Unreadable);
		QCOMPARE(a.frameCount(), 0);
		QCOMPARE(a.loadFile(gif("make_test_gifs.py")), AnimatedImage::Unreadable);
		QVERIFY(!AnimatedImage::formatMissing(gif("static.gif")));
		QVERIFY(!AnimatedImage::formatMissing(gif("make_test_gifs.py")));
		// a picture format this Qt may or may not read: missing exactly when
		// no plugin reads it
		QCOMPARE(AnimatedImage::formatMissing(QStringLiteral("a.heic")),
			!QImageReader::supportedImageFormats().contains("heic"));
		QCOMPARE(AnimatedImage::formatMissing(QStringLiteral("A.JXL")),
			!QImageReader::supportedImageFormats().contains("jxl"));
	}

	void loadFromBytes() {
		QFile f(gif("anim_simple.gif"));
		QVERIFY(f.open(QIODevice::ReadOnly));
		AnimatedImage a;
		QCOMPARE(a.loadData(f.readAll(), "anim_simple.gif"), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 8);
	}

	void forwardForever() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_loop3.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		QVERIFY(!a.isPlaying());
		a.play(0, AnimatedImage::Forward);
		QCOMPARE(walk(a, 7, 100), QList<int>({0, 1, 2, 0, 1, 2, 0}));
		QVERIFY(a.isPlaying());
	}

	void reverseAndPingPong() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_partial.gif")), AnimatedImage::Loaded);	// 5 frames
		a.useTestClock();
		a.setFrame(4);
		a.play(0, AnimatedImage::Reverse);
		QCOMPARE(walk(a, 6, 100), QList<int>({4, 3, 2, 1, 0, 4}));
		a.stop();
		a.setFrame(0);
		a.play(0, AnimatedImage::PingPong);
		QCOMPARE(walk(a, 10, 100), QList<int>({0, 1, 2, 3, 4, 3, 2, 1, 0, 1}));
	}

	void finiteLoopsEndOnTheFinalFrame() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_loop3.gif")), AnimatedImage::Loaded);	// 3 x 100 ms
		a.useTestClock();
		a.play(2, AnimatedImage::Forward);
		QCOMPARE(walk(a, 6, 100), QList<int>({0, 1, 2, 0, 1, 2}));
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 2);
		a.advanceTestClock(1000);
		QCOMPARE(a.currentFrame(), 2);

		// ping-pong and reverse rest on frame 0
		a.setFrame(0);
		a.play(1, AnimatedImage::PingPong);
		QCOMPARE(walk(a, 4, 100), QList<int>({0, 1, 2, 1}));
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 0);
		a.setFrame(2);
		a.play(1, AnimatedImage::Reverse);
		a.advanceTestClock(300);
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 0);
	}

	void playAgainAfterTheEndStartsOver() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_loop3.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.play(1, AnimatedImage::Forward);
		a.advanceTestClock(300);
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 2);
		a.play(1, AnimatedImage::Forward);
		QCOMPARE(walk(a, 3, 100), QList<int>({0, 1, 2}));
		QVERIFY(!a.isPlaying());
	}

	void playStartsFromTheCurrentFrame() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_simple.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.setFrame(5);
		a.play(1, AnimatedImage::Forward);
		QCOMPARE(walk(a, 3, 100), QList<int>({5, 6, 7}));
		QVERIFY(!a.isPlaying());
	}

	void stopKeepsTheFrame() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_simple.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.play(0, AnimatedImage::Forward);
		a.advanceTestClock(250);
		a.stop();
		QCOMPARE(a.currentFrame(), 2);
		a.advanceTestClock(1000);
		QCOMPARE(a.currentFrame(), 2);
		QVERIFY(!a.isPlaying());
	}

	void setFrameWhilePlaying() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_simple.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.play(2, AnimatedImage::Forward);
		a.advanceTestClock(950);			// second cycle, frame 1
		QCOMPARE(a.currentFrame(), 1);
		a.setFrame(6);
		QCOMPARE(a.currentFrame(), 6);
		a.advanceTestClock(100);
		QCOMPARE(a.currentFrame(), 7);
		QVERIFY(a.isPlaying());
		a.advanceTestClock(100);			// that was the last cycle
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 7);
	}

	void speedChangesWithoutAJump() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("anim_simple.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.play(0, AnimatedImage::Forward);
		a.advanceTestClock(150);
		QCOMPARE(a.currentFrame(), 1);
		a.setSpeed(2.0);
		QCOMPARE(a.currentFrame(), 1);		// no jump
		a.advanceTestClock(25);				// 50 ms of timeline: 200 -> frame 2
		QCOMPARE(a.currentFrame(), 2);
		a.setSpeed(0.5);
		a.advanceTestClock(150);			// 75 ms: 275
		QCOMPARE(a.currentFrame(), 2);
		a.advanceTestClock(60);				// 30 ms more: 305
		QCOMPARE(a.currentFrame(), 3);
		a.setSpeed(0);						// refused
		QCOMPARE(a.speed(), 0.5);
	}

	void singleFrameAcceptsEverything() {
		AnimatedImage a;
		QCOMPARE(a.loadFile(gif("static.gif")), AnimatedImage::Loaded);
		a.useTestClock();
		a.play(0, AnimatedImage::PingPong);
		a.advanceTestClock(1000);
		QCOMPARE(a.currentFrame(), 0);
		QVERIFY(a.isPlaying());
		QVERIFY(!a.isAnimating());
		a.setFrame(0);
		a.setSpeed(3);
		a.stop();
		QVERIFY(!a.isPlaying());
		a.play(2, AnimatedImage::Reverse);
		a.advanceTestClock(200);
		QVERIFY(!a.isPlaying());
		QCOMPARE(a.currentFrame(), 0);
	}
};

QTEST_GUILESS_MAIN(AnimatedImageTest)
#include "AnimatedImageTest.moc"
