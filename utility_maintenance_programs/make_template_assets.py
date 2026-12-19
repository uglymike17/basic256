#!/usr/bin/env python3
"""Make the two assets of the "Game with assets" project template.

    python utility_maintenance_programs/make_template_assets.py

writes resources/templates/game/Assets/ball.png (a 32x32 shaded ball on a
transparent background) and resources/templates/game/Assets/bounce.wav (a
short falling "boing", 16-bit mono 22050 Hz).

Both are drawn and synthesised here from nothing, with the Python standard
library only, so the template ships no picture or sound with someone else's
licence attached -- every byte comes from this script, which is GPL like the
rest of BASIC-256. Run it again after changing it and commit the outputs; the
build does not run it.

The output is deterministic (no randomness, no timestamps in the PNG), so
running it twice gives byte-identical files and git shows no change.
"""

import math
import os
import struct
import wave
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "..", "resources", "templates", "game", "Assets")

SIZE = 32


def ball_pixels():
    """RGBA rows of a ball lit from the upper left, with a soft edge."""
    rows = []
    centre = (SIZE - 1) / 2.0
    radius = SIZE / 2.0 - 1.0
    light = (-0.45, -0.55, 0.70)           # towards the viewer, upper left
    norm = math.sqrt(sum(c * c for c in light))
    light = tuple(c / norm for c in light)
    base = (230, 70, 40)                    # a warm red
    for y in range(SIZE):
        row = bytearray()
        for x in range(SIZE):
            dx = (x - centre) / radius
            dy = (y - centre) / radius
            d2 = dx * dx + dy * dy
            dist = math.sqrt(d2) * radius   # in pixels from the centre
            # one pixel of anti-aliasing at the rim
            alpha = max(0.0, min(1.0, radius + 0.5 - dist))
            if alpha <= 0.0:
                row += bytes((0, 0, 0, 0))
                continue
            dz = math.sqrt(max(0.0, 1.0 - min(1.0, d2)))
            diffuse = max(0.0, dx * light[0] + dy * light[1] + dz * light[2])
            # a small highlight, as on a shiny ball
            spec = diffuse ** 24
            shade = 0.25 + 0.75 * diffuse
            r, g, b = (min(255, int(c * shade + 255 * spec)) for c in base)
            row += bytes((r, g, b, int(round(alpha * 255))))
        rows.append(bytes(row))
    return rows


def write_png(path, rows):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + r for r in rows)      # filter type 0 on every row
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 6, 0, 0, 0))   # 8-bit RGBA
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def write_wav(path):
    """A 0.18 s tone sliding from 660 Hz down to 220 Hz, quick attack, decay."""
    rate = 22050
    seconds = 0.18
    n = int(rate * seconds)
    frames = bytearray()
    phase = 0.0
    for i in range(n):
        t = i / n
        freq = 660.0 * (1.0 - t) + 220.0 * t
        phase += 2.0 * math.pi * freq / rate
        attack = min(1.0, i / (rate * 0.005))     # 5 ms, so it does not click
        envelope = attack * (1.0 - t) ** 2
        sample = int(0.6 * 32767 * envelope * math.sin(phase))
        frames += struct.pack("<h", sample)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))


def main():
    os.makedirs(ASSETS, exist_ok=True)
    png = os.path.join(ASSETS, "ball.png")
    wav = os.path.join(ASSETS, "bounce.wav")
    write_png(png, ball_pixels())
    write_wav(wav)
    for p in (png, wav):
        size = os.path.getsize(p)
        assert size < 20 * 1024, "%s is %d bytes, over the 20 KB limit" % (p, size)
        print("%s  %d bytes" % (os.path.relpath(p, os.path.join(HERE, "..")), size))


if __name__ == "__main__":
    main()
