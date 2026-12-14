# Decoder fixtures

## `musepack_sv8.mpc`

Self-generated Musepack SV8 regression sample. Not commercial music.

- Source: synthetic soft A-minor pad (110 Hz + 220 Hz + 277 Hz sines)
- Generated with ffmpeg lavfi, then encoded with official `mpcenc` 1.30.0 (`--quality 5.0`)
- Format: 44100 Hz, stereo, ~2.2 s, low amplitude with slow fade-in/out
- License: dedicated to the public domain (CC0-1.0 equivalent) by the Crystune project

## Streaming and chapter regression fixtures

`wavpack_stereo.wv`, `id3_chapters.mp3`, and `mkv_chapters_without_uids.mka` contain one
second of synthetic stereo PCM at 44100 Hz. The left sample is
`((frame % 64) - 32) * 64`, and the right sample is its negative. No recording or
personal media file is used. The MP3 and Matroska samples have chapters at 0 and
500 ms; the Matroska sample also contains a generated 16×16 PNG cover. Its chapter
and edition UID elements are replaced with equal-size EBML Void elements to test
the missing-UID compatibility patch without changing seek offsets.

- Source and regeneration: run `python core/tests/fixtures/generate.py` with Python 3
  and FFmpeg (including `libmp3lame`, FLAC, and WavPack encoders) installed.
- Used by the ordinary Rust test suite; FFmpeg is required only to regenerate them.
- License: these generated fixture files are dedicated to the public domain under
  CC0-1.0 by the Crystune project.
