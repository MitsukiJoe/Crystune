# 发行打包规则

## 产物契约

每个平台的发行脚本同时保留三类产物。

1. 可直接运行和检查的未压缩目录。
2. 内容完全一致的 ZIP。
3. ZIP 的 SHA-256 文件。

ZIP 内的同名顶层目录与未压缩产物逐文件一致。请分发完整的 ZIP 及其校验文件，以便用户同时获得程序、第三方声明和对应源码。

## 第三方声明与源码

两个平台打包时都需要官方 Rust stable 工具链和 Python 3.9+，无需安装 Python 扩展包。先按 `Cargo.lock` 获取依赖。下方命令在源码仓库的根目录运行，Windows 上把 `python3` 换成 `python`。

```bash
cargo fetch --locked
python3 -B scripts/third_party.py
python3 -B scripts/test_third_party.py -v
```

检查脚本读取 Cargo 实际解析的直接和间接运行依赖，并核对本地补丁、原生解码器和图标的许可。更新依赖后先检查新增的来源和许可条款，再运行 `python3 -B scripts/third_party.py --write` 并复核 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) 的差异。打包和持续集成（CI）只校验声明，缺失或不一致时停止。

打包脚本生成 `docs/third-party-sources.zip`，其中包括修改过的完整 MKV 模块、Musepack 的 `minimax.h`、相关许可证和构建所用 Rust 标准库的声明。其他依赖可从第三方声明中的版本链接下载。

## 随包文档与截图

两端逐个复制下列公开文件，以便离线阅读。新增图片时须同时更新两端的打包清单，不能直接复制整个目录。

- 根目录中的 `README.md`、`README.en.md`、`LICENSE`、`THIRD_PARTY_NOTICES.md`。
- `docs/` 下的 [格式说明](codec-matrix.md)、`packaging.md` 和 [Windows 预览版说明](release-notes.md)。
- `docs/` 下的五张 Windows 界面截图。大封面与队列使用 `windows-queue-zh.webp`、`windows-queue-en.webp`，浅色主窗口使用 `windows-player-zh.webp`、`windows-player-en.webp`。两种语言共用 `windows-mini.webp`。
- `docs/` 下的四枚本地 SVG 视觉素材：应用图标 `crystune-icon.svg`、六套主题色卡 `crystune-themes.svg`，以及中英文下载按钮 `download-zh.svg`、`download-en.svg`。

截图中的曲目、艺人和专辑为演示数据。音频文件不会随包分发。两端的工作流均在上传前通过 `scripts/check-package-docs.py` 检查 ZIP 内的 Markdown 与 HTML 本地文档链接、截图和 SVG 素材。Windows 上可运行以下命令复查。

```powershell
python -B scripts/check-package-docs.py dist/Crystune-0.1.0-windows-x64.zip
```

## Windows

```powershell
powershell -ExecutionPolicy Bypass -File scripts/package-windows.ps1
```

默认输出：

```text
dist/
├── Crystune-0.1.0-windows-x64/
├── Crystune-0.1.0-windows-x64.zip
└── Crystune-0.1.0-windows-x64.zip.sha256
```

Windows 便携包的程序文件为 `Crystune.exe`。下载后的校验步骤见[预览版说明](release-notes.md)。构建缓存、测试工作区和本机配置不得进入发行包。

Windows 构建会将 Rust 源码路径改写为中性前缀，裁剪原生依赖的源码根目录，并在 Release 中关闭 C++/WinRT 的源码位置记录。打包前检查可执行文件，发现本机工作区、用户目录或 Cargo 目录仍被嵌入时拒绝生成发行包。Rust 静态库按内容同步到本地构建目录后再链接，避免 MSBuild 忽略临时目录中的依赖变更而复用旧解码核心。

构建脚本记录原生 CMake 工具链的内容哈希；工具链变动后自动刷新 Opus 的 Debug 与 Release 缓存，避免路径裁剪或运行时配置只在全新机器上生效。

`-SkipBuild` 仅用于已经完成同轮 Release 构建与测试的场景；它不得改变产物结构或跳过目录/ZIP 清单一致性检查。

## macOS

在安装了 Xcode、CMake 和 Rust 的 Mac 上运行下列命令。

```bash
bash scripts/package-macos.sh
```

脚本调用 `build-macos.sh` 完成本机架构的 Release 构建和 CTest 测试。仅在同一轮构建和测试均已通过时使用 `--skip-build`。Apple Silicon 使用 `arm64`，Intel 使用 `x64`。

```text
dist/
├── Crystune-0.1.0-macos-arm64/
├── Crystune-0.1.0-macos-arm64.zip
└── Crystune-0.1.0-macos-arm64.zip.sha256
```

脚本逐项复制应用程序、Info.plist、图标、可选的 PkgInfo、许可证和公开文档。归档后会解压到独立目录，逐文件比对内容，检查主程序的执行权限并验证 SHA-256。预览包尚未签名或公证。

## GitHub Actions

仓库包含两个工作流：

- **`Build and test`**（`.github/workflows/build.yml`）：在推送和拉取请求时运行，也可在 Actions 页面通过 **Build and test → Run workflow** 手动触发。Linux 检查已跟踪文件、第三方声明、解码矩阵和增量构建，Windows x64 与 macOS arm64 分别构建、测试并打包。该工作流只读仓库内容，上传测试产物，不会创建 Git 标签或 GitHub Release。
- **`Release`**（`.github/workflows/release.yml`）：在推送 `v*.*.*` 标签时自动触发，也可在 Actions 页面选择 **Release → Run workflow** 指定已有标签手动触发（含 `-` 后缀的标签会自动标为 Pre-release）。工作流按标签版本执行格式化、Clippy、第三方声明与离线文档检查，构建并打包 Windows x64 产物，再通过 `scripts/render-release-body.py` 生成精简版发布说明并创建或更新对应的 GitHub Release（macOS 产物将在真机验证完成后一并接入）。

下载 Windows 构建产物后，先解开 Actions 的外层压缩包，再校验内层 ZIP。macOS 作业仅上传 ZIP 和校验文件，以保留程序执行权限。在包含这两个文件的目录运行 `shasum -a 256 -c Crystune-0.1.0-macos-arm64.zip.sha256`，再解压内层 ZIP 获取应用。

## 验收

- 未压缩目录存在且包含可执行文件。
- ZIP 可读取，且文件清单与未压缩目录一致。
- 中英文 README 的截图和本地链接在包内均可访问。
- 第三方声明与当前依赖匹配，源码补充包可读取并包含本地补丁和对应许可。
- `.sha256` 与 ZIP 实际哈希一致。
- Windows EXE 不依赖 `VCRUNTIME`、`MSVCP` 或外部 codec DLL。
- 未签名产物必须明确标记为未签名，不得暗示已经完成发布签名。
