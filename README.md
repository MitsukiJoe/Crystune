<div align="center">

<img src="docs/crystune-icon.svg" width="88" height="88" alt="Crystune 图标" />

# Crystune

**一款克制、顺手、不到 5 MB 的本地音乐播放器**

简体中文 · [English](README.en.md)

`Windows x64 便携运行` · `不到 5 MB 单文件` · `零外部依赖` · `Rust + Direct2D` · `MIT`

<p>
  <a href="https://github.com/MitsukiJoe/Crystune/releases/latest">
    <img src="docs/download-zh.svg" width="176" height="44" alt="下载最新版" />
  </a>
</p>

[为什么做它](#为什么做-crystune) · [核心特性](#核心特性) · [快速开始](#快速开始) · [常用快捷键](#常用快捷键) · [支持的格式](#支持的格式) · [常见问题](#常见问题) · [从源码构建](#从源码构建)

</div>

---

## 为什么做 Crystune

小时候我很喜欢用一款叫 [**AirPlay3**](https://www.iplaysoft.com/airplay.html) 的本地音乐播放器。喜欢它无非两个原因：一是体积足够小，放进文件夹里就是名副其实的便携版；二是启动极快，像 [**mpv**](https://github.com/mpv-player/mpv) 一样，双击任何一首歌都能立刻出声，听完随手一关，没有任何负担。

只是到了如今的高分屏时代，那位老朋友在 4K 200% 缩放的屏幕上变得实在太小，按钮几乎无从下手。找了一圈，现在的播放器大多还是偏重：即便不提那些套着浏览器壳子的流媒体客户端，不少优秀的原生播放器也更偏向管理整套曲库，点开总得等上一会儿，很难再找回那种“光速打开、用完就关”的轻盈感。于是干脆按自己的习惯，从零写一个高分屏上同样清晰、轻巧、顺手的本地播放器。

> **当前源码版本 `0.2.0`**。已发布的 Windows x64 便携版见 [Releases](https://github.com/MitsukiJoe/Crystune/releases)。播放器会验证更新包的独立签名。EXE 尚无 Authenticode 代码签名，首次运行时 Windows 可能显示 SmartScreen 提示。macOS 端仍需在真实 Mac 上验证音频输出与交互。

<p align="center">
  <img src="docs/windows-queue-zh.webp" width="860" alt="Crystune 在深色封面背景下播放 After the Tide，右侧展开播放队列" />
  <br />
  <sub>封面取色深色氛围 · 全出血大封面 · 右侧播放队列</sub>
</p>

---

## 核心特性

### 随手就听，没有负担

- **轻得像个小工具** — 单个 `Crystune.exe` 不到 5 MB，不捆绑浏览器内核，不带整套 FFmpeg，也不依赖 `VCRUNTIME` 或外置解码 DLL。
- **点一下就该立刻有反应** — Windows 端使用 Direct2D 与 DirectWrite 分层脏区绘制，播放时只重绘进度与音量区域；点击切歌、拖动进度、切换界面都能即时响应，不用等动画掩饰卡顿。
- **本地播放** — 播放本地音乐无需联网或账号，不扫描整个磁盘，不上传音乐、路径或听歌记录。Windows 版默认向 GitHub 检查更新，可在设置里关闭。从资源管理器打开文件时默认复用当前窗口，也支持系统媒体键与任务栏进度。

### 外观与桌面陪伴

<p align="center">
  <img src="docs/crystune-themes.svg" width="432" height="56" alt="Crystune 六套晶体主题：落日橙、青蓝、紫韵、深空、翡翠、莓粉" />
  <br />
  <sub>六套原生晶体主题：落日橙（默认）、青蓝、紫韵、深空、翡翠、莓粉</sub>
</p>

- **明暗与背景** — 选择浅色、深色或跟随系统。「黑白纯色背景」固定使用纯白 `#FFFFFF` 或深灰 `#1C1C1C`，主题风格仍决定按钮等控件的强调色。打开「封面色调背景」则从专辑封面取色。两种背景互斥，展开右侧或下方队列都不会改变播放区的底色。
- **卡片与大封面随心切** — 在「设置 → 外观与布局」中切换小卡片封面或全出血大封面，队列可放在底部或右侧；如果音频没有内嵌封面，把 `cover.jpg` 或 `Image0001.jpg` 放在同目录即可（优先识别 `cover`，支持 JPG、PNG、GIF、BMP）。
- **贴边陪伴的迷你条** — 按 `Shift+M` 缩成迷你播放器，点亮图钉即可置顶，点击底部细长进度条直接跳转。窗口默认会在靠近屏幕边缘时轻轻吸附（可在「设置 → 常规与窗口」关闭「屏幕边缘吸附」）。

<table width="100%">
  <tr>
    <td align="center" width="54%">
      <img src="docs/windows-player-zh.webp" alt="落日橙主题的浅色主窗口，使用小封面布局" />
      <br />
      <sub>落日橙浅色主窗口 · 小封面卡片布局</sub>
    </td>
    <td align="center" width="46%">
      <img src="docs/windows-mini.webp" alt="已置顶的迷你播放器，显示封面、曲目信息、播放按钮和进度条" />
      <br />
      <sub>置顶迷你模式 · 贴边随行</sub>
    </td>
  </tr>
</table>

### 懂无损，也懂老硬盘里的整轨专辑

- **冷门与经典格式开箱即播** — 除常见的 MP3、FLAC、AAC、Opus、Vorbis、ALAC、WAV 外，也直接内置了对 **Monkey’s Audio（APE）、True Audio（TTA1）、WavPack、Musepack（SV7 / SV8）、MP1 / MP2** 以及 MKV / MKA / WebM 音轨的支持；Windows 下还可借助系统 Media Foundation 播放 WMA。
- **整轨 CUE 的两种听法** — 默认按整张专辑播放，用 `Q` / `E` 切换章节。在「设置 → 播放与队列」开启「CUE 作播放列表」后，每一轨都是独立队列项。同一文件内的相邻分轨连续播放，手动切歌时直接跳转。
- **老华语 MP3 乱码自动修** — 遇到把 GBK 中文标签误标成 Latin-1 的早期音频文件时，解码核心会自动识别并修复编码，尽量让歌名、歌手回到正常中文。

### 藏在日常里的顺手细节

- **不折腾的队列操作** — 默认打开文件会替换当前队列，也可以在 `···` 菜单里改为默认追加；随时用 `+` 往后添歌、拖动重排、从最近打开的播放列表接上，或导出为 `.m3u8`。
- **预载与无缝播放** — Windows 默认提前加载下一首的音频与封面，可在「播放与队列」关闭。按队列自动播放时，两首曲目都由内置解码器播放、采样率和声道数一致且下一首已预载时，可无缝衔接。M4A / MP4 中的 AAC-LC 音轨也会按有效的剪辑或延迟标记去除编码产生的首尾填充。
- **顺手的播放控制** — 支持顺序、列表循环、单曲循环与随机播放；点击进度条右侧的时间，可在「剩余时间」与「总时长」之间切换；按数字键 `1`–`9` 可直接跳到 10%–90%。

---

## 快速开始

| 平台 | 获取方式 | 运行要求 | 说明 |
| --- | --- | --- | --- |
| **Windows x64** | 前往 [Releases](https://github.com/MitsukiJoe/Crystune/releases/latest) 下载 `Crystune-<version>-windows-x64.zip` | Windows 10 / 11（64 位） | 便携压缩包，解压即用，EXE 未代码签名 |
| **macOS 13+** | 暂提供源码构建脚本 | Xcode + CMake + Rust | 真机音频与界面验证中 |

1. **下载并解压**：获取 `Crystune-<version>-windows-x64.zip`（建议顺带下载同名 `.zip.sha256`），解压整个压缩包后直接运行 `Crystune.exe`，无需安装 Python、Rust 或 FFmpeg。
2. **放进音乐开始听**：把音乐文件、`.m3u` / `.m3u8` 播放列表或 `.cue` 分轨文件直接拖进窗口，或按 `O` 选择文件、`L` 展开队列。
3. **调成顺手的样子**：按 `Ctrl+,` 打开设置，切换界面语言、六套主题、封面布局、关闭按钮行为与自定义快捷键。

### Windows 默认文件关联

按 `Ctrl+,` 打开「设置 → 常规与窗口」。顶部显示 24 种文件类型中有多少由当前这份 Crystune 默认打开。点击数量可查看已关联、未关联和无法确认的扩展名。查看状态不会修改系统设置。

点击 **设置默认文件关联**，在 Windows「默认应用」中逐项选择要用 Crystune 打开的音乐、M3U / M3U8 播放列表和 CUE 文件。如果系统打开的是默认应用总页，请搜索 **Crystune** 或按扩展名选择。切回 Crystune 的设置窗口后，数量会自动刷新。

只有点击该按钮时，Crystune 才会为当前用户登记程序位置。移动便携目录后，请从新位置启动并再点一次按钮，然后在 Windows 中核对关联。

### Windows 应用内更新

已发布的 `0.1.0` 预览版需要手动换到带更新功能的版本。此后点击主窗口左上角的 **Crystune** 标志，在「关于」里检查更新。手动检查也会查找预览版。点击「立即更新并重启」即可下载新版、验证发布签名和校验和，再替换 `Crystune.exe`。用键盘操作时，先按 Tab 选中更新按钮，再按回车或空格。

「设置 → 常规与窗口」提供两个更新选项。

- **自动检查更新**默认开启。启动时检查一次，持续运行期间每 24 小时检查一次。检查会连接 GitHub Releases，关闭后仍可手动检查。
- **关闭软件时自动更新**默认关闭。开启后会同时启用自动检查，在后台下载正式版，退出时安装并保持关闭。收起到托盘不会触发安装。关闭此项会取消后台下载，关闭自动检查也会关闭此项。

应用内更新只接受带有效签名的新版。立即重启时，若新版无法正常启动，播放器会尝试恢复旧版。退出时安装会保留旧版备份，直到新版下次成功启动。恢复方法见[更新与恢复](docs/release-notes.md#更新与恢复)。

把程序解压到自己有写入权限的本地文件夹即可，无需管理员权限。若程序被占用、改名或目录只读，请从 [Releases](https://github.com/MitsukiJoe/Crystune/releases) 下载完整压缩包。应用内更新仅替换程序文件，同目录下的文档和其他文件保持原样。

<details>
<summary>展开查看 SHA-256 校验方法与首次运行提示</summary>

将下载的 ZIP 与同名 `.zip.sha256` 放在同一目录，在 PowerShell 中运行以下命令。请将示例版本号换成实际下载的版本。输出 `SHA-256 OK` 即表示校验通过。

```powershell
$zip = 'Crystune-0.2.0-windows-x64.zip'
$expected = (Get-Content -LiteralPath "$zip.sha256" -Raw -ErrorAction Stop).Trim()
$actual = (Get-FileHash -LiteralPath $zip -Algorithm SHA256 -ErrorAction Stop).Hash
if ($expected -ne "$actual  $zip") { throw 'SHA-256 mismatch' }
'SHA-256 OK'
```

- 校验和仅用于确认文件完整性，无法验证发布者身份。
- `0.1.0` 预览版没有更新签名。新版的独立更新签名也不会消除 Windows SmartScreen 提示。若来源不明或验证失败，请勿运行。
- 更多说明见 [Windows 校验与启动](docs/release-notes.md#校验与启动)。

</details>

---

## 常用快捷键

以下是 Windows 主窗口的默认按键。播放类快捷键可在「设置 → 快捷键」中自定义或随时恢复默认。

| 操作 | 按键 |
| --- | --- |
| 打开文件 / 显示或隐藏队列 | `O` / `L` |
| 播放或暂停 / 静音 | `空格` / `M` |
| 上一首 / 下一首 | `Page Up` / `Page Down` |
| 上一章节 / 下一章节 | `Q` / `E` |
| 后退 / 快进（默认 5 秒） | `←` / `→` |
| 降低 / 提高音量 | `↓` / `↑` |
| 跳至曲目的 10%–90% | `1`–`9` |
| 切换随机 / 循环模式 | `F` / `R` |
| 迷你模式 / 收起到托盘 | `Shift+M` / `Ctrl+M` |
| 打开设置 / 退出播放器 | `Ctrl+,` / `Ctrl+Q` |

---

## 支持的格式

- **无损音频**：FLAC、ALAC、TTA1（16–24 位）、Monkey’s Audio（APE，文件版本 3950+）、WavPack（单声道或双声道无损 PCM）。
- **有损音频**：MP1、MP2、MP3、AAC-LC、Opus、Vorbis、Musepack（SV7 / SV8）。
- **波形音频**：WAV、AIFF、CAF 中的 PCM，以及 WAV 中的 IMA ADPCM 与 MS ADPCM。
- **容器与音轨**：ADTS、M4A、MP4、Ogg、WebM、MKA、MKV 中的受支持音轨；Windows 还可通过系统解码器播放 WMA / ASF 中的 WMA 音频。
- **播放列表与分轨**：M3U、M3U8、CUE。

> 同一扩展名可能封装不同编码（例如 `.m4a` 可能是 AAC-LC 或 ALAC）；HE-AAC 能否播放取决于具体文件与 Windows 系统解码器。当前不支持 TAK、DSD、混合/有损 WavPack 及其 `.wvc` 校正文件。完整映射与限制见 [音频格式与解码实现](docs/codec-matrix.md)。

---

## 常见问题

**Q：点击右上角关闭按钮后音乐还在播放，怎么彻底退出？**  
**A：** 默认点击 `×` 会将窗口收起到系统托盘让音乐继续播放。要完全退出，可在主窗口按 `Ctrl+Q`，或右键托盘图标选「退出」；如果更习惯点关闭就直接退出，可在「设置 → 常规与窗口 → 关闭主窗口时」改选「直接退出」。

**Q：如何切换成英文界面？**  
**A：** 按 `Ctrl+,` 打开设置，在「常规与窗口 → 界面语言」中选择 **English**，界面会立即切换。

**Q：歌里没有内嵌封面，可以自动显示文件夹封面吗？**  
**A：** 可以。把封面图片放在音频同目录下，命名为 `cover.jpg` 或 `Image0001.jpg` 即可，播放器会优先使用 `cover`，也支持 PNG、GIF 和 BMP。

**Q：删除程序目录后，以前的播放队列和设置还会保留吗？**  
**A：** 会的。设置保存在当前 Windows 用户的 `HKCU\Software\Crystune`，上次队列与最近播放列表记录在 `%LOCALAPPDATA%\Crystune\` 下，删除便携程序文件夹不会抹掉它们。详见 [数据位置与已知限制](docs/release-notes.md#本地数据与已知限制)。

**Q：遇到播放失败或界面问题如何反馈？**  
**A：** 点击主窗口左上角的 **Crystune** 标志打开「关于」查看版本号，提交反馈时附上 Windows 版本、文件格式、复现步骤与错误提示；如果附带截图、`.m3u8` 或 `.cue` 文件，请先抹去其中的用户名和私人目录路径。

---

<a id="从源码构建"></a>

## 技术实现与从源码构建

- **解码核心**：Rust 编写的 `crystune-core` 按需组合 Symphonia、libopus 与原生解码模块，通过稳定的 C ABI 输出交错排列的 32 位浮点 PCM，不带任何重型脚本或浏览器运行时。
- **Windows 端**：C++20 搭配 Direct2D / DirectWrite / WIC 渲染，核心无法打开或首帧解码失败时自动回退 Media Foundation，音频经 WASAPI 共享模式输出。
- **macOS 端**：SwiftUI + Core Audio，解码线程写入环形缓冲区供音频回调取样（目标 macOS 13+）。

<details>
<summary>展开查看 Windows / macOS 源码构建、打包与核心测试命令</summary>

构建环境均需 **Rust 稳定版**；运行打包脚本还需 **Python 3.9+**（仅用标准库）。

### Windows x64

需要 CMake 3.21+、Visual Studio 2022 C++ 构建工具和 Windows SDK，在仓库根目录的 PowerShell 中运行：

```powershell
# 仅构建并运行 Rust 与 CTest 测试
./scripts/build-windows.ps1

# 构建、测试并生成 dist/ 便携发行包与校验文件
./scripts/package-windows.ps1
```

构建完成后可直接运行 `build/windows/Release/crystune.exe`。

### macOS 13+

在 Mac 上安装 CMake 3.28+ 和完整版 Xcode 后，在仓库根目录运行：

```bash
# 仅构建并运行测试
bash scripts/build-macos.sh

# 构建、测试并打包到 dist/
bash scripts/package-macos.sh
```

脚本按当前 Mac 架构生成 `build/macos/Release/Crystune.app`。两个平台的打包脚本均会在 `dist/` 保留未压缩目录、同名 ZIP 与 `.sha256` 文件，细节见 [发行打包规则](docs/packaging.md)。

### 测试解码核心

```bash
cargo test --workspace --locked
cargo test -p crystune-core --test mp1 --locked
cargo test -p crystune-core ffmpeg_ --locked -- --ignored --nocapture
```

- 第二条命令直接用测试生成的音频样本复测 MP1，不依赖外部素材。
- 第三条命令需本机安装 FFmpeg，用于遍历参考格式矩阵与内嵌封面。
- 若需测试本地 APE 文件，可将环境变量 `CRYSTUNE_APE_FIXTURE` 指向该文件后运行 `cargo test -p crystune-core external_ape_fixture --locked -- --ignored`。

</details>

---

## 许可证与致谢

Crystune 自有代码采用 [MIT 许可证](LICENSE)。感谢 Symphonia、libopus、Musepack、Fluent System Icons 等开源项目提供的坚实基础。各组件版本、许可证条款与源码链接列于 [第三方声明](THIRD_PARTY_NOTICES.md)，发行包内的 `docs/third-party-sources.zip` 随附了修改后的 MKV 模块源码、Musepack 使用的 `minimax.h`、相关许可证及 Rust 标准库声明。
