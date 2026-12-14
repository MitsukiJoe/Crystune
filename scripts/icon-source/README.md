# 图标源素材

本目录 SVG 均来自微软开源的
[Fluent System Icons](https://github.com/microsoft/fluentui-system-icons)
（MIT 许可，全文见同目录 `LICENSE`），是 `generate-windows-icon.ps1` 生成 `.ico` / `.icns` 时使用的音符矢量源（全部 6 套主题变体 `A–F` 均采用 `music_note_2` 双音符）：

默认变体是 **A 青蓝**（输出为 `platform/windows/assets/crystune.ico` 与
`platform/macos/assets/Crystune.icns`），其中 **C 落日橙** 为界面默认配色搭配。

保留多档官方专门调校几何的小尺寸帧
（相当于手工 hinting，比直接缩放 24px 版锐利）：

| 文件 | viewBox | 用途 |
| --- | --- | --- |
| `ic_fluent_music_note_2_16_filled.svg` | 0 0 16 16 | note2 的 16px 帧 |
| `ic_fluent_music_note_2_20_filled.svg` | 0 0 20 20 | note2 的 20px 帧 |
| `ic_fluent_music_note_2_24_filled.svg` | 0 0 24 24 | note2 的 ≥24px 帧 |

此前版本曾把系统 Segoe Fluent Icons / Segoe MDL2 Assets 字体字形光栅化进图标，
属于专有字体字形的再分发，存在许可风险，因此改为该 MIT 许可的 SVG。
脚本只读取本目录的 SVG，不再依赖任何系统字体。

应用内播放/设置等按钮仍通过 DirectWrite **运行时引用**系统 Segoe 字体字形，
不把字形 bake 进安装包；与应用图标的 MIT SVG 路径是分开的两套。
