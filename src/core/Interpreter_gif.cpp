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

// GIF recording opcodes: GIFBEGIN, GIFFRAME, GIFEND and GIFRECORDING().
//
// Interpreter::execByteCode() in Interpreter.cpp hands these to execGifOp().
// The recording itself is GifRecorder (see GifRecorder.h), a member of the
// interpreter.  A frame is the graphics window's image - what IMGSAVE saves
// from the screen - so it holds what the program has drawn, without sprites,
// and after FASTGRAPHICS it holds the drawing so far, REFRESH or not.  A run
// that ends with a recording still open has it finished by cleanup(), so a
// STOP or an error does not lose it.  Other places that know about the
// recording: GRAPHSIZE refuses a new size while one is open
// (Interpreter_graphics.cpp).

#include "InterpreterPrivate.h"

#ifdef Q_OS_WASM
#include <QFileInfo>
#endif

// Finish the open recording.  In the browser the file is also handed to the
// page to download, as the program's other saved files can only be reached
// that way.
GifRecorder::Result Interpreter::finishGifRecording() {
	const QString file = gif.fileName();
	GifRecorder::Result r = gif.finish();
#ifdef Q_OS_WASM
	if (r == GifRecorder::Ok) {
		QFile f(file);
		if (f.open(QIODevice::ReadOnly)) emit(offerDownload(QFileInfo(file).fileName(), f.readAll()));
	}
#endif
	return r;
}

void Interpreter::execGifOp(int opcode) {
	switch(opcode) {

		case OP_GIFBEGIN: {
			// GIFBEGIN file [, delay [, loops]]
			int loops = stack->popInt();
			int delay = stack->popInt();
			QString file = stack->popQString();
			if (gif.isRecording()) {
				error->q(ERROR_GIFRECORDING);
				break;
			}
			if (delay < 1 || delay > GifRecorder::MAX_DELAY) {
				error->q(ERROR_GIFDELAY);
				break;
			}
			if (loops < 0 || loops > GifRecorder::MAX_LOOPS) {
				error->q(ERROR_GIFLOOPS);
				break;
			}
			if (!fileSecurity.allowPath(file, tr("save an image to"))) break;
			GifRecorder::Result r = gif.begin(file, graphics->image->width(), graphics->image->height(), delay, loops);
			if (r == GifRecorder::OpenFailed) error->q(ERROR_GIFOPEN);
			else if (r != GifRecorder::Ok) error->q(ERROR_GIFWRITE);
		}
		break;

		case OP_GIFFRAME:
		case OP_GIFFRAMEDELAY: {
			// GIFFRAME [delay]
			int delay = 0;		// the recording's own
			if (opcode == OP_GIFFRAMEDELAY) delay = stack->popInt();
			if (!gif.isRecording()) {
				error->q(ERROR_GIFNOTRECORDING);
				break;
			}
			if (opcode == OP_GIFFRAMEDELAY && (delay < 1 || delay > GifRecorder::MAX_DELAY)) {
				error->q(ERROR_GIFDELAY);
				break;
			}
			switch (gif.addFrame(*graphics->image, delay)) {
				case GifRecorder::Ok:
					break;
				case GifRecorder::SizeChanged:
					error->q(ERROR_GIFSIZE);
					break;
				case GifRecorder::TooManyFrames:
					error->q(ERROR_GIFFRAMES);
					break;
				default:
					error->q(ERROR_GIFWRITE);
					break;
			}
		}
		break;

		case OP_GIFEND: {
			if (!gif.isRecording()) {
				error->q(ERROR_GIFNOTRECORDING);
				break;
			}
			GifRecorder::Result r = finishGifRecording();
			if (r == GifRecorder::NoFrames) error->q(ERROR_GIFNOFRAMES);
			else if (r != GifRecorder::Ok) error->q(ERROR_GIFWRITE);
		}
		break;

		case OP_GIFRECORDING: {
			stack->pushInt(gif.isRecording() ? 1 : 0);
		}
		break;

	}
}
