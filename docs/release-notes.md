# Crystune 0.1.0 · Windows x64 预览版

[English](#english)

这是一个**未签名**的 Windows x64 便携预览版。无需安装，解压后即可播放本地音乐。此预览版仅面向 Windows，macOS 版仍需在真实设备上验证音频输出和界面交互。

- 使用 Windows 音频会话 API（WASAPI）输出音频。可直接拖入音频文件、M3U、M3U8 或 CUE。默认按整轨播放 CUE，也可以在设置中选择按分轨加入队列。
- 修复了单声道 MP1 可能无法播放的问题。共享核心可直接解码单声道和双声道 MP1。“打开音乐”和“添加到队列”的默认筛选也包含了 MP1 和 MP2 文件。
- 播放列表支持连续追加、拖动排序和手动导出。旧队列无法完整读取时会暂停自动保存，避免覆盖原文件。此时可先手动导出当前队列。
- 支持封面取色、置顶迷你模式和系统媒体键。可查看[常用快捷键](../README.md#常用快捷键)或[音频格式与解码实现](codec-matrix.md)。

## 校验与启动

将 `Crystune-0.1.0-windows-x64.zip` 和同名的 `.zip.sha256` 文件放在一起。在下载目录用 PowerShell 运行下方命令。出现 `SHA-256 OK` 后解压整个 ZIP，运行其中的 `Crystune.exe`。如校验失败，请勿运行。校验和用于检查文件完整性，无法验证发布者身份。

```powershell
$zip = 'Crystune-0.1.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

## 本地数据与已知限制

- 设置保存在当前用户的 `HKCU\Software\Crystune`。上次的队列和最近打开的播放列表通常保存在 `%LOCALAPPDATA%\Crystune\` 下的 `last-playlist.m3u8` 和 `recent-playlists.m3u8`。这些文件可能含本机路径，提交问题报告前请先脱敏。删除程序目录不会清除这些数据。
- 每个外部播放列表最多 8 MiB，每批最多展开 50,000 首。曾关联过旧版的 Windows 可能仍在“打开方式”中显示旧长名称。
- [第三方声明](../THIRD_PARTY_NOTICES.md)提供上游源码链接。修改过的 MKV 模块源码、相关许可证和 Rust 标准库声明随包放在 `docs/third-party-sources.zip`，播放时无需解压它。

## English

**Crystune 0.1.0 is an unsigned Windows x64 preview.** It runs from an extracted folder. Audio output and UI interactions still need testing on a physical Mac.

- Play local music through WASAPI. Drop audio files, M3U, M3U8 or CUE sheets into the window. Play a CUE as one album with chapters or add each track to the queue.
- Fixed playback of mono MP1 files. The shared core decodes both mono and stereo MP1 directly. The default filter in **Open music** and **Add to queue** now includes MP1 and MP2 files.
- Append, reorder and export playlists. If the previous queue cannot be fully read, automatic saves pause to protect the original. You can still export the current queue.
- Match the player to your artwork, pin the mini player or use media keys. See [keyboard shortcuts](../README.en.md#keyboard-shortcuts) and [supported formats](../README.en.md#supported-formats).

### Verify and run

Keep `Crystune-0.1.0-windows-x64.zip` and its `.zip.sha256` file together. Run the [PowerShell commands](#校验与启动) in the download directory. Continue only if they print `SHA-256 OK`. Extract the entire ZIP and run `Crystune.exe`. The checksum verifies file integrity. It cannot authenticate the publisher.

### Local data and known limitations

- Settings use `HKCU\Software\Crystune`. The last queue and recent playlists normally use `last-playlist.m3u8` and `recent-playlists.m3u8` under `%LOCALAPPDATA%\Crystune\`. Remove private paths before sharing these files. Deleting the application folder leaves this data in place.
- External playlists are limited to 8 MiB per file and 50,000 expanded tracks per batch. Windows may retain an older, longer name in **Open with** after an upgrade.
- [Third-party notices](../THIRD_PARTY_NOTICES.md) link to upstream sources. The package includes the patched MKV source, licenses and Rust standard library notices in `docs/third-party-sources.zip`. Playback does not require extracting that archive.
