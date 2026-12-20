<div align="center">

<img src="docs/crystune-icon.svg" width="88" height="88" alt="Crystune icon" />

# Crystune

**A quiet, responsive local music player under 5 MB**

[简体中文](README.md) · English

`Windows x64 Portable` · `Under 5 MB EXE` · `Zero Dependencies` · `Rust + Direct2D` · `MIT`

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

> **Source version `0.2.0`**. See [Releases](https://github.com/MitsukiJoe/Crystune/releases) for available Windows x64 builds. Crystune verifies detached signatures on updates. The EXE has no Authenticode signature, so Windows may show a SmartScreen prompt. macOS audio and UI still need testing on a physical Mac.

<p align="center">
  <img src="docs/windows-queue-en.webp" width="860" alt="Crystune playing After the Tide with a dark album backdrop, large artwork and a side queue" />
  <br />
  <sub>Cover-tinted dark backdrop · Full-bleed artwork · Side queue</sub>
</p>

---

## Highlights

### Light on disk, instant in hand

- **Single executable** — `Crystune.exe` is under 5 MB and runs without a bundled browser runtime, a full FFmpeg distribution, `VCRUNTIME`, or external codec DLLs.
- **Immediate UI feedback** — Built on Direct2D and DirectWrite with layered dirty-rect rendering; during playback, only the progress and volume regions repaint. Clicking a track, scrubbing, or toggling views responds right away.
- **Local playback** — Play local files offline without an account or a whole-disk scan. Crystune sends no music, file paths, or listening history. Windows update checks contact GitHub by default and can be turned off. Files opened from Explorer reuse the current window by default, with media keys and taskbar progress built in.

### Designed to live nicely on your desktop

<p align="center">
  <img src="docs/crystune-themes.svg" width="432" height="56" alt="Six Crystune themes: Sunset, Blue-Teal, Violet, Midnight, Emerald and Rose" />
  <br />
  <sub>Six built-in themes: Sunset (default), Blue-Teal, Violet, Midnight, Emerald, and Rose</sub>
</p>

- **Light, dark, and cover-tinted backdrops** — Pick light, dark, or follow the system. **Monochrome background** keeps the backdrop white (`#FFFFFF`) or dark gray (`#1C1C1C`) while themes still set the accent colors. **Cover backdrop** uses album colors. Enabling either turns off the other. Opening the side or bottom queue leaves the player background unchanged.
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
- **Two ways to play CUE sheets** — Play the album as one track with chapters (`Q` / `E` to jump), or enable **Settings → Playback → CUE as playlist** for separate queue entries. Contiguous tracks in the same file play straight through. Manual track changes seek within the open file.
- **Automatic GBK tag recovery** — Older MP3 files whose Chinese metadata was mislabeled as Latin-1 are automatically repaired so titles and artists display cleanly.

### Quiet details that make daily listening smoother

- **Effortless queue flow** — Opening files replaces the queue by default; use `+` to append, drag to reorder, or open the `···` menu to switch default append mode, revisit recent playlists, or export `.m3u8`.
- **Prefetch and gapless playback** — Windows prepares the next track and cover by default. Disable prefetch in **Settings → Playback**. Automatic transitions can be gapless when both files use the built-in decoders, the sample rate and channel count match, and the next track has finished preloading. For AAC-LC in M4A / MP4, Crystune also trims encoder delay and padding when valid timing information is available.
- **Natural playback controls** — Play in order, shuffle, or repeat one/all; click the time label on the right of the progress bar to toggle between remaining time and total duration; press `1`–`9` to jump to 10%–90%.

---

## Quick start

| Platform | Download | Requirements | Notes |
| --- | --- | --- | --- |
| **Windows x64** | Get `Crystune-<version>-windows-x64.zip` from [Releases](https://github.com/MitsukiJoe/Crystune/releases/latest) | Windows 10 / 11 (64-bit) | Portable ZIP, extract and run, unsigned EXE |
| **macOS 13+** | Build from source for now | Xcode + CMake + Rust | Awaiting physical Mac audio & UI check |

1. **Download & extract**: Grab `Crystune-<version>-windows-x64.zip` (and its `.zip.sha256` file), extract the archive, and run `Crystune.exe`. No Python, Rust, or FFmpeg installation is needed.
2. **Switch to English**: The interface starts in Simplified Chinese. Press `Ctrl+,` and select **常规与窗口 → 界面语言 → English**—the UI switches immediately.
3. **Drop in music**: Drag audio files, `.m3u` / `.m3u8` playlists, or `.cue` sheets into the window, or press `O` to open files and `L` to toggle the queue.

### Default file associations on Windows

Press `Ctrl+,` and open **Settings → General**. The count at the top shows how many of the 24 file types open with this copy of Crystune by default. Click the count to see which extensions are linked, which are not linked and which Windows could not verify. Viewing the list leaves your defaults unchanged.

Click **Set default file associations**. In Windows **Default apps**, choose Crystune for each audio, M3U/M3U8 playlist or CUE file type you want it to open. If Windows opens the main list, search for **Crystune** or select a file extension. The count refreshes when you return to Crystune’s settings window.

Crystune registers its location for your account only when you click the button. If you move the portable folder, launch Crystune from the new location, click the button again and review your choices in Windows.

### In-app updates on Windows

The published `0.1.0` preview needs one manual upgrade to a build with the updater. After that, click the **Crystune** logo in the top left to open **About**. Choose **Check for updates** to include previews. **Update and restart** downloads the package, verifies the publisher’s signature and checksum, replaces `Crystune.exe` and reopens the player. To use the keyboard, focus the update button with Tab and press Enter or Space.

**Settings → General** has two update options.

- **Check for updates automatically** is on by default. It contacts GitHub Releases at startup and every 24 hours while the app is running. Manual checks remain available when it is off.
- **Update automatically on exit** is off by default. Turning it on enables automatic checks and downloads stable releases in the background. Quitting installs the update and leaves the app closed. Hiding the window in the tray never installs an update. Turning off this option cancels background downloads. Turning off automatic checks disables this option too.

In-app updates require a newer version with a valid signature. If an immediate restart fails, Crystune tries to restore the previous version. Updates installed on exit keep a backup until the next successful launch. See [Updates and recovery](docs/release-notes.md#updates-and-recovery).

Extract the player to a writable local folder. No administrator rights are required. If the executable is locked or renamed, or the folder is read-only, download the full ZIP from [Releases](https://github.com/MitsukiJoe/Crystune/releases). The updater replaces only the executable and leaves documentation and other files untouched.

<details>
<summary>Verify SHA-256 checksum & SmartScreen note</summary>

Keep the ZIP and its `.zip.sha256` file together. Replace the example version with the one you downloaded and run the following in PowerShell.

```powershell
$zip = 'Crystune-0.2.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

- A checksum checks file integrity. Publisher verification requires a trusted signing key.
- The `0.1.0` preview has no update signature. A detached signature on a newer release can still leave Windows SmartScreen warnings in place. If the source is uncertain or verification fails, do not run the download.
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
