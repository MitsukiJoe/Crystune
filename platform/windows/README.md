# Windows frontend

`WasapiPlayer` is the complete event-driven playback worker. It opens the Rust decoder on its own MMCSS/COM thread, preflights the first decoded frames, falls back to Media Foundation when the shared core cannot open or initially decode a file, pre-fills the device buffer, renders Float32 PCM through WASAPI shared mode, drains the final buffer at EOF, and exposes stopped/playing/ended/error state.

The audio worker starts output before copying artwork and chapters from a newly opened decoder. A background Windows Property System request can fill missing local tags. It checks the session and track revision before publishing results. Network paths and remote drives skip Shell handlers.

Playlist and shortcut expansion (`.m3u`, `.m3u8`, `.cue`, `.lnk`) runs on a background thread and returns results through a shared mailbox. Nested `.m3u` / `.m3u8` entries inside an imported playlist are expanded in place (capped at 2 layers). `.cue` defaults to one audio track with chapter markers from the sheet; enable **CUE as playlist** to expand CUE into queue items instead (and hide the chapter strip for those virtual tracks). The queue menu (`···` → **Recent playlists**) lists recently opened top-level `.m3u` / `.m3u8` playlist paths (stored in `%LocalAppData%\Crystune\recent-playlists.m3u8`); choosing one re-expands that playlist. Session queue restore still uses `last-playlist.m3u8` separately.

**Continuous playback.** With prefetch enabled (the default), the next file starts loading at 90% of the current duration or with 1.5 seconds left, whichever comes first. Local PCM is capped at two seconds or 2 MiB, and network PCM at ten seconds or 8 MiB, whichever is smaller. The decoder continues from the end of that block. Its storage is released when consumed or discarded. Cover decoding runs independently.

For whole tracks decoded by the shared core with matching sample rate and channel count, the worker fills the remaining space in the last WASAPI buffer with the beginning of the next track. The same audio client keeps running. Padding determines when to publish the new position and metadata. Queue edits can withdraw the successor until that boundary. Repeat-one, a pending reshuffle, disabled or late prefetch, Media Foundation fallback, and incompatible formats use the ordinary track switch.

**CUE as playlist.** Adjacent ranges of the same file play through without a seek, including when prefetch is disabled. Manual changes and non-contiguous ranges seek in the open file. The last virtual track stops at its end when there is no successor.

**Folder artwork.** If embedded art is missing, the UI looks for `cover` and then `Image0001` in the same folder (case-insensitive, in JPG, PNG, GIF, BMP order). `Image0001` uses a vertically centered, right-aligned crop.

Playback workers own separate shared sessions, including cancellation and control events. Stopping or destroying the player cancels a session without waiting for file I/O; old sessions cannot publish into a newer one. Prefetch tasks likewise retain their own shared cache and record failed attempts until their target is invalidated.

Folder covers, shortcut resolution, and recent-playlist checks run in background tasks. Results arrive through shared mailboxes consumed by the UI timer; closed or superseded requests cannot update the UI.

## Queue and playback reliability

- Each external playlist file is limited to 8 MiB and each import expands at most 50,000 items. Appends run in submission order. A replacement cancels earlier pending batches.
- When launching in append mode, the player restores the session before adding the startup files and playing the first new entry. An export writes a separate snapshot in the background, including for network destinations.
- Session restore reads the saved queue directly, preserving all batches. New snapshots include an item count and complete lines. A failed or superseded load leaves the live queue intact. The idle writer flushes a sibling file before replacing the previous snapshot, retains unsaved edits, and retries after failures.
- A missing session file starts an empty queue. An unreadable or incomplete session pauses automatic writes until a successful restore or an explicit queue replacement. Appending or quitting cannot overwrite that file.
- Automatic skipping tries at most one pass through the current order of local files. Device failures, UNC paths and repeat-one do not trigger automatic skips. New user playback requests reset the failure count.
- Seek requests publish their sequence and target together. The worker completes a request after updating the audio buffer and position. Same-file CUE changes refresh the title immediately and update system media metadata on the next UI tick.
- Embedded artwork stays in immutable shared storage across metadata snapshots and background jobs. A matching prefetched cover survives the final metadata notification.

Regression checks use `TestChecks.h` and remain active in Release builds. `player_lifetime` exercises delayed opens, replacement, seek interleavings, and destruction. `release_checks_reject_failure` verifies that a failed check exits unsuccessfully. `bounded_preload` checks memory limits without an output device. The five device tests use CTest skip code 77 when no default output is available. They cover silent playback, delayed Shell tags, exact samples across track boundaries, controls during a pending transition, and CUE playback with cover reuse.

## Windows default file associations

**Settings → General** checks the effective handler for each extension in `DefaultPlayer.h` using [AssocQueryStringW](https://learn.microsoft.com/en-us/windows/win32/api/shlwapi/nf-shlwapi-assocquerystringw) with `ASSOCSTR_EXECUTABLE`. The full path distinguishes portable copies and also recognizes selections made through **Open with**. The background query retains only a state per extension. An unassigned type counts as unlinked, and an inconclusive query appears separately. Returning to the settings window refreshes the list.

**Set default file associations** registers the current executable under the current user's `Software\RegisteredApplications`, `Software\Crystune\Capabilities` and Crystune-specific file classes. Registration runs only on request. The app leaves existing extension defaults, `UserChoice` and the shared `Applications` entries alone. After a portable folder move, repeat the action from its new location.

Windows handles the final choice. The player opens [Default apps](https://learn.microsoft.com/en-us/windows/apps/develop/launch/launch-default-apps-settings) with the per-user name `Crystune` and falls back to the main page if the app-specific URI fails. The list includes audio, M3U/M3U8 and CUE. The Open dialog also accepts shortcuts, MP4, MKV, WebM, ASF and the ambiguous MPP extension. Crystune leaves these out of the default music player list.

The `default_player` test checks registration in a private registry hive and exercises Shell lookups. The `ui_layout_and_backdrop` test covers localized status, disclosure, refresh and stale results. Neither test changes desktop defaults.

## Portable updates

Click the wordmark to open About. The Windows frontend checks the public GitHub Releases API on launch and every 24 hours unless disabled. Manual checks include previews. The separate opt-in to install stable updates on quit also enables automatic checks. Closing to the tray and cancelling an export warning leave the running player unchanged.

Only clicks and explicit keyboard activation of the focused action can request a restart. Tab and Shift+Tab move focus between the update action and the Releases link. A status change clears focus from the update button. Space and Enter never start a download just because About is open.

The network worker uses asynchronous WinHTTP with HTTPS, bounded reads and one GitHub asset redirect. It sends the app version in the user agent. Cancelling a background operation wakes the worker so it can close its request. The UI discards late results and waits for cancellation to finish before scheduling another transfer. Playback remains independent.

The updater verifies the ZIP against GitHub’s asset digest, `.zip.sha256` and the detached `.zip.sig` using an embedded P-256 public key. The [signed fields](../../docs/packaging.md#windows-更新签名) bind the repository, platform, channel, version, filename, exact byte count and SHA-256. The Windows-only Rust reader then extracts just the expected executable in memory. The installer checks both versions and the original file identity, writes a sibling, calls `ReplaceFileW` and compares the installed bytes before launch.

Each replacement creates a unique `Crystune.exe.{GUID}.previous` backup and a user-protected `Crystune.exe.update` receipt containing the original and replacement file identities. For an immediate restart, the child acknowledges its first successful frame through a process-specific event. An early exit or a 15-second readiness timeout triggers recovery. If restoration is blocked, Crystune keeps the backup and reports the recovery path. Updates applied on exit keep the backup until the next successful start. Startup only removes an owned backup with a matching receipt and file identities. It never adopts or deletes `Crystune.exe.previous`.

If the GitHub API reports a rate limit, the player respects the reset time and checks the official latest-release redirect. A manual check can additionally consult the repository’s Atom feed. Feed-only versions always require manual confirmation. Both paths enforce the same signature and digest checks.

`portable_update` runs offline, including process failure, live self-replacement and rollback. From the repository root, run `build/windows/Release/crystune_update_test.exe --online` to verify an eligible release without installing it, or use `--public-feed` to exercise the fallback. To verify a local set of ZIP, checksum and signature files, pass `--verify-package <version> <stable|preview> <folder>` instead.

## UI rendering model

The main backdrop uses the player rectangle for its gradient, glows and clip. The side and bottom queues have their own fill. Monochrome mode uses `#FFFFFF` or `#1C1C1C` and suppresses cover tinting. Segmented labels and transport glyphs use cached DirectWrite ink bounds for centering at each DPI.

The main window and Settings/About popups render with **Direct2D + DirectWrite + WIC** (GDI+ has been removed). Window chrome uses native Windows 11 DWM framing (`WS_POPUP | WS_THICKFRAME | WS_SYSMENU`, plus `WS_MINIMIZEBOX` on Main — never add `WS_CAPTION`, or `DefWindowProcW` will bypass `WM_NCPAINT`/`WM_NCCALCSIZE` and draw a legacy Windows 7 Basic titlebar on `WM_SETTEXT`/`WM_SETICON`; non-client area is stripped via `WM_NCCALCSIZE -> 0` and resize is locked via `WM_NCHITTEST -> HTCLIENT`, paired with `DWMWA_NCRENDERING_POLICY = DWMNCRP_ENABLED`, `DWMWCP_ROUND` `2`, `DWMWA_COLOR_DEFAULT`, and `DwmExtendFrameIntoClientArea` `{0,0,0,1}`) so system drop shadows and corner rounding match Windows 11 natively. Layout geometry is centralized in `computeUiLayout(...)` across Small/Card (`520×320`, Side Queue `820×320`, flat split-pane Bottom Queue `520×544`), Large (`320×320` square `cover`-cropped artwork: `700×320` with symmetric transport flanks and dead-centered play button, Side Queue `1000×320`, flat Bottom Queue `700×544`), and Mini Mode (`520×112`). Opening or closing the Side Queue never shifts main-pane controls (`queue`, `open`, `settings`, `miniMode`, `topDivider`, `minimize`, and `close` stay fixed inside `mainArea`); Side Queue headers only host Queue title, count, `+`, and `···`. Top bar places Queue before Open; transport places Repeat before Shuffle; Cover style defaults to Small/Card, Queue position defaults to Bottom (listed before Side in Settings), and Appearance defaults to `ThemeMode::System` (responding live to `WM_SETTINGCHANGE`); shadowed controls omit redundant 1px borders. Chrome is a single flat shell — do not nest redundant full-window glass containers. The Direct2D device, render targets, WIC Fant downscaling + aspect-preserving blurred backdrop luma analyzer (`decodeCoverFromMemory`, `computeBackdropLumaAndBlur`), cached text formats, and drawing helpers live in `UiPaint.h` / `UiPaint.cpp`. Drawing uses the three-layer dirty-rect pipeline backed by cached bitmap render targets and unified **300ms** `AnimChannel` transitions (`kAnimDurationMs`):

1. **Shell layer** (`shellRt`) — solid/gradient base or aspect-preserved blurred cover backdrop + contrast scrim strictly clipped to `layout.backdropArea` (`520×320` Small, `380×320` right pane in Large), radial glows, and queue divider / flat split queue surface. Rebuilt only on theme/palette animation ticks, cover-backdrop, cover-style, DPI, size, or queue toggle changes (`device.shellValid`).
2. **Scene layer** (`sceneRt`) — the shell bitmap blitted in, plus chrome (borderless shadowed buttons, artwork, queue panel/rows/hover actions, tooltips/titles). Rebuilt on control or queue-row hover/animation ticks, playlist, metadata, queue-info mode, or language changes (`device.sceneValid`).
3. **Overlay** — progress bar/thumb glow, mini-mode time label (clickable remaining/total toggle), hover-expanding chapter segment strip (quiet 4px height at rest; smoothly expands with chapter name pill when hovering anywhere across `chapterHoverZone` covering chapters, progress bar, and time labels), 3px chapter markers, and volume slider drawn on `hwndRt` after blitting the cached scene bitmap. Playback ticks, chapter/progress/volume hover/drag, and on-demand overlay-only `kAnimTimer` steps invalidate only the logical overlay dirty rects (`progressDirtyRect`, `timeDirtyRect`, `volumeDirtyRect`), keeping overlays per-primitive anti-aliased (`D2D1_ANTIALIAS_MODE_PER_PRIMITIVE`) so progress/volume ticks do not shimmer or rebuild the scene; `kAnimTimer` and `kSettingsAnimTimer` kill themselves immediately once all active channels settle.

Hard rules:

- Font & locale conventions: Simplified Chinese UI uses **Microsoft YaHei** (falling back to **Microsoft YaHei UI**, then **Segoe UI**) with DirectWrite locale `zh-cn`; English UI uses **Segoe UI Variable Text / Display** (falling back to **Segoe UI**) with locale `en-us`. Rebuild text format caches when language or DPI changes; keep glyph buttons on **Segoe Fluent Icons / Segoe MDL2 Assets** at runtime.
- Never register `CS_DBLCLKS` on main/settings window classes (double-click coalescing drops rapid single-click events); keep primary clicks immediate and drag-reorder separated past movement threshold.
- Never call `RedrawWindow(... RDW_ERASE ...)` on resize; keep `WM_NCLBUTTONDBLCLK` disabled on frameless windows.
- Never full-repaint the window on a progress/volume tick; never rebuild Scene for progress/volume-only hover.
- User-driven actions (play/pause, queue toggle, track change) must paint immediately (`invalidateUi(..., true)` → `UpdateWindow`). Do not `UpdateWindow` on hover moves.
- Pause state is updated optimistically on the UI thread (`wantPaused()` is the source of truth); audio applies asynchronously.
- Queue: press-to-play; drag reorder only after a movement threshold; do not write the playlist file while dragging.
- Playlist/settings persistence is dirty-flagged on the interaction path and flushed on release, idle timer, or shutdown — not on every click.
- Cache DirectWrite `IDWriteTextFormat` objects for the main window (`TextFormats`) and settings window (`SettingsTextFormats`); never create text formats inside the hot paint path. Decode cover art off the paint/UI thread into CPU pixel buffers and upload cached `ID2D1Bitmap` textures cleanly.
- Create hwnd render targets with `D2D1_PRESENT_OPTIONS_IMMEDIATELY` (and `RETAIN_CONTENTS`). Force render-target DPI to 96; app layout applies `ScaleTransform(dpi/96)` so scaling is not doubled. Keep separate `ID2D1HwndRenderTarget` instances for Settings and About popups.
- On `D2DERR_RECREATE_TARGET`, release all targets, reset the cover bitmap, invalidate every layer, and repaint.
- Keep SMTC display updates on track/state changes; timeline/taskbar chrome at a low rate.
- `WasapiPlayer`: track changes must not call `ResetEvent(stop)` on the UI thread against an old worker session, and `seekPending()` suppresses stale position checks until the audio worker completes the seek.
- Prefer extending the layer/dirty-rect model over adding another whole-frame effect. Do not reintroduce a second (GDI/GDI+) immediate-mode stack alongside Direct2D.

The process is Per-Monitor-V2 DPI aware. Main and Settings windows handle `WM_MOVING` to snap draggable bounds within 10 logical px (`kEdgeSnapLogicalPx = 10`, scaled per monitor via `GetDpiForMonitor`) against every connected display's usable `rcWork` when **Screen edge snap** (`EdgeSnap`, default enabled) is active, tracking unsnapped drag origin across `WM_ENTERSIZEMOVE` / `WM_EXITSIZEMOVE` / `WM_DPICHANGED` so snapped windows detach cleanly past 10px, and requiring strict orthogonal overlap `> snapPx` so stacked-monitor seams never trigger phantom snaps across non-overlapping displays.

Build through `CMakeLists.txt` after producing `crystune_core.lib`.
