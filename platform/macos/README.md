# macOS frontend

`NativeAudioPlayer.mm` implements the complete CoreAudio path:

1. Open the shared Rust decoder.
2. Configure DefaultOutput AudioUnit for interleaved Float32 PCM.
3. Decode on a producer thread into a half-second SPSC ring.
4. Let the real-time callback perform lock-free copies and underrun zero-fill only.
5. Stop the AudioUnit callback before joining the producer and releasing memory.

SwiftUI calls the bridge through `Crystune-Bridging-Header.h`. The frontend supports multi-file import and drag-and-drop, previous/next, pause/resume, seek, volume, repeat, automatic playlist advance, and a native material-based glass shell.

The controller serializes opening, stopping, seeking, and destruction on a background queue. The main actor applies control feedback immediately and consumes immutable snapshots; request IDs reject obsolete opens and results. Pause intent and volume are atomic, and security-scoped URLs remain alive until their decoder has stopped.

UI text uses **PingFang SC** (`PingFangSC-Regular` / `Medium` / `Semibold`) alongside SF Symbols for icons, refreshing fonts on language switches. Do not use `.system(..., design: .rounded)` for Chinese body/title text.

When the last track ends the worker releases its decoder and file access. Seeking back starts a new request, reacquires access to the same URL and positions the decoder before the AudioUnit starts. Subsequent seeks while reopening share the active request. Stopped or failed sessions disable seeking.

From the repository root on macOS, run `bash scripts/build-macos.sh`. It builds the Rust core for the host architecture, generates the Xcode project with CMake, produces `build/macos/Release/Crystune.app`, and runs CTest. The native control test uses a delayed decoder and checks cancellation and initial seek failures. The Swift test exercises responsiveness, stale results, and seeking after playback ends. Both tests run without a device. Real CoreAudio output and UI behavior still require a Mac playback check.

Run `bash scripts/package-macos.sh` to build and test before creating an unsigned local directory, ZIP, and SHA-256 file. The packaging check extracts the archive and verifies the executable mode and file contents. See [packaging](../../docs/packaging.md).
