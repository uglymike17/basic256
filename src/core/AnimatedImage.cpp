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

#include "AnimatedImage.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QStringList>

#include <algorithm>
#include <cmath>

AnimatedImage::AnimatedImage()
	: fileLoops(0), cycle(0), playing(false), finished(false), loops(0),
	  mode(Forward), speedFactor(1.0), base(0), current(0), testElapsed(-1) {
}

bool AnimatedImage::formatMissing(const QString &file) {
	// Only the suffixes of real picture formats: a text file handed to
	// SPRITELOAD is a damaged picture, not a missing plugin, and keeps the
	// error it always had.
	static const QStringList pictureSuffixes = QStringList()
		<< "gif" << "png" << "jpg" << "jpeg" << "bmp" << "ico" << "svg"
		<< "webp" << "tif" << "tiff" << "tga" << "wbmp" << "pbm" << "pgm"
		<< "ppm" << "xbm" << "xpm" << "icns" << "heic" << "heif" << "avif"
		<< "jp2" << "jxl";
	const QString suffix = QFileInfo(file).suffix().toLower();
	if (suffix.isEmpty() || !pictureSuffixes.contains(suffix)) return false;
	if (suffix == "jpg") return !QImageReader::supportedImageFormats().contains("jpeg")
		&& !QImageReader::supportedImageFormats().contains("jpg");
	if (suffix == "tif") return !QImageReader::supportedImageFormats().contains("tiff");
	return !QImageReader::supportedImageFormats().contains(suffix.toLatin1());
}

AnimatedImage::LoadResult AnimatedImage::loadFile(const QString &file) {
	QImageReader reader(file);
	LoadResult r = read(reader);
	if (r == Unreadable && QFileInfo(file).exists() && formatMissing(file)) r = UnsupportedFormat;
	return r;
}

AnimatedImage::LoadResult AnimatedImage::loadData(const QByteArray &data, const QString &nameForFormat) {
	QByteArray copy(data);
	QBuffer buffer(&copy);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer);
	LoadResult r = read(reader);
	if (r == Unreadable && !data.isEmpty() && formatMissing(nameForFormat)) r = UnsupportedFormat;
	return r;
}

AnimatedImage::LoadResult AnimatedImage::read(QImageReader &reader) {
	frames.clear();
	delays.clear();
	fileLoops = 0;
	playing = false;
	finished = false;
	current = 0;

	// refuse before decoding when the size and the frame count say it is too
	// big - the frames are kept whole, 4 bytes a pixel
	const QSize size = reader.size();
	const int count = reader.imageCount();
	if (size.isValid() && count > 0) {
		if ((qint64) size.width() * size.height() * 4 * count > MAX_BYTES) return TooLarge;
	}

	const bool animated = reader.supportsAnimation();
	qint64 bytes = 0;
	while (reader.canRead()) {
		QImage img = reader.read();
		if (img.isNull()) break;
		img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
		bytes += img.sizeInBytes();
		if (bytes > MAX_BYTES) {
			frames.clear();
			delays.clear();
			return TooLarge;
		}
		frames.append(img);
		// after read(), nextImageDelay() is how long the frame just read is shown
		delays.append(normaliseDelay(animated ? reader.nextImageDelay() : 0));
		if (!animated) break;
	}
	if (frames.isEmpty()) return Unreadable;
	if (animated) fileLoops = reader.loopCount();
	buildSequence();
	return Loaded;
}

void AnimatedImage::setSingleFrame(const QImage &image) {
	frames.clear();
	delays.clear();
	frames.append(image);
	delays.append(normaliseDelay(0));
	fileLoops = 0;
	playing = false;
	finished = false;
	current = 0;
	buildSequence();
}

int AnimatedImage::filePlays() const {
	// Qt reports -1 for "forever", 0 when there is no loop block (the
	// picture is shown once) and otherwise the block's count, which by
	// browser convention is the number of repeats AFTER the first play
	if (fileLoops < 0) return 0;
	return fileLoops + 1;
}

void AnimatedImage::buildSequence() {
	sequence.clear();
	starts.clear();
	const int n = frames.size();
	if (mode == Reverse) {
		for (int i = n - 1; i >= 0; i--) sequence.append(i);
	} else {
		for (int i = 0; i < n; i++) sequence.append(i);
		if (mode == PingPong) {
			// back down again, without showing either end frame twice
			for (int i = n - 2; i >= 1; i--) sequence.append(i);
		}
	}
	cycle = 0;
	for (int i = 0; i < sequence.size(); i++) {
		starts.append(cycle);
		cycle += delays.at(sequence.at(i));
	}
}

int AnimatedImage::sequenceIndexOf(int frameNumber, bool preferReturn) const {
	const int n = frames.size();
	if (preferReturn) {
		// the second, downward half of a ping-pong, if the frame is in it
		for (int k = n; k < sequence.size(); k++) {
			if (sequence.at(k) == frameNumber) return k;
		}
	}
	for (int k = 0; k < sequence.size(); k++) {
		if (sequence.at(k) == frameNumber) return k;
	}
	return 0;
}

void AnimatedImage::restartClock() {
	if (testElapsed >= 0) testElapsed = 0;
	else clock.start();
}

double AnimatedImage::elapsedMs() const {
	if (testElapsed >= 0) return testElapsed;
	return clock.nsecsElapsed() / 1000000.0;
}

double AnimatedImage::position() const {
	return base + elapsedMs() * speedFactor;
}

void AnimatedImage::settle(double pos) {
	if (sequence.isEmpty() || cycle <= 0) return;
	if (loops > 0 && pos >= loops * cycle) {
		// the last cycle is over: rest on the final frame
		playing = false;
		finished = true;
		current = (mode == Forward) ? frames.size() - 1 : 0;
		return;
	}
	double within = std::fmod(pos, cycle);
	if (within < 0) within = 0;
	// the last entry that starts at or before 'within'
	int k = (int) (std::upper_bound(starts.begin(), starts.end(), within) - starts.begin()) - 1;
	if (k < 0) k = 0;
	current = sequence.at(k);
}

bool AnimatedImage::sync() {
	if (!playing) return false;
	const int was = current;
	settle(position());
	return current != was;
}

void AnimatedImage::play(int newLoops, int newMode) {
	sync();
	if (newLoops < 0) newLoops = filePlays();
	const bool restart = finished;
	mode = newMode;
	loops = newLoops;
	buildSequence();
	// start from the frame showing now - unless that is the frame a finished
	// play came to rest on, when the animation would only show that one frame
	// and stop: then start the cycle from its beginning
	int k = restart ? 0 : sequenceIndexOf(current, false);
	base = starts.at(k);
	current = sequence.at(k);
	finished = false;
	playing = true;
	restartClock();
}

void AnimatedImage::stop() {
	sync();
	playing = false;
	finished = false;
}

void AnimatedImage::setFrame(int n) {
	if (n < 0 || n >= frames.size()) return;
	if (playing) {
		const double pos = position();
		settle(pos);
	}
	if (playing) {
		// carry on from the new frame, keeping the cycles already played and,
		// in a ping-pong, the direction it is going in
		const double pos = position();
		const double played = std::floor(pos / cycle) * cycle;
		const double within = pos - played;
		const int at = (int) (std::upper_bound(starts.begin(), starts.end(), within) - starts.begin()) - 1;
		const bool goingBack = mode == PingPong && at >= frames.size();
		base = played + starts.at(sequenceIndexOf(n, goingBack));
		restartClock();
	}
	current = n;
	finished = false;
}

void AnimatedImage::setSpeed(double factor) {
	if (!(factor > 0)) return;
	if (playing) {
		// carry on from exactly where the timeline is, so nothing jumps
		base = position();
		restartClock();
	}
	speedFactor = factor;
}
