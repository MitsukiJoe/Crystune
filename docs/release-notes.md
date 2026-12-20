# Crystune · Windows x64 便携版

[English](#english)

请从 [GitHub Releases](https://github.com/MitsukiJoe/Crystune/releases) 下载 Windows x64 便携包。macOS 版仍需真机验证。

## 校验与启动

将 ZIP 和同名的 `.zip.sha256` 放在同一目录。以下 PowerShell 示例以 `0.2.0` 为例，请按实际版本修改文件名。

```powershell
$zip = 'Crystune-0.2.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

`SHA-256 OK` 表示压缩包与校验和一致。已发布的 `0.1.0` 预览版没有独立更新签名。带 `.zip.sig` 的版本还可以验证发布者身份。请将三个文件放在一起，使用 PowerShell 7.5 或更高版本，在事先信任的 Crystune 源码目录运行下列命令。请按实际情况修改版本、路径和渠道，正式版用 `stable`，预览版用 `preview`。

```powershell
$version = '0.2.0'  # Example only. Use the downloaded version.
$zip = Join-Path $HOME "Downloads/Crystune-$version-windows-x64.zip"
pwsh -File scripts/sign-update.ps1 -VerifyOnly -Archive $zip -Version $version -Channel stable
```

应用内更新会自动验证签名。Windows 可执行文件尚未使用 Authenticode 代码签名，首次启动仍可能出现 SmartScreen 提示。若来源不明或校验失败，请勿运行。确认来源和完整性后，解压到可写的本地目录，运行 `Crystune.exe`。

## 更新与恢复

在「关于」里点「立即更新并重启」后，若新版无法正常启动，播放器会尝试恢复原程序。选择关闭时更新，则在下次成功启动后清理旧版。请保留同目录中的 `Crystune.exe.update` 和带唯一编号的 `Crystune.exe.{…}.previous`，直至启动成功。

若自动恢复失败，请退出所有 Crystune 进程，将现有的 `Crystune.exe` 移到别处，再把提示中指定的备份在原目录重命名为 `Crystune.exe`。如无法确定哪份备份属于这次更新，请将可信的完整发行包解压到新目录。无需删除本地设置或播放列表。

## 本地数据与已知限制

- **数据位置**：设置保存在 `HKCU\Software\Crystune`，上次队列与最近播放列表保存在 `%LOCALAPPDATA%\Crystune\` 下的 `last-playlist.m3u8` 和 `recent-playlists.m3u8`；删除程序目录不会清除它们。反馈问题前请先隐去私人路径。
- **读取上限与系统缓存**：单个外部播放列表最大 8 MiB，单批最多展开 50,000 首；曾关联过旧版的 Windows 可能仍在「打开方式」中保留旧名称。
- **第三方许可与源码**：组件声明见[第三方声明](../THIRD_PARTY_NOTICES.md)；修改过的 MKV 模块源码、相关许可与 Rust 标准库声明随包附于 `docs/third-party-sources.zip`，日常播放无需解压。

更多用法见[常用快捷键](../README.md#常用快捷键) · [音频格式与解码实现](codec-matrix.md)。

---

## English

Download the portable Windows x64 ZIP from [GitHub Releases](https://github.com/MitsukiJoe/Crystune/releases). Audio output and UI interactions still need verification on a physical Mac.

### Verify and run

Keep the ZIP and its `.zip.sha256` file in the same folder. Follow the [PowerShell examples](#校验与启动) above with your ZIP name and version. `SHA-256 OK` confirms file integrity. The published `0.1.0` preview has no detached signature. For signed releases, put the `.zip.sig` file alongside the ZIP and run the verification command in PowerShell 7.5 or later from an independently trusted source checkout. Use `stable` or `preview` to match the release channel.

In-app updates verify the signature automatically. Windows may still show a SmartScreen warning because the executable lacks an Authenticode signature. If verification fails or the source is uncertain, do not run the download. Once verified, extract the ZIP to a writable local folder and run `Crystune.exe`.

### Updates and recovery

If **Update and restart** fails to start the new version, the player tries to restore the original. An update installed on exit keeps the previous version until the next successful launch. Leave `Crystune.exe.update` and the uniquely named `Crystune.exe.{…}.previous` backup in place until then.

If recovery fails, quit every Crystune instance, move the current `Crystune.exe` aside and rename the indicated backup to `Crystune.exe` in the same folder. If unsure which backup to use, extract a trusted release into a new folder. Your settings and playlists can stay in place.

### Local data and known limitations

- **Local data**: Settings are stored under `HKCU\Software\Crystune`, and the last queue and recent playlists are saved under `%LOCALAPPDATA%\Crystune\` (`last-playlist.m3u8` and `recent-playlists.m3u8`). Deleting the program folder leaves them intact; strip private paths before sharing files in issue reports.
- **Limits & Windows shell cache**: External playlists are limited to 8 MiB per file and 50,000 expanded tracks per batch. Windows may retain an older display name in **Open with** after upgrading.
- **Third-party notices**: See [Third-party notices](../THIRD_PARTY_NOTICES.md). Patched MKV sources, applicable licenses, and Rust standard library notices are bundled in `docs/third-party-sources.zip` and do not need to be extracted for playback.

See also: [keyboard shortcuts](../README.en.md#keyboard-shortcuts) · [supported formats](../README.en.md#supported-formats).
