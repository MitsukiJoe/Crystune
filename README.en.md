# Crystune

[简体中文](README.md) · English · [Quick start](#quick-start) · [Shortcuts](#keyboard-shortcuts) · [Audio formats](#supported-formats) · [Build from source](#build-from-source)

Crystune is a lightweight player for local music. Drop in a few songs, or open an album’s CUE sheet to jump between chapters or queue individual tracks.

**0.1.0 preview · Windows x64** · Extract the ZIP to run this unsigned build. Audio output and UI interactions still need testing on a physical Mac.

![Crystune playing After the Tide with a dark album backdrop, large artwork and a side queue](docs/windows-queue-en.webp)

## Quick start

1. Download `Crystune-0.1.0-windows-x64.zip` and its matching `.zip.sha256` file from the project’s **Releases** section. If no suitable build is available, you can [build from source](#build-from-source).
2. [Verify the SHA-256 checksum](docs/release-notes.md#verify-and-run), extract the entire ZIP and run `Crystune.exe`. Playback requires no Python, Rust or FFmpeg installation.
3. Drop music, a playlist or a CUE sheet onto the window. Press `O` to open files and `L` to show the queue.

**Switch to English** · The interface starts in Simplified Chinese. Press `Ctrl+,` and select **常规与窗口 → 界面语言 → English**. The change takes effect immediately.

**Close or quit** · Closing the window hides the player in the system tray and keeps music playing by default. To quit, press `Ctrl+Q` in the main window or right-click the tray icon and choose **Exit**. To change the default, select **Settings → General → Close button → Quit app**.

Settings, the last queue and recent playlist paths are stored in your Windows user account. Deleting the program folder leaves them in place. See [local data and known limitations](docs/release-notes.md#local-data-and-known-limitations).

## Playback and queue

- **Arrange the queue.** Opening files replaces the queue by default. Use `+` to append tracks and drag to reorder them. The `···` menu lets you switch to append mode, reopen recent playlists or export an M3U8 file.
- **Listen to a whole album.** CUE tracks appear as chapters by default. Use `Q` and `E` to move between them. Enable **Settings → Playback → CUE as playlist** to reorder or repeat individual tracks. Keep the audio files referenced by the CUE sheet.
- **Control playback.** Play in order, shuffle or repeat a track or the queue. Next-track prefetch is on by default. Click the time on the right of the progress bar to switch between time remaining and total duration.
- **Play in the background.** Use system media keys and follow progress on the taskbar. Opening files from Explorer reuses the current window by default and respects your replace or append setting.

### Appearance and mini mode

![The light player with the Sunset theme and compact artwork](docs/windows-player-en.webp)

Choose from six themes in **Settings → Appearance**. The default Sunset theme follows the system’s light or dark mode. Enable **Cover backdrop** to adapt the window to the album artwork. Choose small or large artwork and place the queue below the player or on its right.

For tracks without embedded art, place `cover.jpg` or `Image0001.jpg` in the same folder as the audio files. Crystune looks for `cover` first and also accepts PNG, GIF and BMP images.

Press `Shift+M` to toggle mini mode. Click the pin to keep the player on top, or click the slim progress bar along the bottom to seek. The window snaps to screen edges by default. You can turn off **Screen edge snap** in **Settings → General**.

![Pinned mini player with artwork, track details, controls and a slim progress bar](docs/windows-mini.webp)

## Keyboard shortcuts

These are the defaults for the Windows main window. Customize playback shortcuts or restore the defaults in **Settings → Hotkeys**.

| Action | Keys |
| --- | --- |
| Open files / Toggle queue | `O` / `L` |
| Play or pause / Mute | `Space` / `M` |
| Previous / Next track | `Page Up` / `Page Down` |
| Previous / Next chapter | `Q` / `E` |
| Seek backward / Forward (5 seconds by default) | `←` / `→` |
| Volume down / Up | `↓` / `↑` |
| Jump to 10%–90% of the track | `1`–`9` |
| Toggle shuffle / Cycle repeat modes | `F` / `R` |
| Toggle mini mode / Hide to tray | `Shift+M` / `Ctrl+M` |
| Open settings / Quit | `Ctrl+,` / `Ctrl+Q` |

## Supported formats

- **Lossy audio** · MP1, MP2, MP3, AAC-LC, Opus, Vorbis and Musepack (SV7 / SV8).
- **Lossless audio** · FLAC, ALAC, TTA1, Monkey’s Audio (APE) and WavPack (mono or stereo lossless PCM).
- **Waveform audio** · PCM in WAV, AIFF and CAF, plus IMA ADPCM and MS ADPCM in WAV.
- **Containers and streams** · Supported tracks in ADTS, M4A, MP4, Ogg, WebM, MKA and MKV. Windows can also play WMA audio in WMA or ASF files using system codecs.
- **Playlists and cue sheets** · M3U, M3U8 and CUE.

The extension alone does not identify the codec. For example, an `.m4a` file may contain AAC-LC or ALAC. APE requires file version 3950 or later. TTA1 supports 16–24 bits. HE-AAC playback depends on the file and available Windows codecs. TAK, DSD, hybrid and lossy WavPack, and `.wvc` correction files are unsupported. See the [format and decoder reference (Chinese)](docs/codec-matrix.md) for extensions, channel counts and bit rate limits.

**Reporting playback issues** · Click **Crystune** at the top of the main window to find the version in **About**. Include your Windows version, the file format, steps to reproduce the issue and any error message. Remove usernames and private paths from screenshots, playlists and CUE sheets before sharing them.

## How it works

The Rust core uses selected Symphonia modules and decodes Opus with libopus. It outputs interleaved 32-bit floating-point PCM through a C interface. The player ships without a browser runtime or a full FFmpeg distribution.

On Windows, Direct2D and DirectWrite redraw only the affected areas during progress and volume changes. If the shared core cannot open a file or the first decode fails, Crystune tries Media Foundation. Audio plays through WASAPI shared mode.

The macOS source targets macOS 13 or later and uses SwiftUI and Core Audio. A decoding thread fills a ring buffer that the audio callback reads.

## Build from source

Run the commands below from the repository root with stable Rust. Packaging also requires Python 3.9 or later and uses only its standard library.

### Windows x64

Install CMake 3.21+, Visual Studio 2022 C++ Build Tools and the Windows SDK. Run either command in PowerShell.

- Build and test with `./scripts/build-windows.ps1`
- Build, test and package with `./scripts/package-windows.ps1`

Run the built player from `build/windows/Release/crystune.exe`.

### macOS 13+

Install CMake 3.28+ and the full Xcode application. On a Mac, run either command.

- Build and test with `bash scripts/build-macos.sh`
- Build, test and package with `bash scripts/package-macos.sh`

The script builds `build/macos/Release/Crystune.app` for the current Mac’s architecture.

Both packaging scripts leave an unpacked directory, ZIP and SHA-256 file in `dist/`. See [packaging and dependency checks (Chinese)](docs/packaging.md).

### Decoder tests

```bash
cargo test --workspace --locked
cargo test -p crystune-core --test mp1 --locked
cargo test -p crystune-core ffmpeg_ --locked -- --ignored --nocapture
```

The second command runs just the MP1 tests with generated samples. The third requires FFmpeg. To test APE, set `CRYSTUNE_APE_FIXTURE` to a local APE file and run `cargo test -p crystune-core external_ape_fixture --locked -- --ignored`.

## License and credits

Crystune’s own code uses the [MIT License](LICENSE). Thanks to Symphonia, libopus, Musepack, Fluent System Icons and other open source projects. [Third-party notices](THIRD_PARTY_NOTICES.md) list versions, license terms and source links. The bundled `docs/third-party-sources.zip` includes the patched MKV module, Musepack’s `minimax.h`, their licenses and Rust standard library notices.
