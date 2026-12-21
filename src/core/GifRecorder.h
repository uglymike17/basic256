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

#ifndef GIFRECORDER_H
#define GIFRECORDER_H

#include <QImage>
#include <QSize>
#include <QString>

class QFile;

/*
 * GifRecorder - writes an animated GIF one frame at a time (GIFBEGIN,
 * GIFFRAME, GIFEND) and single-frame GIFs (IMGSAVE).
 *
 * The encoder is msf_gif (third_party/msf_gif), compiled in GifRecorder.cpp
 * and nowhere else.  Frames are streamed: each one is quantised and
 * compressed when it is added and written to the file at the next one, so
 * a recording holds one compressed frame in memory however long it runs.
 * The file is opened, and so created, by begin(): a path that cannot be
 * written fails there, not after minutes of recording.
 *
 * Pictures
 * --------
 * Every frame is the picture given, composited over white, since a GIF of
 * the graphics window has no use for transparency (the window itself shows
 * its background behind a transparent area).  GIF keeps at most 256 colours
 * a frame; msf_gif picks them for each frame at its highest quality.
 *
 * Delays and loops
 * ----------------
 * Delays are in hundredths of a second, the GIF's own unit, from 1 to
 * MAX_DELAY.  loops is the number of times the animation plays: 0 for ever,
 * 1 once, n n times.  The NETSCAPE2.0 block msf_gif writes in the header
 * says "for ever"; begin() rewrites its count, which a GIF reads as repeats
 * after the first play (n - 1), or leaves the block out when loops is 1.
 *
 * Threading
 * ---------
 * None of its own: the interpreter calls it from its thread, with pictures
 * that belong to that thread.
 */
class GifRecorder {
	public:
		enum Result {
			Ok,
			OpenFailed,		// begin(): the file cannot be created
			WriteFailed,	// the file could not be written (disk full...)
			SizeChanged,	// addFrame(): the picture is not the recording's size
			TooManyFrames,	// addFrame(): MAX_FRAMES already recorded
			NoFrames		// finish(): GIFEND before any GIFFRAME
		};

		static const int MAX_FRAMES = 3000;
		static const int MAX_DELAY = 65535;
		static const int MAX_LOOPS = 65535;
		static const int DEFAULT_DELAY = 4;		// 25 frames a second

		GifRecorder();
		~GifRecorder();

		// opens file and starts a recording of width x height pictures
		Result begin(const QString &file, int width, int height, int delay, int loops);
		// one frame; delay <= 0 means the recording's default delay
		Result addFrame(const QImage &picture, int delay = 0);
		// writes what is left and closes the file; a recording without a
		// frame removes its file and gives NoFrames
		Result finish();
		// closes and removes the file, as if begin() was never called
		void abort();

		bool isRecording() const { return encoder != nullptr; }
		int frameCount() const { return frames; }
		QSize size() const { return frameSize; }
		int defaultDelay() const { return delayDefault; }
		QString fileName() const { return path; }

		// a one-frame GIF of picture, for IMGSAVE
		static bool saveStill(const QImage &picture, const QString &file);
		// picture over white, as RGBA8888 - what a frame is made from
		static QImage toFrame(const QImage &picture);

	private:
		struct Encoder;
		Encoder *encoder;
		QFile *out;
		QString path;
		QSize frameSize;
		int delayDefault;
		int frames;

		void close(bool removeFile);
		static size_t writeToFile(const void *buffer, size_t size, size_t count, void *stream);

		GifRecorder(const GifRecorder &) = delete;
		GifRecorder &operator=(const GifRecorder &) = delete;
};

#endif // GIFRECORDER_H
