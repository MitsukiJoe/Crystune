# Crystune

简体中文 · [English](README.en.md)　|　[快速开始](#快速开始) · [常用快捷键](#常用快捷键) · [支持的格式](#支持的格式) · [从源码构建](#从源码构建)

Crystune 是一款轻量的本地音乐播放器。拖入几首歌就能听，也可以打开整张专辑的 CUE 文件，按章节跳转或把每一轨加入队列。

**0.1.0 预览版 · Windows x64**　解压即可运行，程序尚未签名。macOS 版仍需在真实设备上验证音频输出和界面交互。

![Crystune 在深色封面背景下播放 After the Tide，右侧展开播放队列](docs/windows-queue-zh.webp)

## 快速开始

1. 从项目的 **Releases** 页面下载 `Crystune-0.1.0-windows-x64.zip` 和对应的 `.zip.sha256` 文件。如果没有合适的预编译包，可以[从源码构建](#从源码构建)。
2. 按[预览版说明](docs/release-notes.md#校验与启动)核对 SHA-256，解压整个 ZIP，运行 `Crystune.exe`。播放音乐无需安装 Python、Rust 或 FFmpeg。
3. 拖入音乐、播放列表或 CUE 文件，也可以按 `O` 选择文件，按 `L` 展开队列。

**关闭与退出**　默认点击关闭按钮会将播放器收起到系统托盘，音乐继续播放。要完全退出，在主窗口按 `Ctrl+Q`，或右键托盘图标选择「退出」。也可以在「设置 → 常规与窗口 → 关闭主窗口时」选择「直接退出」。

**切换语言**　界面默认使用简体中文。按 `Ctrl+,` 打开设置，在「常规与窗口 → 界面语言」中选择 English。

设置、上次的队列和最近打开的播放列表路径保存在当前 Windows 用户账户下，删除程序目录后仍会保留。详见[数据位置与已知限制](docs/release-notes.md#本地数据与已知限制)。

## 播放与队列

- **整理队列**　默认打开文件会替换队列。用队列顶部的 `+` 追加曲目，拖动曲目调整顺序。在 `···` 菜单中可以改为默认追加、打开最近的播放列表或导出 M3U8。
- **播放整轨专辑**　默认把 CUE 分轨显示为章节，用 `Q` 和 `E` 前后跳转。在「设置 → 播放与队列」开启「CUE 作播放列表」后，每一轨都可以单独排序或循环播放。请保留 CUE 引用的音频文件。
- **切歌与定位**　支持顺序、列表循环、单曲循环和随机播放。默认预载下一首。点击进度条右侧的时间，可在剩余时间与总时长之间切换。
- **后台播放**　支持系统媒体键和任务栏进度。默认复用已打开的窗口，从资源管理器打开文件时也遵循替换或追加设置。

### 外观与迷你模式

![落日橙主题的浅色主窗口，使用小封面布局](docs/windows-player-zh.webp)

在「设置 → 外观与布局」中选择六套主题之一。默认使用「落日橙」，明暗跟随系统。开启「封面色调背景」后，界面会根据专辑封面自动调整明暗。封面有大、小两种布局，队列可放在下方或右侧。

曲目没有内嵌封面时，把图片放在音频文件旁边，命名为 `cover.jpg` 或 `Image0001.jpg` 即可。播放器优先使用 `cover`，也识别 PNG、GIF 和 BMP 图片。

按 `Shift+M` 切换迷你模式。点击图钉让窗口保持置顶，点击底部进度条直接跳转。窗口默认会自动贴边，可在「设置 → 常规与窗口」关闭「屏幕边缘吸附」。

![已置顶的迷你播放器，显示封面、曲目信息、播放按钮和进度条](docs/windows-mini.webp)

## 常用快捷键

以下是 Windows 主窗口的默认按键。可在「设置 → 快捷键」中自定义播放操作或恢复默认值。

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

## 支持的格式

- **有损音频**　MP1、MP2、MP3、AAC-LC、Opus、Vorbis、Musepack（SV7 / SV8）。
- **无损音频**　FLAC、ALAC、TTA1、Monkey’s Audio（APE）、WavPack（单声道或双声道无损 PCM）。
- **波形音频**　WAV、AIFF 和 CAF 中的 PCM，以及 WAV 中的 IMA ADPCM 和 MS ADPCM。
- **容器与音轨**　支持 ADTS、M4A、MP4、Ogg、WebM、MKA 和 MKV 中的相应音轨。Windows 还可使用系统解码器播放 WMA 或 ASF 文件中的 WMA 音频。
- **播放列表与分轨**　M3U、M3U8 和 CUE。

同一扩展名可能对应多种编码，例如 `.m4a` 可以是 AAC-LC 或 ALAC。APE 支持文件版本 3950 及以上，TTA1 支持 16–24 位。HE-AAC 能否播放取决于文件和 Windows 系统解码器。当前不支持 TAK、DSD、混合或有损 WavPack 及其 `.wvc` 校正文件。更多扩展名、声道与码率限制见[音频格式与解码实现](docs/codec-matrix.md)。

**反馈播放问题**　点击主窗口顶部的 **Crystune** 打开「关于」查看版本号。请附上 Windows 版本、文件格式、复现步骤和错误提示。分享截图、播放列表或 CUE 文件前，请先隐去用户名和私人路径。

## 技术实现

Rust 解码核心按需启用 Symphonia 的格式和解码模块，使用 libopus 解码 Opus，通过 C 接口输出交错排列的 32 位浮点 PCM。程序不捆绑浏览器运行时或完整的 FFmpeg。

Windows 使用 Direct2D 和 DirectWrite 绘制界面，按需重绘进度和音量区域。共享核心无法打开文件或首次解码失败时，会尝试使用 Media Foundation。音频通过 WASAPI 共享模式输出。

macOS 源码使用 SwiftUI 和 Core Audio，目标系统为 macOS 13 及以上。解码线程把音频写入环形缓冲区，音频回调从中取样。

## 从源码构建

安装 Rust 稳定版后，在仓库根目录运行对应命令。打包还需要 Python 3.9 及以上，仅使用标准库。

### Windows x64

需要 CMake 3.21+、Visual Studio 2022 C++ 构建工具和 Windows SDK。在 PowerShell 中任选一条命令。

- 构建并测试 `./scripts/build-windows.ps1`
- 构建、测试并打包 `./scripts/package-windows.ps1`

构建后可运行 `build/windows/Release/crystune.exe`。

### macOS 13+

在 Mac 上安装 CMake 3.28+ 和完整版 Xcode 后，任选一条命令。

- 构建并测试 `bash scripts/build-macos.sh`
- 构建、测试并打包 `bash scripts/package-macos.sh`

脚本按当前 Mac 的架构生成 `build/macos/Release/Crystune.app`。

两个平台的打包脚本都在 `dist/` 中保留未压缩目录、同名 ZIP 和 SHA-256 校验文件。产物路径和依赖检查见[发行打包规则](docs/packaging.md)。

### 测试解码核心

```bash
cargo test --workspace --locked
cargo test -p crystune-core --test mp1 --locked
cargo test -p crystune-core ffmpeg_ --locked -- --ignored --nocapture
```

第二条命令可单独复测 MP1，无需外部样本。第三条需要 FFmpeg。若要测试 APE，将 `CRYSTUNE_APE_FIXTURE` 指向本地 APE 文件，再运行 `cargo test -p crystune-core external_ape_fixture --locked -- --ignored`。

## 许可证与致谢

Crystune 自有代码采用 [MIT 许可证](LICENSE)。感谢 Symphonia、libopus、Musepack、Fluent System Icons 等开源项目。[第三方声明](THIRD_PARTY_NOTICES.md)列出各组件的版本、许可和源码链接。发行包内的 `docs/third-party-sources.zip` 包含修改过的 MKV 模块、Musepack 使用的 `minimax.h`、对应许可证和 Rust 标准库声明。
