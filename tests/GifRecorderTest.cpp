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

// Tests for GifRecorder, the GIF writer behind GIFBEGIN, GIFFRAME, GIFEND
// and IMGSAVE of a .gif file. Every GIF it writes is read back with
// AnimatedImage, the reader behind SPRITELOAD, so the two parts check each
// other. Built only with -DBASIC256_BUILD_TESTS=ON; CI runs it on Linux:
//
//   cmake -B build -DBASIC256_BUILD_TESTS=ON && cmake --build build --target GifRecorderTest
//   QT_QPA_PLATFORM=offscreen build/GifRecorderTest
//
// encodeSpeed prints how long a 640x480 frame takes. It warns if a frame takes
// longer than a 25 fps program has for it, which can just mean a slow or busy
// machine, and fails only if it takes far longer than that.

#include <QElapsedTimer>
#include <QFileInfo>
#include <QFile>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

#include "AnimatedImage.h"
#include "GifRecorder.h"

class GifRecorderTest : public QObject {
	Q_OBJECT

private:
	QTemporaryDir dir;

	QString path(const char *name) const { return dir.filePath(QLatin1String(name)); }

	static QImage solid(int w, int h, QColor c) {
		QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
		img.fill(c);
		return img;
	}

	// the colours GIF quantisation keeps are close to, not always the same
	// as, the ones drawn
	static bool near(QRgb a, QColor b, int tolerance = 12) {
		return qAbs(qRed(a) - b.red()) <= tolerance && qAbs(qGreen(a) - b.green()) <= tolerance
			&& qAbs(qBlue(a) - b.blue()) <= tolerance;
	}

	static QByteArray bytes(const QString &file) {
		QFile f(file);
		return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
	}

	// records frames of the given colours; returns the file
	QString record(const char *name, int loops, const QList<QColor> &colours, int delay = 4) {
		GifRecorder rec;
		const QString file = path(name);
		if (rec.begin(file, 40, 30, delay, loops) != GifRecorder::Ok) return QString();
		for (const QColor &c : colours) {
			if (rec.addFrame(solid(40, 30, c)) != GifRecorder::Ok) return QString();
		}
		return rec.finish() == GifRecorder::Ok ? file : QString();
	}

private slots:
	void initTestCase() {
		QVERIFY(dir.isValid());
	}

	void roundTrip() {
		GifRecorder rec;
		const QString file = path("roundtrip.gif");
		QCOMPARE(rec.begin(file, 64, 48, 5, 0), GifRecorder::Ok);
		QVERIFY(rec.isRecording());
		QCOMPARE(rec.size(), QSize(64, 48));
		QCOMPARE(rec.addFrame(solid(64, 48, Qt::red)), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(64, 48, Qt::green), 20), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(64, 48, Qt::blue)), GifRecorder::Ok);
		QCOMPARE(rec.frameCount(), 3);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		QVERIFY(!rec.isRecording());

		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 3);
		QCOMPARE(a.frame(0).size(), QSize(64, 48));
		QVERIFY(near(a.frame(0).pixel(10, 10), Qt::red));
		QVERIFY(near(a.frame(1).pixel(10, 10), Qt::green));
		QVERIFY(near(a.frame(2).pixel(63, 47), Qt::blue));
		QCOMPARE(a.delay(0), 50);
		QCOMPARE(a.delay(1), 200);
		QCOMPARE(a.delay(2), 50);
	}

	void drawingsSurviveQuantisation() {
		// a frame with several colours: each one stays where it was drawn
		QImage img = solid(80, 60, Qt::white);
		QPainter p(&img);
		p.fillRect(0, 0, 40, 30, Qt::red);
		p.fillRect(40, 0, 40, 30, Qt::yellow);
		p.fillRect(0, 30, 40, 30, Qt::darkBlue);
		p.end();
		GifRecorder rec;
		const QString file = path("quadrants.gif");
		QCOMPARE(rec.begin(file, 80, 60, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(img), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(img), GifRecorder::Ok);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 2);
		for (int f = 0; f < 2; f++) {
			QVERIFY(near(a.frame(f).pixel(5, 5), Qt::red));
			QVERIFY(near(a.frame(f).pixel(75, 5), Qt::yellow));
			QVERIFY(near(a.frame(f).pixel(5, 55), Qt::darkBlue));
			QVERIFY(near(a.frame(f).pixel(75, 55), Qt::white));
		}
	}

	void transparencyBecomesWhite() {
		GifRecorder rec;
		const QString file = path("clear.gif");
		QCOMPARE(rec.begin(file, 20, 20, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(20, 20, Qt::transparent)), GifRecorder::Ok);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(qAlpha(a.frame(0).pixel(5, 5)), 255);
		QVERIFY(near(a.frame(0).pixel(5, 5), Qt::white, 0));
	}

	void loopsAreTotalPlays() {
		// loops 0: for ever, written as NETSCAPE 0
		QString file = record("loops0.gif", 0, {Qt::red, Qt::blue});
		QVERIFY(!file.isEmpty());
		QByteArray b = bytes(file);
		QCOMPARE(b.mid(16, 11), QByteArray("NETSCAPE2.0"));
		QCOMPARE((int) (uchar) b[29] | ((int) (uchar) b[30] << 8), 0);
		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.filePlays(), 0);

		// loops 1: once, with no NETSCAPE block at all
		file = record("loops1.gif", 1, {Qt::red, Qt::blue});
		QVERIFY(!file.isEmpty());
		b = bytes(file);
		QVERIFY(!b.contains("NETSCAPE2.0"));
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 2);
		QCOMPARE(a.filePlays(), 1);

		// loops 3: NETSCAPE 2, repeats after the first play
		file = record("loops3.gif", 3, {Qt::red, Qt::blue});
		QVERIFY(!file.isEmpty());
		b = bytes(file);
		QCOMPARE((int) (uchar) b[29] | ((int) (uchar) b[30] << 8), 2);
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.filePlays(), 3);

		// the largest count
		file = record("loopsmax.gif", GifRecorder::MAX_LOOPS, {Qt::red, Qt::blue});
		QVERIFY(!file.isEmpty());
		b = bytes(file);
		QCOMPARE((int) (uchar) b[29] | ((int) (uchar) b[30] << 8), GifRecorder::MAX_LOOPS - 1);
	}

	void sizeMustNotChange() {
		GifRecorder rec;
		QCOMPARE(rec.begin(path("size.gif"), 30, 20, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(30, 20, Qt::red)), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(31, 20, Qt::red)), GifRecorder::SizeChanged);
		QVERIFY(rec.isRecording());
		QCOMPARE(rec.frameCount(), 1);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
	}

	void frameLimit() {
		GifRecorder rec;
		const QString file = path("limit.gif");
		QCOMPARE(rec.begin(file, 2, 2, 1, 0), GifRecorder::Ok);
		const QImage img = solid(2, 2, Qt::black);
		for (int i = 0; i < GifRecorder::MAX_FRAMES; i++) {
			QCOMPARE(rec.addFrame(img), GifRecorder::Ok);
		}
		QCOMPARE(rec.addFrame(img), GifRecorder::TooManyFrames);
		QCOMPARE(rec.frameCount(), GifRecorder::MAX_FRAMES);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), GifRecorder::MAX_FRAMES);
	}

	void noFramesLeavesNoFile() {
		GifRecorder rec;
		const QString file = path("empty.gif");
		QCOMPARE(rec.begin(file, 10, 10, 4, 0), GifRecorder::Ok);
		QVERIFY(QFile::exists(file));		// created at once
		QCOMPARE(rec.finish(), GifRecorder::NoFrames);
		QVERIFY(!rec.isRecording());
		QVERIFY(!QFile::exists(file));
	}

	void abortRemovesTheFile() {
		GifRecorder rec;
		const QString file = path("aborted.gif");
		QCOMPARE(rec.begin(file, 10, 10, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(10, 10, Qt::red)), GifRecorder::Ok);
		rec.abort();
		QVERIFY(!rec.isRecording());
		QVERIFY(!QFile::exists(file));
	}

	void unwritablePathFailsAtBegin() {
		GifRecorder rec;
		QCOMPARE(rec.begin(path("no/such/folder/x.gif"), 10, 10, 4, 0), GifRecorder::OpenFailed);
		QVERIFY(!rec.isRecording());
		QCOMPARE(rec.finish(), GifRecorder::Ok);	// nothing to finish
	}

	void beginAgainStartsANewRecording() {
		GifRecorder rec;
		QCOMPARE(rec.begin(path("first.gif"), 10, 10, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.addFrame(solid(10, 10, Qt::red)), GifRecorder::Ok);
		QCOMPARE(rec.begin(path("second.gif"), 12, 12, 4, 0), GifRecorder::Ok);
		QCOMPARE(rec.frameCount(), 0);
		QCOMPARE(rec.addFrame(solid(12, 12, Qt::red)), GifRecorder::Ok);
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		AnimatedImage a;
		QCOMPARE(a.loadFile(path("second.gif")), AnimatedImage::Loaded);
		QCOMPARE(a.frame(0).size(), QSize(12, 12));
	}

	void stillGif() {
		const QString file = path("still.gif");
		QVERIFY(GifRecorder::saveStill(solid(25, 15, Qt::magenta), file));
		QVERIFY(!bytes(file).contains("NETSCAPE2.0"));
		AnimatedImage a;
		QCOMPARE(a.loadFile(file), AnimatedImage::Loaded);
		QCOMPARE(a.frameCount(), 1);
		QCOMPARE(a.frame(0).size(), QSize(25, 15));
		QVERIFY(near(a.frame(0).pixel(3, 3), Qt::magenta));
		QVERIFY(!GifRecorder::saveStill(QImage(), path("null.gif")));
		QVERIFY(!GifRecorder::saveStill(solid(5, 5, Qt::red), path("no/such/folder/x.gif")));
	}

	void encodeSpeed() {
		// a busy 640x480 picture, a little different each frame
		const int frames = 50;
		GifRecorder rec;
		QCOMPARE(rec.begin(path("speed.gif"), 640, 480, 4, 0), GifRecorder::Ok);
		QImage img(640, 480, QImage::Format_ARGB32_Premultiplied);
		qint64 total = 0;
		for (int f = 0; f < frames; f++) {
			QPainter p(&img);
			QLinearGradient g(0, 0, 640, 480);
			g.setColorAt(0, QColor::fromHsv((f * 7) % 360, 200, 255));
			g.setColorAt(1, QColor::fromHsv((f * 7 + 180) % 360, 255, 120));
			p.fillRect(img.rect(), g);
			p.setRenderHint(QPainter::Antialiasing);
			for (int i = 0; i < 40; i++) {
				p.setBrush(QColor::fromHsv((i * 37 + f * 5) % 360, 255, 255));
				p.drawEllipse(QPointF(320 + 250 * std::cos(i + f * 0.1), 240 + 200 * std::sin(i * 1.3 + f * 0.1)), 30, 30);
			}
			p.end();
			QElapsedTimer t;
			t.start();
			QCOMPARE(rec.addFrame(img), GifRecorder::Ok);
			total += t.nsecsElapsed();
		}
		QElapsedTimer t;
		t.start();
		QCOMPARE(rec.finish(), GifRecorder::Ok);
		total += t.nsecsElapsed();
		const double ms = total / 1e6 / frames;
		qInfo("640x480: %.2f ms a frame (%d frames, %lld bytes)", ms, frames,
			(long long) QFileInfo(path("speed.gif")).size());
		if (ms >= 40.0) {
			qWarning("\n"
				"************************************************************\n"
				"*** WARNING: GIF ENCODING IS SLOW: %.2f ms a frame\n"
				"*** A 25 fps program has only 40 ms for each frame.\n"
				"************************************************************", ms);
		}
		QVERIFY2(ms < 1000.0, "a frame must take less than a second, even on a slow machine");
	}
};

QTEST_GUILESS_MAIN(GifRecorderTest)
#include "GifRecorderTest.moc"
