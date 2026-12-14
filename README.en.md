<div align="center">

<img src="docs/crystune-icon.svg" width="88" height="88" alt="Crystune icon" />

# Crystune

**A quiet, responsive local music player under 4 MB**

[简体中文](README.md) · English

`Windows x64 Portable` · `Under 4 MB EXE` · `Zero Dependencies` · `Rust + Direct2D` · `MIT`

<p>
  <a href="https://github.com/MitsukiJoe/Crystune/releases/latest">
    <img src="docs/download-en.svg" width="196" height="44" alt="Download Latest" />
  </a>
</p>

[Why Crystune](#why-crystune) · [Highlights](#highlights) · [Quick start](#quick-start) · [Shortcuts](#keyboard-shortcuts) · [Audio formats](#supported-formats) · [FAQ](#faq) · [Build from source](#build-from-source)

</div>

---

## Why Crystune

Growing up, I loved a tiny local music player called [**AirPlay3**](https://www.iplaysoft.com/airplay.html). Two things made it unforgettable: it was genuinely portable—small enough to live quietly in any folder—and it launched almost instantaneously. Much like [**mpv**](https://github.com/mpv-player/mpv), you could double-click any track, hear it play right away, and close it when you were done without a second thought.

On modern high-DPI displays, though, that old favorite becomes far too tiny to use comfortably at 4K 200% scaling. Looking around, most players today still feel heavier than I wanted: setting aside browser-based streaming apps, even great native players tend to be built around full music libraries and take a noticeable moment to open, losing that effortless open-and-close feel. So I decided to build one for myself—crisp on high-DPI screens, light on disk, and fast enough to feel natural every single time.

> **Current status**: `0.1.0` is an **unsigned** Windows x64 portable preview—extract the ZIP and run `Crystune.exe` (Windows SmartScreen may prompt on first launch). The macOS SwiftUI + Core Audio source is included and still needs audio and UI verification on a physical Mac.

<p align="center">
  <img src="docs/windows-queue-en.webp" width="860" alt="Crystune playing After the Tide with a dark album backdrop, large artwork and a side queue" />
  <br />
  <sub>Cover-tinted dark backdrop · Full-bleed artwork · Side queue</sub>
</p>

---

## Highlights

### Light on disk, instant in hand

- **Single-file lightweight** — `Crystune.exe` is under 4 MB (~2.2 MB as a portable ZIP with docs and license sources). No bundled browser runtime, no full FFmpeg distribution, and no `VCRUNTIME` or external codec DLLs required.
- **Immediate UI feedback** — Built on Direct2D and DirectWrite with layered dirty-rect rendering; during playback, only the progress and volume regions repaint. Clicking a track, scrubbing, or toggling views responds right away.
- **Offline and unintrusive** — No accounts, no telemetry, and no forced whole-disk indexing. Launching files from Explorer reuses the open window by default, with system media keys and taskbar progress built in.

### Designed to live nicely on your desktop

<p align="center">
  <img src="docs/crystune-themes.svg" width="432" height="56" alt="Six Crystune themes: Sunset, Blue-Teal, Violet, Midnight, Emerald and Rose" />
  <br />
  <sub>Six built-in themes: Sunset (default), Blue-Teal, Violet, Midnight, Emerald, and Rose</sub>
</p>

- **Light, dark, and cover-tinted backdrops** — Pick Cream light, Warm dark, or follow your system theme. Enable **Cover backdrop** to tint the window softly from your album artwork.
- **Flexible artwork & queue layouts** — Choose compact card art or full-bleed square cover art, and place the queue below or on the right. When a file lacks embedded art, Crystune checks the same folder for `cover.jpg` or `Image0001.jpg` (`cover` preferred; PNG, GIF, and BMP also supported).
- **Pinned mini mode with edge snap** — Press `Shift+M` to shrink into a compact strip, click the pin to keep it on top, and scrub directly along the bottom edge. Windows gently snap to screen edges by default (toggle **Screen edge snap** in **Settings → General**).

<table width="100%">
  <tr>
    <td align="center" width="54%">
      <img src="docs/windows-player-en.webp" alt="The light player with the Sunset theme and compact artwork" />
      <br />
      <sub>Sunset light window · Compact card layout</sub>
    </td>
    <td align="center" width="46%">
      <img src="docs/windows-mini.webp" alt="Pinned mini player with artwork, track details, controls and a slim progress bar" />
      <br />
      <sub>Pinned mini player · Slim progress edge</sub>
    </td>
  </tr>
</table>

### Built for lossless collections & classic CUE albums

- **Everyday and archival formats out of the box** — Alongside MP3, FLAC, AAC-LC, Opus, Vorbis, ALAC, and WAV, Crystune decodes **Monkey’s Audio (APE), True Audio (TTA1), WavPack, Musepack (SV7 / SV8), MP1 / MP2**, and tracks inside MKV / MKA / WebM containers, with Media Foundation fallback on Windows for WMA.
- **Two ways to play CUE sheets** — Plays an album as one continuous track with chapters (`Q` / `E` to jump) by default, or enable **Settings → Playback → CUE as playlist** to split every track into its own queue entry—seeking cleanly within the same file without reopening the decoder.
- **Automatic GBK tag recovery** — Older MP3 files whose Chinese metadata was mislabeled as Latin-1 are automatically repaired so titles and artists display cleanly.

### Quiet details that make daily listening smoother

- **Effortless queue flow** — Opening files replaces the queue by default; use `+` to append, drag to reorder, or open the `···` menu to switch default append mode, revisit recent playlists, or export `.m3u8`.
- **Next-track prefetch** — On by default, pre-warming the upcoming track’s audio and cover art near the end of the current song.
- **Natural playback controls** — Play in order, shuffle, or repeat one/all; click the time label on the right of the progress bar to toggle between remaining time and total duration; press `1`–`9` to jump to 10%–90%.

---

## Quick start

| Platform | Download | Requirements | Notes |
| --- | --- | --- | --- |
| **Windows x64** | Get `Crystune-0.1.0-windows-x64.zip` from [Releases](https://github.com/MitsukiJoe/Crystune/releases/latest) | Windows 10 / 11 (64-bit) | Portable ZIP, extract and run, unsigned |
| **macOS 13+** | Build from source for now | Xcode + CMake + Rust | Awaiting physical Mac audio & UI check |

1. **Download & extract**: Grab `Crystune-0.1.0-windows-x64.zip` (and its `.zip.sha256` file), extract the archive, and run `Crystune.exe`. No Python, Rust, or FFmpeg installation is needed.
2. **Switch to English**: The interface starts in Simplified Chinese. Press `Ctrl+,` and select **常规与窗口 → 界面语言 → English**—the UI switches immediately.
3. **Drop in music**: Drag audio files, `.m3u` / `.m3u8` playlists, or `.cue` sheets into the window, or press `O` to open files and `L` to toggle the queue.

<details>
<summary>Verify SHA-256 checksum & SmartScreen note</summary>

Keep `Crystune-0.1.0-windows-x64.zip` and its `.zip.sha256` file in the same folder and run this in PowerShell:

```powershell
$zip = 'Crystune-0.1.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

- Checksums verify file integrity only; they do not authenticate a publisher certificate.
- Because `0.1.0` is an unsigned preview, Windows SmartScreen may warn on first launch. Once you have verified the download from Releases and its SHA-256, choose **More info → Run anyway**.
- See [Verify and run](docs/release-notes.md#verify-and-run) for details.

</details>

---

## Keyboard shortcuts

These are the defaults for the Windows main window. Playback bindings can be customized or reset in **Settings → Hotkeys**.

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

---

## Supported formats

- **Lossless audio**: FLAC, ALAC, TTA1 (16–24 bits), Monkey’s Audio (APE, file version 3950+), WavPack (mono or stereo lossless PCM).
- **Lossy audio**: MP1, MP2, MP3, AAC-LC, Opus, Vorbis, Musepack (SV7 / SV8).
- **Waveform audio**: PCM in WAV, AIFF, and CAF, plus IMA ADPCM and MS ADPCM in WAV.
- **Containers & streams**: Supported tracks in ADTS, M4A, MP4, Ogg, WebM, MKA, and MKV; Windows can also play WMA audio in WMA or ASF files via system codecs.
- **Playlists & cue sheets**: M3U, M3U8, and CUE.

> Extensions alone do not identify the codec—for instance, `.m4a` can hold AAC-LC or ALAC. HE-AAC playback depends on the file and available Windows codecs. TAK, DSD, hybrid or lossy WavPack, and `.wvc` correction files are not supported. See the [format and decoder reference (Chinese)](docs/codec-matrix.md) for full details.

---

## FAQ

**Q: Clicking the close button keeps the music playing—how do I actually quit?**  
**A:** Closing the window hides Crystune to the system tray by default. Press `Ctrl+Q` in the main window or right-click the tray icon and choose **Exit**. To make closing quit directly, go to **Settings → General → Close button → Quit app**.

**Q: How do I change the UI from Chinese to English?**  
**A:** Press `Ctrl+,` and choose **常规与窗口 → 界面语言 → English**.

**Q: My tracks don’t have embedded cover art. Will folder images work?**  
**A:** Yes. Place `cover.jpg` or `Image0001.jpg` next to the audio files—Crystune prefers `cover` and also supports PNG, GIF, and BMP images.

**Q: If I delete the extracted folder, do I lose my settings and queue?**  
**A:** No. Settings live in `HKCU\Software\Crystune`, and the last queue plus recent playlists live under `%LOCALAPPDATA%\Crystune\`. See [local data and known limitations](docs/release-notes.md#local-data-and-known-limitations).

**Q: How should I report a playback issue or bug?**  
**A:** Click **Crystune** at the top left of the main window to open **About** and check the version. Include your Windows version, file format, steps to reproduce, and any error message—and please strip usernames or private paths from screenshots, playlists, or CUE files before sharing.

---

<a id="build-from-source"></a>

## How it works & build from source

- **Decoding core**: `crystune-core` in Rust wires up selected Symphonia modules, libopus, and native decoders, outputting interleaved 32-bit float PCM across a small C ABI with no heavy runtime attached.
- **Windows**: C++20 with Direct2D, DirectWrite, and WIC, falling back to Media Foundation when needed, playing through WASAPI shared mode.
- **macOS**: SwiftUI + Core Audio (macOS 13+), where a decode thread feeds a ring buffer read by the audio callback.

<details>
<summary>Show Windows / macOS build, packaging, and core test commands</summary>

Both platforms require **stable Rust**; running the packaging scripts also requires **Python 3.9+** (standard library only).

### Windows x64

Requires CMake 3.21+, Visual Studio 2022 C++ Build Tools, and the Windows SDK. From the repository root in PowerShell:

```powershell
# Build and run Rust + CTest suites
./scripts/build-windows.ps1

# Build, test, and package artifacts into dist/
./scripts/package-windows.ps1
```

Run the built player from `build/windows/Release/crystune.exe`.

### macOS 13+

Requires CMake 3.28+ and full Xcode. From the repository root on a Mac:

```bash
# Build and run tests
bash scripts/build-macos.sh

# Build, test, and package artifacts into dist/
bash scripts/package-macos.sh
```

Builds `build/macos/Release/Crystune.app` for the host Mac’s architecture. Both packaging scripts retain an unpacked folder, ZIP, and `.sha256` in `dist/`; see [packaging and dependency checks (Chinese)](docs/packaging.md).

### Decoder tests

```bash
cargo test --workspace --locked
cargo test -p crystune-core --test mp1 --locked
cargo test -p crystune-core ffmpeg_ --locked -- --ignored --nocapture
```

- The second command tests MP1 decoding with generated samples and needs no external fixtures.
- The third requires FFmpeg to run the reference format matrix and artwork roundtrip checks.
- To test a local APE file, set `CRYSTUNE_APE_FIXTURE` to the file path and run `cargo test -p crystune-core external_ape_fixture --locked -- --ignored`.

</details>

---

## License and credits

Crystune’s own code is licensed under the [MIT License](LICENSE). Built with gratitude to Symphonia, libopus, Musepack, Fluent System Icons, and the rest of the open-source ecosystem. See [Third-party notices](THIRD_PARTY_NOTICES.md) for component versions, licenses, and source links; `docs/third-party-sources.zip` in each release archive bundles the patched MKV module, Musepack’s `minimax.h`, applicable licenses, and Rust standard library notices.
