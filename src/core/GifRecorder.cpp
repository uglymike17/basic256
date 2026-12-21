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

#include "GifRecorder.h"

#include <QFile>
#include <QPainter>

// the one translation unit that compiles msf_gif; its own code is left as
// upstream wrote it, warnings and all
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
// GCC and Clang (also Emscripten's); each name is one both know
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wundef"
#endif
#define MSF_GIF_IMPL
#include "../../third_party/msf_gif/msf_gif.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

// msf_gif's quality, 1..16: 16 is its highest and the one it recommends
static const int GIF_QUALITY = 16;

// offsets in the 32-byte header msf_gif_begin() writes: "GIF89a", the
// logical screen (7 bytes), then the NETSCAPE2.0 block, whose 16-bit loop
// count is at 29 and 30
static const int GIF_SCREEN_END = 13;
static const int GIF_LOOP_COUNT = 29;

struct GifRecorder::Encoder {
	MsfGifState state;
	bool failed;
};

// the recording's header says how often to play: nothing (play once), or the
// number of repeats after the first play, 0 meaning for ever
static void setLoops(MsfGifState *state, int loops) {
	MsfGifBuffer *head = state->listHead;
	if (!head) return;
	if (loops == 1) {
		head->size = GIF_SCREEN_END;
		return;
	}
	const int repeats = loops <= 0 ? 0 : loops - 1;
	head->data[GIF_LOOP_COUNT] = (uint8_t) (repeats & 0xff);
	head->data[GIF_LOOP_COUNT + 1] = (uint8_t) ((repeats >> 8) & 0xff);
}

GifRecorder::GifRecorder()
	: encoder(nullptr), out(nullptr), delayDefault(DEFAULT_DELAY), frames(0) {
}

GifRecorder::~GifRecorder() {
	abort();
}

size_t GifRecorder::writeToFile(const void *buffer, size_t size, size_t count, void *stream) {
	const qint64 bytes = (qint64) (size * count);
	if (bytes == 0) return count;
	QFile *file = static_cast<QFile *>(stream);
	if (!buffer || file->write(static_cast<const char *>(buffer), bytes) != bytes) return 0;
	return count;
}

QImage GifRecorder::toFrame(const QImage &picture) {
	QImage frame(picture.size(), QImage::Format_RGBA8888);
	frame.fill(Qt::white);
	QPainter p(&frame);
	p.drawImage(0, 0, picture);
	p.end();
	return frame;
}

GifRecorder::Result GifRecorder::begin(const QString &file, int width, int height, int delay, int loops) {
	abort();
	out = new QFile(file);
	if (!out->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		delete out;
		out = nullptr;
		return OpenFailed;
	}
	encoder = new Encoder();
	encoder->state = MsfGifState();
	encoder->failed = false;
	if (!msf_gif_begin_to_file(&encoder->state, width, height, &GifRecorder::writeToFile, out)) {
		// too big for a GIF, or out of memory
		close(true);
		return WriteFailed;
	}
	setLoops(&encoder->state, loops);
	path = file;
	frameSize = QSize(width, height);
	delayDefault = delay > 0 ? delay : DEFAULT_DELAY;
	frames = 0;
	return Ok;
}

GifRecorder::Result GifRecorder::addFrame(const QImage &picture, int delay) {
	if (!encoder) return WriteFailed;
	if (picture.size() != frameSize) return SizeChanged;
	if (frames >= MAX_FRAMES) return TooManyFrames;
	if (encoder->failed) return WriteFailed;
	QImage frame = toFrame(picture);
	if (!msf_gif_frame_to_file(&encoder->state, frame.bits(), delay > 0 ? delay : delayDefault,
			GIF_QUALITY, (int) frame.bytesPerLine())) {
		// msf_gif has let go of the recording; GIFEND still closes it
		encoder->failed = true;
		return WriteFailed;
	}
	frames++;
	return Ok;
}

GifRecorder::Result GifRecorder::finish() {
	if (!encoder) return Ok;
	if (frames == 0) {
		close(true);
		return NoFrames;
	}
	bool ok = !encoder->failed && msf_gif_end_to_file(&encoder->state);
	if (ok) ok = out->flush();
	// the state is freed by msf_gif_end_to_file() whatever happens
	delete encoder;
	encoder = nullptr;
	out->close();
	if (!ok) out->remove();
	delete out;
	out = nullptr;
	return ok ? Ok : WriteFailed;
}

void GifRecorder::abort() {
	if (encoder || out) close(true);
}

void GifRecorder::close(bool removeFile) {
	if (encoder) {
		// frees the encoder's buffers without writing anything more
		MsfGifResult rest = msf_gif_end(&encoder->state);
		msf_gif_free(rest);
		delete encoder;
		encoder = nullptr;
	}
	if (out) {
		out->close();
		if (removeFile) out->remove();
		delete out;
		out = nullptr;
	}
	frames = 0;
}

bool GifRecorder::saveStill(const QImage &picture, const QString &file) {
	if (picture.isNull()) return false;
	MsfGifState state = MsfGifState();
	if (!msf_gif_begin(&state, picture.width(), picture.height())) return false;
	setLoops(&state, 1);
	QImage frame = toFrame(picture);
	msf_gif_frame(&state, frame.bits(), DEFAULT_DELAY, GIF_QUALITY, (int) frame.bytesPerLine());
	MsfGifResult result = msf_gif_end(&state);
	bool ok = false;
	if (result.data) {
		QFile f(file);
		ok = f.open(QIODevice::WriteOnly | QIODevice::Truncate)
			&& f.write(static_cast<const char *>(result.data), (qint64) result.dataSize) == (qint64) result.dataSize;
		if (f.isOpen()) f.close();
	}
	msf_gif_free(result);
	return ok;
}
