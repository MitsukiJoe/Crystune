# Crystune 音频格式与解码实现

Crystune 播放文件中的音频轨道。扩展名相同的文件可以使用不同的音频编码。例如，`.m4a` 可以包含 AAC-LC 或 ALAC。下表列出共享 Rust 解码核心支持的常见组合。

## 文件与音频编码

| 文件或容器 | 音频编码 | 解码实现 |
| --- | --- | --- |
| `.mp1` | MPEG Audio Layer I，单声道或双声道 | Symphonia MPEG Audio |
| `.mp2`、`.mp3` | MPEG Audio Layer II、III | Symphonia MPEG Audio |
| `.aac`（ADTS） | AAC-LC | Symphonia AAC |
| `.m4a`、`.mp4` | AAC-LC、ALAC | Symphonia 解析 MP4，按音轨选择解码器 |
| `.flac` | FLAC | Symphonia FLAC |
| `.wav`、`.wave` | PCM、IMA ADPCM、MS ADPCM | Symphonia PCM 或 ADPCM |
| `.aif`、`.aiff` | PCM | Symphonia PCM |
| `.caf` | PCM、ALAC | Symphonia PCM 或 ALAC |
| Ogg（`.ogg`、`.oga`、`.opus`） | Vorbis、Opus | Symphonia Vorbis 或 libopus |
| WebM（`.webm`） | Vorbis、Opus | Symphonia 解析 WebM，使用 Vorbis 解码器或 libopus |
| Matroska（`.mka`、`.mkv`） | Vorbis、Opus、FLAC、AAC-LC | Symphonia 解析音轨，Opus 交给 libopus |
| `.tta` | True Audio（TTA1），16–24 位 | `oxideav-tta` |
| `.wv` | WavPack 无损 PCM，单声道或双声道 | `wavicle` |
| `.ape` | Monkey’s Audio，文件版本 3950 及以上 | `ape-decoder` |
| `.mpc`、`.mp+`、`.mpp` | Musepack SV7、SV8，单声道或双声道 | `libmpcdec` |

### MPEG 音频

- MP1 由共享核心直接解码。单声道帧只有一组 32 个子带的比特分配值，解码器读完这组值后即读取比例因子和样本数据。
- MP2 的码率须与声道模式匹配。共享核心会拒绝 224、256、320、384 kb/s 的单声道文件，以及 32、48、56、80 kb/s 的双声道文件。

## 读取与定位

共享核心按扩展名将 TTA、WavPack、APE 和 Musepack 文件交给对应的解码器。其他文件由 Symphonia 探测容器并选择默认音轨。核心通过 C 接口输出按声道交错排列的 32 位浮点 PCM。

- **AAC-LC** 在 M4A / MP4 中优先读取对应音轨的单段、正常速率编辑列表（`elst`），也可使用与总采样数一致的单音轨 `iTunSMPB` 标记。播放时长和跳转位置以去除编码延迟与末尾填充后的采样为准。无可靠信息时保留原始时间轴，包括裸 AAC 流。
- **TTA** 按帧读取。跳转时通过校验过的定位表找到目标帧，再跳过帧内多余的采样。
- **WavPack** 按块读取和解码，只缓存当前块的音频。目标位置在当前块内时，直接调整读取位置。
- **Monkey’s Audio** 按帧解码，支持按采样位置跳转，并读取文件中的 APE 标签。
- **Musepack** 通过文件回调流式读取，单个文件须小于 2 GiB。跳转时优先使用 64 位比特偏移索引。索引定位失败时，重新打开文件并核对采样率和声道数，再顺序解码到目标位置。

## 平台输出与系统解码

- **Windows** 使用事件驱动的 WASAPI 共享模式输出，由系统音频引擎转换设备格式。共享核心无法打开文件或首次解码出错时，播放器会尝试 Media Foundation。WMA 音频（`.wma`、`.asf`）通过这条路径播放，具体取决于系统可用的解码器。
- **macOS** 的解码线程将 PCM 写入环形缓冲区，Core Audio 的 Audio Unit 回调从中读取。超过双声道的音频在写入前下混为立体声。

## Windows 播放列表与 CUE 分轨

- **M3U / M3U8**（`.m3u`、`.m3u8`）保存音频文件路径。播放器按条目顺序展开列表，再根据各文件的格式解码。
- **CUE**（`.cue`）用 `FILE` 指向音频文件，用 `TRACK` 和 `INDEX 01` 标记分轨，并从 `TITLE` 和 `PERFORMER` 读取曲名和演出者。默认整轨播放并显示章节。开启「CUE 作播放列表」后，各分轨成为独立队列项。同文件内首尾相接的分轨连续播放，手动切换和不相邻的分轨使用定位跳转。
- **自动切歌** 时，若两首完整曲目都通过共享核心解码、下一首已预载且采样率、声道数一致，播放器会在同一 WASAPI 输出流中拼接两首曲目的 PCM。预载未完成或输出格式不兼容时，按常规方式切歌。文件本身的静音会保留。

## 解码验证

在仓库根目录运行以下命令。

- `cargo test --workspace --locked` 覆盖共享核心、标签、章节、Musepack SV8 样本和 MP1 回归测试。MP1 样本由测试直接生成，检查单声道输出的帧数与振幅、立体声的声道分离，以及读到末尾后定位到 500 毫秒的结果。
- `cargo test -p crystune-core ffmpeg_ --locked -- --ignored --nocapture` 需要 FFmpeg。测试会生成并完整解码 14 组参考音频，核对时长、振幅、有限数值和定位。另有测试核对 AAC 的首尾裁剪与跳转结果，并读取 MP3 标签、内嵌封面与 Matroska 附件。
- 设置 `CRYSTUNE_APE_FIXTURE` 指向本机 APE 文件后，运行 `cargo test -p crystune-core external_ape_fixture --locked -- --ignored`。该样本不随源码分发。
- `python3 scripts/check-musepack-rebuild.py` 验证修改 Musepack 头文件会触发原生库重建，随后恢复文件时间戳。在 Windows 上使用 `python`。

各解码组件的版本、许可证及源码见[第三方声明](../THIRD_PARTY_NOTICES.md)。
