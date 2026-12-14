# Crystune 0.1.0 · Windows x64 预览版

[English](#english)

Windows x64 未签名便携预览版，解压后运行 `Crystune.exe` 即可使用；macOS 版仍需真机验证。

## 校验与启动

将 `Crystune-0.1.0-windows-x64.zip` 和同名的 `.zip.sha256` 放在同一目录，在 PowerShell 中运行以下命令，确认输出 `SHA-256 OK` 后再解压运行 `Crystune.exe`：

```powershell
$zip = 'Crystune-0.1.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

- 校验和仅验证文件完整性，不能替代发布者签名；若出现 SmartScreen 提示，核对哈希无误后选「更多信息 → 仍要运行」。

## 本地数据与已知限制

- **数据位置**：设置保存在 `HKCU\Software\Crystune`，上次队列与最近播放列表保存在 `%LOCALAPPDATA%\Crystune\` 下的 `last-playlist.m3u8` 和 `recent-playlists.m3u8`；删除程序目录不会清除它们。反馈问题前请先隐去私人路径。
- **读取上限与系统缓存**：单个外部播放列表最大 8 MiB，单批最多展开 50,000 首；曾关联过旧版的 Windows 可能仍在「打开方式」中保留旧名称。
- **第三方许可与源码**：组件声明见[第三方声明](../THIRD_PARTY_NOTICES.md)；修改过的 MKV 模块源码、相关许可与 Rust 标准库声明随包附于 `docs/third-party-sources.zip`，日常播放无需解压。

更多用法见[常用快捷键](../README.md#常用快捷键) · [音频格式与解码实现](codec-matrix.md)。

---

## English

**Crystune 0.1.0 is an unsigned Windows x64 portable preview.** Extract the archive and run `Crystune.exe`; audio output and UI interactions still need verification on a physical Mac.

### Verify and run

Keep `Crystune-0.1.0-windows-x64.zip` and its `.zip.sha256` file in the same folder, then run the [PowerShell commands](#校验与启动) above. Extract the ZIP and run `Crystune.exe` only if they print `SHA-256 OK`.

- The checksum verifies file integrity only and does not authenticate a publisher signature. On a Windows SmartScreen prompt, verify the hash first, then choose **More info → Run anyway**.

### Local data and known limitations

- **Local data**: Settings are stored under `HKCU\Software\Crystune`, and the last queue and recent playlists are saved under `%LOCALAPPDATA%\Crystune\` (`last-playlist.m3u8` and `recent-playlists.m3u8`). Deleting the program folder leaves them intact; strip private paths before sharing files in issue reports.
- **Limits & Windows shell cache**: External playlists are limited to 8 MiB per file and 50,000 expanded tracks per batch. Windows may retain an older display name in **Open with** after upgrading.
- **Third-party notices**: See [Third-party notices](../THIRD_PARTY_NOTICES.md). Patched MKV sources, applicable licenses, and Rust standard library notices are bundled in `docs/third-party-sources.zip` and do not need to be extracted for playback.

See also: [keyboard shortcuts](../README.en.md#keyboard-shortcuts) · [supported formats](../README.en.md#supported-formats).
