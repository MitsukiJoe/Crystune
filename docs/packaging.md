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
- `docs/` 下的 [格式说明](codec-matrix.md)、`packaging.md` 和 [Windows 便携版说明](release-notes.md)。
- `docs/` 下的五张 Windows 界面截图。大封面与队列使用 `windows-queue-zh.webp`、`windows-queue-en.webp`，浅色主窗口使用 `windows-player-zh.webp`、`windows-player-en.webp`。两种语言共用 `windows-mini.webp`。
- `docs/` 下的四枚本地 SVG 视觉素材：应用图标 `crystune-icon.svg`、六套主题色卡 `crystune-themes.svg`，以及中英文下载按钮 `download-zh.svg`、`download-en.svg`。

截图中的曲目、艺人和专辑为演示数据。音频文件不会随包分发。两端的工作流均在上传前通过 `scripts/check-package-docs.py` 检查 ZIP 内的 Markdown 与 HTML 本地文档链接、截图和 SVG 素材。Windows 上可运行以下命令复查。

```powershell
python -B scripts/check-package-docs.py dist/Crystune-0.2.0-windows-x64.zip
```

## Windows

```powershell
powershell -ExecutionPolicy Bypass -File scripts/package-windows.ps1
```

默认输出：

```text
dist/
├── Crystune-0.2.0-windows-x64/
├── Crystune-0.2.0-windows-x64.zip
└── Crystune-0.2.0-windows-x64.zip.sha256
```

Windows 便携包的程序文件为 `Crystune.exe`。下载后的校验步骤见[便携版说明](release-notes.md)。构建缓存、测试工作区和本机配置不得进入发行包。

`package-windows.ps1 -Version X.Y.Z` 将版本传至 CMake，生成 Windows 版本资源和关于页使用的同一份版本号。版本号不带 `v`，三段数字均为 0 至 65535，可附加 `-rc.1` 等预览标识。即使使用 `-SkipBuild`，程序的 ProductVersion 也必须与打包版本一致。

应用内更新读取本仓库 GitHub Releases 的 `v<version>` 标签，要求同一发行版包含 `Crystune-<version>-windows-x64.zip`、`.zip.sha256` 和 `.zip.sig`。客户端先核对 GitHub 资产摘要、校验文件和签名，再从同名顶层目录中读取程序、核对版本资源。自动更新只接受版本更高的正式版。手动检查也接受预览版。草稿和无签名的旧包不能用于应用内更新。

### Windows 更新签名

本地打包和常规 CI 只生成未压缩目录、ZIP 和校验文件。正式发布时由维护者在自己的 Windows 账户下签名，GitHub Actions 复核后发布原始 ZIP、校验文件和 64 字节的 `.zip.sig`。播放器可凭此验证更新包。EXE 尚无 Windows Authenticode 代码签名。

公钥由 `platform/windows/UpdatePublicKey.hex` 提供，构建时嵌入播放器。签名采用 ECDSA P-256、SHA-256 和 IEEE P1363 编码。签名内容按下列顺序逐行拼接为 ASCII，每行末尾包含一个 LF，最后一行也不例外。

```text
Crystune update v1
MitsukiJoe/Crystune
windows-x64
<stable 或 preview>
<不带 v 的版本号>
<ZIP 文件名>
<十进制字节数>
<小写 SHA-256 十六进制值>
```

### 维护者发布 Windows 版本

1. 在受信任的干净 `main` 工作区完成版本更新和代码审核，推送后等待同一提交的 **Build and test** 全部通过。无需预先创建标签。
2. 在 Windows 上准备 Python 3.11+、PowerShell 7.5+ 和 Git。脚本复用 Git Credential Manager 的 GitHub 登录，也支持 `GH_TOKEN`。核验需要仓库内容与 Actions 读取权限，触发发布还需要 Actions 写入权限。
3. 在项目根目录运行 `python -B scripts/publish_windows.py`，核对提交、构建编号、产物和 SHA-256。默认只检查，不使用签名密钥。产物过期时请对同一提交重新运行 **Build and test**。
4. 决定发布后，运行 `python -B scripts/publish_windows.py --publish`。需要将正式版本号标为预览版时再加 `--preview`。带预发行后缀的版本自动使用预览渠道。

发布命令只在 Windows 本机使用当前用户的 CNG 密钥 `Crystune.Update.Signing.v1`，其公钥必须与源码及播放器中的公钥一致。脚本核对 GitHub 产物摘要、内层 ZIP、解压目录和文件清单，在临时目录中签名并复验。发给 **Release** 的参数只有提交、构建和产物编号、渠道及公开签名。请在仓库外安全保管私钥备份和口令。已安装的客户端只信任内置公钥，换钥前需安排可信的迁移路径。

`pwsh -NoProfile -File scripts/test-update-signing.ps1` 使用临时密钥测试签名和验签。`python -B scripts/test_publish_windows.py -v` 离线测试发布流程。两个命令均不会发布。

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
├── Crystune-0.2.0-macos-arm64/
├── Crystune-0.2.0-macos-arm64.zip
└── Crystune-0.2.0-macos-arm64.zip.sha256
```

脚本逐项复制应用程序、Info.plist、图标、可选的 PkgInfo、许可证和公开文档。归档后会解压到独立目录，逐文件比对内容，检查主程序的执行权限并验证 SHA-256。预览包尚未签名或公证。

## GitHub Actions

仓库包含两个工作流：

- **`Build and test`**（`.github/workflows/build.yml`）：在推送和拉取请求时运行，也可在 Actions 页面通过 **Build and test → Run workflow** 手动触发。Linux 检查已跟踪文件、第三方声明、解码矩阵和增量构建，Windows x64 与 macOS arm64 分别构建、测试并打包。该工作流只读仓库内容，上传测试产物，不会创建 Git 标签或 GitHub Release。
- **`Release`**（`.github/workflows/release.yml`）仅接受显式触发。它重新下载指定构建产物，复核当前 `main`、版本、渠道、校验和与签名，直接发布已签名的 Windows ZIP。若提交变更、标签已存在或签名不符，流程停止。推送分支或标签不会自动发布。

下载 Windows 构建产物后，先解开 Actions 的外层压缩包，再校验内层 ZIP。macOS 作业仅上传 ZIP 和校验文件，以保留程序执行权限。在包含这两个文件的目录运行 `shasum -a 256 -c Crystune-0.2.0-macos-arm64.zip.sha256`，再解压内层 ZIP 获取应用。

## 验收

- 未压缩目录存在且包含可执行文件。
- ZIP 可读取，且文件清单与未压缩目录一致。
- 中英文 README 的截图和本地链接在包内均可访问。
- 第三方声明与当前依赖匹配，源码补充包可读取并包含本地补丁和对应许可。
- `.sha256` 与 ZIP 实际哈希一致。
- Windows EXE 不依赖 `VCRUNTIME`、`MSVCP` 或外部 codec DLL。
- 未签名产物必须明确标记为未签名，不得暗示已经完成发布签名。
