#!/usr/bin/env python3
"""Make the test GIFs in this folder.

    python TestSuite/gif/make_test_gifs.py

Writes, next to this script:

  static.gif            one frame, 32x32: left half red, right half blue
  anim_simple.gif       8 full 64x64 frames, 100 ms each, loops forever.
                        Frame n shows n+1 black squares along the top and a
                        coloured block that walks clockwise round the edge,
                        so the frame number can be read off the picture.
  anim_partial.gif      5 frames, 32x32. Frame 0 is the whole white picture;
                        frames 1-4 are 8x8 patches at (0,0), (8,8), (16,16)
                        and (24,24) with disposal methods 1 (leave), 2
                        (restore to background), 3 (restore to previous) and
                        1 again. Composited, frame 4 is: red at (0,0), the
                        background at (8,8) (Qt restores to the file's
                        background colour, white; browsers to transparent),
                        white at (16,16) (the blue patch of frame 3 restored
                        away), yellow at (24,24).
  anim_transparent.gif  4 frames, 48x48, colour 0 transparent: a 16x16 cyan
                        square visits the four corners on a clear picture.
  anim_delays.gif       4 frames, 32x32, delays 50, 0, 10 and 200 ms, and
                        no NETSCAPE block, so it plays once.
  anim_loop3.gif        3 frames, 32x32, 100 ms each, NETSCAPE loop count 3.

The encoder is written out here (LZW and all) rather than taken from Pillow,
so that the frame rectangles, disposal methods, delays and loop block are
exactly what the tests expect and nothing is optimised away. It needs only
the Python standard library. The files are made fresh each time and are
byte-for-byte the same on every run.
"""

import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))

# The global palette every file uses: 8 colours, so 3 bits a pixel.
BLACK, RED, GREEN, BLUE, WHITE, YELLOW, MAGENTA, CYAN = range(8)
PALETTE = [
    (0, 0, 0), (255, 0, 0), (0, 255, 0), (0, 0, 255),
    (255, 255, 255), (255, 255, 0), (255, 0, 255), (0, 255, 255),
]


def lzw(indices, min_code_size):
    """GIF-flavoured LZW: variable code width, LSB-first bit packing."""
    clear = 1 << min_code_size
    eoi = clear + 1
    out = bytearray()
    bitbuf = 0
    bitcount = 0

    def emit(code, width):
        nonlocal bitbuf, bitcount
        bitbuf |= code << bitcount
        bitcount += width
        while bitcount >= 8:
            out.append(bitbuf & 0xFF)
            bitbuf >>= 8
            bitcount -= 8

    def fresh():
        return {(i,): i for i in range(clear)}, eoi + 1, min_code_size + 1

    table, next_code, width = fresh()
    emit(clear, width)
    w = ()
    for k in indices:
        wk = w + (k,)
        if wk in table:
            w = wk
            continue
        emit(table[w], width)
        if next_code < 4095:
            table[wk] = next_code
            next_code += 1
            # the decoder adds its entry one code later than we do, so the
            # width goes up once the code just added no longer fits
            if next_code > (1 << width) and width < 12:
                width += 1
        else:
            emit(clear, width)
            table, next_code, width = fresh()
        w = (k,)
    if w:
        emit(table[w], width)
    emit(eoi, width)
    if bitcount:
        out.append(bitbuf & 0xFF)
    return bytes(out)


def sub_blocks(data):
    out = bytearray()
    for i in range(0, len(data), 255):
        chunk = data[i:i + 255]
        out.append(len(chunk))
        out += chunk
    out.append(0)
    return bytes(out)


def frame_bytes(pixels, left, top, w, h, delay_cs=None, disposal=0, transparent=None):
    """One frame: an optional Graphic Control Extension, then the image."""
    out = bytearray()
    if delay_cs is not None or disposal or transparent is not None:
        packed = (disposal & 7) << 2
        if transparent is not None:
            packed |= 1
        out += b'\x21\xF9\x04' + struct.pack('<BHB', packed, delay_cs or 0, transparent or 0) + b'\x00'
    out += b'\x2C' + struct.pack('<HHHHB', left, top, w, h, 0)
    min_code_size = 3
    out.append(min_code_size)
    out += sub_blocks(lzw(pixels, min_code_size))
    return bytes(out)


def gif(width, height, frames, loop=None, background=WHITE):
    out = bytearray(b'GIF89a')
    # global colour table of 2^(2+1) = 8 entries, 8 bits a primary
    out += struct.pack('<HHBBB', width, height, 0xF2, background, 0)
    for r, g, b in PALETTE:
        out += bytes((r, g, b))
    if loop is not None:
        out += b'\x21\xFF\x0BNETSCAPE2.0\x03\x01' + struct.pack('<H', loop) + b'\x00'
    for f in frames:
        out += f
    out += b'\x3B'
    return bytes(out)


def solid(w, h, colour):
    return [colour] * (w * h)


def canvas(w, h, colour):
    return [[colour] * w for _ in range(h)]


def fill(img, x, y, w, h, colour):
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            img[yy][xx] = colour


def flat(img):
    return [p for row in img for p in row]


def write(name, data):
    with open(os.path.join(HERE, name), 'wb') as f:
        f.write(data)
    print('wrote %-22s %5d bytes' % (name, len(data)))


def make_static():
    img = canvas(32, 32, RED)
    fill(img, 16, 0, 16, 32, BLUE)
    write('static.gif', gif(32, 32, [frame_bytes(flat(img), 0, 0, 32, 32)]))


def make_simple():
    # the block walks round the edge in 8 steps of 16 pixels
    path = [(0, 48), (16, 48), (32, 48), (48, 48), (48, 32), (48, 16), (32, 16), (16, 16)]
    colours = [RED, GREEN, BLUE, MAGENTA, CYAN, YELLOW, RED, GREEN]
    frames = []
    for n in range(8):
        img = canvas(64, 64, WHITE)
        for d in range(n + 1):
            fill(img, 2 + d * 7, 2, 5, 5, BLACK)	# n+1 squares: the frame number
        x, y = path[n]
        fill(img, x, y, 16, 16, colours[n])
        frames.append(frame_bytes(flat(img), 0, 0, 64, 64, delay_cs=10, disposal=1))
    write('anim_simple.gif', gif(64, 64, frames, loop=0))


def make_partial():
    frames = [
        frame_bytes(solid(32, 32, WHITE), 0, 0, 32, 32, delay_cs=10, disposal=1),
        frame_bytes(solid(8, 8, RED), 0, 0, 8, 8, delay_cs=10, disposal=1),
        # restore to background: its rectangle goes back to clear afterwards
        frame_bytes(solid(8, 8, GREEN), 8, 8, 8, 8, delay_cs=10, disposal=2, transparent=BLACK),
        # restore to previous: its rectangle goes back to how frame 2 left it
        frame_bytes(solid(8, 8, BLUE), 16, 16, 8, 8, delay_cs=10, disposal=3),
        frame_bytes(solid(8, 8, YELLOW), 24, 24, 8, 8, delay_cs=10, disposal=1),
    ]
    write('anim_partial.gif', gif(32, 32, frames, loop=0))


def make_transparent():
    corners = [(0, 0), (32, 0), (32, 32), (0, 32)]
    frames = []
    for x, y in corners:
        img = canvas(48, 48, BLACK)
        fill(img, x, y, 16, 16, CYAN)
        # disposal 2 so each square is cleared before the next is drawn
        frames.append(frame_bytes(flat(img), 0, 0, 48, 48, delay_cs=10, disposal=2, transparent=BLACK))
    write('anim_transparent.gif', gif(48, 48, frames, loop=0, background=BLACK))


def make_delays():
    frames = []
    for colour, delay in zip([RED, GREEN, BLUE, YELLOW], [5, 0, 1, 20]):
        frames.append(frame_bytes(solid(32, 32, colour), 0, 0, 32, 32, delay_cs=delay, disposal=1))
    write('anim_delays.gif', gif(32, 32, frames, loop=None))


def make_loop3():
    frames = []
    for colour in [RED, GREEN, BLUE]:
        frames.append(frame_bytes(solid(32, 32, colour), 0, 0, 32, 32, delay_cs=10, disposal=1))
    write('anim_loop3.gif', gif(32, 32, frames, loop=3))


if __name__ == '__main__':
    make_static()
    make_simple()
    make_partial()
    make_transparent()
    make_delays()
    make_loop3()
