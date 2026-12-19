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

#ifndef ANIMATEDIMAGE_H
#define ANIMATEDIMAGE_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QImage>
#include <QString>
#include <QVector>

/*
 * AnimatedImage - every frame of a picture file, and where in them a sprite
 * that plays it has got to.
 *
 * Loading
 * -------
 * load() reads every frame Qt's image reader gives for the file (a GIF has
 * one or more, every other format one), each as a whole, composited picture
 * in ARGB32_Premultiplied, with the time it is shown for.  Qt's GIF reader
 * does the compositing itself - each frame it hands back is the full canvas
 * after the frame's patch was drawn and the previous frame disposed of, by
 * all three disposal methods - and tests/AnimatedImageTest.cpp checks that
 * against TestSuite/gif/anim_partial.gif.  "Restore to background" fills the
 * patch with the file's background colour, as the GIF89a specification has
 * it; browsers clear it to transparent instead, so a GIF that relies on that
 * can look different here than in a browser.
 *
 * Delays are normalised the way browsers do it: a frame given 10 ms or less
 * (0 included) is shown for 100 ms.
 *
 * Before decoding, the size the frames will take is worked out from the
 * picture's size and frame count; more than MAX_BYTES (256 MB) is refused
 * with TooLarge rather than running a Raspberry Pi or a browser tab out of
 * memory.
 *
 * Playback
 * --------
 * Which frame is showing is worked out from the clock, never from how many
 * times somebody asked: play() notes where on the animation's timeline the
 * current frame sits and starts a QElapsedTimer, and every later question
 * (sync(), currentFrame(), isPlaying()) turns elapsed time x speed into a
 * place on the timeline, then into a frame.  So the animation runs at the
 * speed the file says however fast or slow the BASIC program is.
 *
 * One cycle of the timeline is the frames in order: forward 0..last, reverse
 * last..0, ping-pong 0..last..1 (the end frames are not shown twice, so a
 * ping-pong of 0,1,2,3 is 0,1,2,3,2,1 and then 0 again).  With a finite
 * number of loops the animation stops once that many cycles have run and
 * rests on its final frame: the last one going forward, frame 0 in reverse
 * and ping-pong.
 *
 * play() starts from the frame showing now.  The one exception is a sprite
 * resting on the final frame of a play that ran out of loops: starting there
 * would show that frame once and stop, so it starts the cycle from its
 * beginning instead.
 *
 * setSpeed() and setFrame() while playing restart the timer from where the
 * timeline has got to, so neither makes the picture jump, and setFrame()
 * keeps the number of loops already played.
 *
 * A picture with one frame can do all of this too; nothing visible happens.
 *
 * Threading: none of its own.  The sprite layer that owns it is used only on
 * the interpreter thread (see SpriteLayer.h).
 */

class AnimatedImage {
	public:
		enum Mode { Forward = 0, PingPong = 1, Reverse = 2 };
		enum LoadResult { Loaded, Unreadable, UnsupportedFormat, TooLarge };

		static const qint64 MAX_BYTES = 256LL * 1024 * 1024;

		AnimatedImage();

		// Read every frame of a file, or of bytes fetched for it (WASM). On
		// failure the image is left empty.
		LoadResult loadFile(const QString &file);
		LoadResult loadData(const QByteArray &data, const QString &nameForFormat = QString());
		// One frame made from a picture the sprite already has (SPRITEPOLY,
		// SPRITETEXT, SPRITESLICE, or a one-frame file)
		void setSingleFrame(const QImage &image);

		int frameCount() const { return frames.size(); }
		const QImage &frame(int n) const { return frames.at(n); }
		int delay(int n) const { return delays.at(n); }	// ms, normalised
		// The file's NETSCAPE loop count as Qt reports it: -1 loop forever,
		// 0 no loop block (play once), n repeat n times after the first play
		int fileLoopCount() const { return fileLoops; }
		// The same as total plays, which is what play() counts: 0 = forever
		int filePlays() const;

		// SPRITEPLAY: loops 0 forever, -1 what the file says, n cycles
		void play(int loops, int mode);
		void stop();						// SPRITESTOP: stays on the current frame
		void setFrame(int n);				// SPRITEFRAME n, f
		void setSpeed(double factor);		// SPRITESPEED: factor > 0, checked by the caller
		double speed() const { return speedFactor; }

		// Advance to the frame the clock says; true when it changed
		bool sync();
		int currentFrame() { sync(); return current; }
		bool isPlaying() { sync(); return playing; }
		// Playing, and with more than one frame, so the screen needs redrawing
		// as time passes
		bool isAnimating() { return frames.size() > 1 && isPlaying(); }

		// Normalise one delay the way browsers do: <= 10 ms becomes 100 ms
		static int normaliseDelay(int ms) { return ms <= 10 ? 100 : ms; }
		// True when 'file' names a picture whose format this Qt cannot read at
		// all (a .gif, say, with the gif plugin missing) - to tell that apart
		// from a damaged or missing file
		static bool formatMissing(const QString &file);

		// Tests only (tests/AnimatedImageTest.cpp): replace the real clock
		// with one that moves only when advanceTestClock() is called
		void useTestClock() { testElapsed = 0; }
		void advanceTestClock(double ms) { testElapsed += ms; }

	private:
		LoadResult read(class QImageReader &reader);
		void buildSequence();
		int sequenceIndexOf(int frameNumber, bool preferReturn) const;
		void restartClock();
		double elapsedMs() const;
		double position() const;		// ms along the timeline, clock included
		void settle(double pos);		// set current/playing from a position

		QVector<QImage> frames;
		QVector<int> delays;
		int fileLoops;

		// the frame order of one cycle, and when each entry starts in it
		QVector<int> sequence;
		QVector<double> starts;
		double cycle;					// ms in one cycle

		bool playing;
		bool finished;					// stopped because its loops ran out
		int loops;						// cycles to play, 0 = forever
		int mode;
		double speedFactor;
		QElapsedTimer clock;
		double base;					// timeline position when the clock started
		int current;
		double testElapsed;				// >= 0: the test clock is in use
};

#endif
