# msf_gif

A single-header animated GIF encoder by Miles Fogle.

- Upstream: https://github.com/notnullnotvoid/msf_gif
- Version: 2.4 (the `//version 2.4` line in the header)
- Commit: e280bc2189ed32b743c7f634cd21c0eb5def7046 (2025-09-10)
- File: `msf_gif.h`, unchanged from that commit
  (SHA-256 538513b65e93aba4e0a31be953d543f8d063ffe097dffb4d99b9c2b4d213cbf0)
- Licence: MIT or public domain (Unlicense), whichever you prefer; the
  text is in `LICENSE`, copied from the end of the header.

BASIC-256 uses it for GIFBEGIN, GIFFRAME, GIFEND and IMGSAVE of a `.gif`
file. `src/core/GifRecorder.cpp` is the only file that defines
`MSF_GIF_IMPL`, so the encoder is compiled once; nothing else includes
the header.

To update: replace `msf_gif.h` with the new release, update the version,
commit and checksum above, and run `TestSuite/gif/export_*.kbs` and the
GifRecorder unit test.
