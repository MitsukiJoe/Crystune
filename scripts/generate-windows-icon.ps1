param(
    # 额外把每个变体的 256px 渲染结果写到 build/icon-preview-<key>.png，便于人工核对
    [switch]$Preview
)

$ErrorActionPreference = "Stop"

Add-Type -AssemblyName System.Drawing

# 音符图形来自微软开源 Fluent System Icons（MIT 许可），
# 见 scripts/icon-source/。不再光栅化任何系统字体字形。
$projectRoot = Split-Path -Parent $PSScriptRoot
$assetDirectory = Join-Path $projectRoot "platform\windows\assets"
$macAssetDirectory = Join-Path $projectRoot "platform\macos\assets"
New-Item -ItemType Directory -Force -Path $assetDirectory | Out-Null
New-Item -ItemType Directory -Force -Path $macAssetDirectory | Out-Null

# --- 极简 SVG path 解析（支持 M/L/H/V/C/Z 及其相对形式），够覆盖本项目素材 ---
function ConvertFrom-SvgPathData {
    param([string]$Data)
    $tokens = [regex]::Matches($Data, '[MmLlHhVvCcZz]|-?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?') |
        ForEach-Object { $_.Value }
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $path.FillMode = [System.Drawing.Drawing2D.FillMode]::Winding
    $num = { param($s) [double]::Parse($s, [Globalization.CultureInfo]::InvariantCulture) }
    $i = 0
    $cx = 0.0; $cy = 0.0
    $sx = 0.0; $sy = 0.0
    $cmd = ''
    while ($i -lt $tokens.Count) {
        if ($tokens[$i] -match '^[A-Za-z]$') {
            $cmd = $tokens[$i]; $i++
            if ($cmd -eq 'Z' -or $cmd -eq 'z') {
                $path.CloseFigure()
                $cx = $sx; $cy = $sy
                continue
            }
        }
        $rel = $cmd -cmatch '^[a-z]$'
        switch ($cmd.ToUpperInvariant()) {
            'M' {
                $x = & $num $tokens[$i]; $y = & $num $tokens[$i + 1]; $i += 2
                if ($rel) { $x += $cx; $y += $cy }
                $path.StartFigure()
                $cx = $x; $cy = $y; $sx = $x; $sy = $y
                $cmd = if ($rel) { 'l' } else { 'L' }
            }
            'L' {
                $x = & $num $tokens[$i]; $y = & $num $tokens[$i + 1]; $i += 2
                if ($rel) { $x += $cx; $y += $cy }
                $path.AddLine([single]$cx, [single]$cy, [single]$x, [single]$y)
                $cx = $x; $cy = $y
            }
            'H' {
                $x = & $num $tokens[$i]; $i++
                if ($rel) { $x += $cx }
                $path.AddLine([single]$cx, [single]$cy, [single]$x, [single]$cy)
                $cx = $x
            }
            'V' {
                $y = & $num $tokens[$i]; $i++
                if ($rel) { $y += $cy }
                $path.AddLine([single]$cx, [single]$cy, [single]$cx, [single]$y)
                $cy = $y
            }
            'C' {
                $x1 = & $num $tokens[$i]; $y1 = & $num $tokens[$i + 1]
                $x2 = & $num $tokens[$i + 2]; $y2 = & $num $tokens[$i + 3]
                $x3 = & $num $tokens[$i + 4]; $y3 = & $num $tokens[$i + 5]
                $i += 6
                if ($rel) {
                    $x1 += $cx; $y1 += $cy; $x2 += $cx; $y2 += $cy; $x3 += $cx; $y3 += $cy
                }
                $path.AddBezier([single]$cx, [single]$cy, [single]$x1, [single]$y1,
                    [single]$x2, [single]$y2, [single]$x3, [single]$y3)
                $cx = $x3; $cy = $y3
            }
            default { throw "Unsupported SVG path command: $cmd" }
        }
    }
    return $path
}

function Get-NotePath {
    param([string]$SvgFile)
    [xml]$doc = Get-Content -Raw -Path $SvgFile
    $vb = $doc.svg.viewBox -split '\s+' |
        ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) }
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $path.FillMode = [System.Drawing.Drawing2D.FillMode]::Winding
    foreach ($node in @($doc.svg.path)) {
        $sub = ConvertFrom-SvgPathData $node.d
        $path.AddPath($sub, $false)
        $sub.Dispose()
    }
    return @{ Path = $path; VbX = $vb[0]; VbY = $vb[1]; VbW = $vb[2]; VbH = $vb[3] }
}

# 每个音符的多档尺寸源：16/20px 帧用官方专门调整过几何的小尺寸版
# （相当于手工 hinting），>=24px 帧沿用 24 版。
$note2 = @{
    S16 = Get-NotePath (Join-Path $PSScriptRoot "icon-source\ic_fluent_music_note_2_16_filled.svg")
    S20 = Get-NotePath (Join-Path $PSScriptRoot "icon-source\ic_fluent_music_note_2_20_filled.svg")
    S24 = Get-NotePath (Join-Path $PSScriptRoot "icon-source\ic_fluent_music_note_2_24_filled.svg")
}

# 6 套主题对应的六边形「晶体音符 · Crystal Note」图标变体（a..f = 设置索引 0..5）。
# crystune.ico 为 A（青蓝）水晶：固定绑定 exe 资源 ID 1（桌面/资源管理器图标、加载兜底）以及 macOS .icns。
# 6 个三角晶面：F0=左上顶面 F1=右上顶面 F2=左中面 F3=右中面 F4=左下底面 F5=右下底面。
$variants = @(
    @{
        Key = "a"; File = "crystune.ico"; Note = $note2
        Base = @(30, 148, 214)
        F0 = @(98, 212, 255);  F1 = @(56, 176, 246);  F2 = @(40, 202, 192)
        F3 = @(34, 132, 224);  F4 = @(18, 122, 134);  F5 = @(24, 96, 180)
    },
    @{
        Key = "b"; File = "crystune-variant-b.ico"; Note = $note2
        Base = @(118, 98, 230)
        F0 = @(170, 158, 255); F1 = @(138, 120, 248); F2 = @(126, 138, 248)
        F3 = @(100, 82, 216);  F4 = @(72, 52, 172);   F5 = @(86, 66, 194)
    },
    @{
        Key = "c"; File = "crystune-variant-c.ico"; Note = $note2
        Base = @(216, 112, 72)
        F0 = @(250, 178, 112); F1 = @(238, 142, 88);  F2 = @(232, 124, 92)
        F3 = @(208, 102, 66);  F4 = @(166, 68, 46);   F5 = @(186, 84, 54)
    },
    @{
        Key = "d"; File = "crystune-variant-d.ico"; Note = $note2
        Base = @(84, 110, 180)
        F0 = @(138, 166, 232); F1 = @(104, 134, 206); F2 = @(92, 118, 188)
        F3 = @(68, 92, 158);   F4 = @(44, 64, 120);   F5 = @(56, 78, 138)
    },
    @{
        Key = "e"; File = "crystune-variant-e.ico"; Note = $note2
        Base = @(34, 178, 136)
        F0 = @(92, 226, 180);  F1 = @(50, 202, 152);  F2 = @(56, 210, 180)
        F3 = @(26, 168, 124);  F4 = @(14, 124, 94);   F5 = @(20, 144, 106)
    },
    @{
        Key = "f"; File = "crystune-variant-f.ico"; Note = $note2
        Base = @(226, 96, 144)
        F0 = @(255, 172, 198); F1 = @(246, 130, 168); F2 = @(248, 148, 160)
        F3 = @(222, 82, 130);  F4 = @(176, 48, 94);   F5 = @(198, 64, 112)
    }
)

# 96/192 覆盖高 DPI 下资源管理器大图标等视图的实际请求尺寸。
$icoSizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 192, 256)
$assetSizes = @(16, 20, 24, 32, 40, 48, 64, 96, 128, 192, 256, 512, 1024)

function New-SolidColor([int[]]$Rgb, [int]$Alpha = 255) {
    return [System.Drawing.Color]::FromArgb($Alpha, $Rgb[0], $Rgb[1], $Rgb[2])
}

# 在指定画布尺寸上绘制一帧「晶体音符」图标（供直接输出或 2x 超采样后再缩回）。
function Invoke-RenderIconFrame {
    param(
        $Variant,
        [int]$CanvasSize,
        [int]$LogicalSize
    )
    $bitmap = [System.Drawing.Bitmap]::new($CanvasSize, $CanvasSize,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::Half
    $graphics.Clear([System.Drawing.Color]::Transparent)

    $cx = $CanvasSize / 2.0
    $cy = $CanvasSize / 2.0
    $hexR = $CanvasSize * $(if ($LogicalSize -le 48) { 0.465 } else { 0.455 })
    $dx = $hexR * [Math]::Sqrt(3.0) / 2.0
    $dy = $hexR * 0.5

    $ptT  = [System.Drawing.PointF]::new([single]$cx, [single]($cy - $hexR))
    $ptUR = [System.Drawing.PointF]::new([single]($cx + $dx), [single]($cy - $dy))
    $ptLR = [System.Drawing.PointF]::new([single]($cx + $dx), [single]($cy + $dy))
    $ptB  = [System.Drawing.PointF]::new([single]$cx, [single]($cy + $hexR))
    $ptLL = [System.Drawing.PointF]::new([single]($cx - $dx), [single]($cy + $dy))
    $ptUL = [System.Drawing.PointF]::new([single]($cx - $dx), [single]($cy - $dy))
    $ptC  = [System.Drawing.PointF]::new([single]$cx, [single]$cy)

    $hexPath = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $hexPath.AddPolygon([System.Drawing.PointF[]]@($ptT, $ptUR, $ptLR, $ptB, $ptLL, $ptUL))
    $hexPath.CloseFigure()

    # 先填 Base 实底消除晶面内接缝隙的抗锯齿背景渗透
    $baseBrush = [System.Drawing.SolidBrush]::new((New-SolidColor $Variant.Base))
    $graphics.FillPath($baseBrush, $hexPath)
    $baseBrush.Dispose()

    $oldClip = $graphics.Clip
    $graphics.SetClip($hexPath)

    $facets = @(
        @{ Pts = @($ptT,  $ptUL, $ptC); Rgb = $Variant.F0 },
        @{ Pts = @($ptT,  $ptUR, $ptC); Rgb = $Variant.F1 },
        @{ Pts = @($ptUL, $ptLL, $ptC); Rgb = $Variant.F2 },
        @{ Pts = @($ptUR, $ptLR, $ptC); Rgb = $Variant.F3 },
        @{ Pts = @($ptLL, $ptB,  $ptC); Rgb = $Variant.F4 },
        @{ Pts = @($ptLR, $ptB,  $ptC); Rgb = $Variant.F5 }
    )
    foreach ($facet in $facets) {
        $fBrush = [System.Drawing.SolidBrush]::new((New-SolidColor $facet.Rgb))
        $graphics.FillPolygon($fBrush, [System.Drawing.PointF[]]$facet.Pts)
        $fBrush.Dispose()
    }

    # 细腻的内斜切棱边高光/暗边，保证晶体在浅/深桌面及任务栏上都有清晰边界
    $hexBounds = [System.Drawing.RectangleF]::new(
        [single]($cx - $dx - 1.0), [single]($cy - $hexR - 1.0),
        [single]($dx * 2.0 + 2.0), [single]($hexR * 2.0 + 2.0))
    $rimGrad = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
        $hexBounds,
        [System.Drawing.Color]::FromArgb(84, 255, 255, 255),
        [System.Drawing.Color]::FromArgb(52, 8, 12, 20),
        45)
    $rimWidth = [single][Math]::Max(1.2, $CanvasSize * 0.024)
    $rimPen = [System.Drawing.Pen]::new($rimGrad, $rimWidth)
    $rimPen.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $graphics.DrawPath($rimPen, $hexPath)
    $rimPen.Dispose()
    $rimGrad.Dispose()

    $graphics.Clip = $oldClip
    $oldClip.Dispose()

    $noteSet = $Variant.Note
    $note = if ($LogicalSize -le 16 -and $noteSet.S16) { $noteSet.S16 }
            elseif ($LogicalSize -le 20) { $noteSet.S20 }
            else { $noteSet.S24 }
    $noteFill = if ($LogicalSize -le 24) { 0.50 } else { 0.47 }
    $noteAlpha = if ($LogicalSize -le 48) { 255 } else { 250 }
    $noteScale = ($CanvasSize * $noteFill) / $note.VbW
    $tx = $cx - ($note.VbX + $note.VbW / 2.0) * $noteScale
    $ty = $cy + $hexR * 0.015 - ($note.VbY + $note.VbH / 2.0) * $noteScale

    if ($LogicalSize -ge 32) {
        $shadowOffset = $CanvasSize * 0.018
        $shadowMat = [System.Drawing.Drawing2D.Matrix]::new(
            [single]$noteScale, 0, 0, [single]$noteScale, [single]$tx, [single]($ty + $shadowOffset))
        $shadowNote = $note.Path.Clone()
        $shadowNote.Transform($shadowMat)
        $shadowBrush = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::FromArgb(42, 0, 0, 0))
        $graphics.FillPath($shadowBrush, $shadowNote)
        $shadowBrush.Dispose()
        $shadowNote.Dispose()
        $shadowMat.Dispose()
    }

    $matrix = [System.Drawing.Drawing2D.Matrix]::new(
        [single]$noteScale, 0, 0, [single]$noteScale, [single]$tx, [single]$ty)
    $scaledNote = $note.Path.Clone()
    $scaledNote.Transform($matrix)
    $noteBrush = [System.Drawing.SolidBrush]::new(
        [System.Drawing.Color]::FromArgb($noteAlpha, 255, 255, 255))
    $graphics.FillPath($noteBrush, $scaledNote)

    $noteBrush.Dispose()
    $scaledNote.Dispose()
    $matrix.Dispose()
    $hexPath.Dispose()
    $graphics.Dispose()
    return $bitmap
}

function ConvertTo-VariantPngs {
    param($Variant)
    $pngBySize = @{}
    foreach ($size in $assetSizes) {
        # ≤48：2× 渲染再高质量缩回，减轻 Explorer 小图标发糊。
        $useSupersample = $size -le 48
        $canvasSize = if ($useSupersample) { $size * 2 } else { $size }
        $hiRes = Invoke-RenderIconFrame -Variant $Variant -CanvasSize $canvasSize -LogicalSize $size
        if ($useSupersample) {
            $bitmap = [System.Drawing.Bitmap]::new($size, $size,
                [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
            $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
            $graphics.Clear([System.Drawing.Color]::Transparent)
            $graphics.DrawImage($hiRes, 0, 0, $size, $size)
            $graphics.Dispose()
            $hiRes.Dispose()
        } else {
            $bitmap = $hiRes
        }

        $stream = [System.IO.MemoryStream]::new()
        $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
        $pngBySize[$size] = $stream.ToArray()
        $stream.Dispose()
        $bitmap.Dispose()
    }
    return $pngBySize
}

function Write-IcoFile {
    param([string]$OutputPath, [hashtable]$PngBySize)
    $images = New-Object System.Collections.Generic.List[byte[]]
    foreach ($size in $icoSizes) { $images.Add($PngBySize[$size]) }
    $file = [System.IO.File]::Create($OutputPath)
    $writer = [System.IO.BinaryWriter]::new($file)
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$icoSizes.Count)
    $offset = 6 + 16 * $icoSizes.Count
    for ($index = 0; $index -lt $icoSizes.Count; $index++) {
        $size = $icoSizes[$index]
        $writer.Write([byte]$(if ($size -eq 256) { 0 } else { $size }))
        $writer.Write([byte]$(if ($size -eq 256) { 0 } else { $size }))
        $writer.Write([byte]0)
        $writer.Write([byte]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$images[$index].Length)
        $writer.Write([uint32]$offset)
        $offset += $images[$index].Length
    }
    foreach ($image in $images) { $writer.Write($image) }
    $writer.Dispose()
    $file.Dispose()
}

function Write-BigEndianUInt32([System.IO.BinaryWriter]$Writer, [uint32]$Value) {
    $Writer.Write([byte](($Value -shr 24) -band 0xff))
    $Writer.Write([byte](($Value -shr 16) -band 0xff))
    $Writer.Write([byte](($Value -shr 8) -band 0xff))
    $Writer.Write([byte]($Value -band 0xff))
}

function Write-IcnsFile {
    param([string]$OutputPath, [hashtable]$PngBySize)
    $icnsEntries = @(
        @{ Type = "icp4"; Size = 16 },
        @{ Type = "icp5"; Size = 32 },
        @{ Type = "icp6"; Size = 64 },
        @{ Type = "ic07"; Size = 128 },
        @{ Type = "ic08"; Size = 256 },
        @{ Type = "ic09"; Size = 512 },
        @{ Type = "ic10"; Size = 1024 }
    )
    $icnsLength = 8
    foreach ($entry in $icnsEntries) { $icnsLength += 8 + $PngBySize[$entry.Size].Length }
    $icnsFile = [System.IO.File]::Create($OutputPath)
    $icnsWriter = [System.IO.BinaryWriter]::new($icnsFile)
    $icnsWriter.Write([Text.Encoding]::ASCII.GetBytes("icns"))
    Write-BigEndianUInt32 $icnsWriter $icnsLength
    foreach ($entry in $icnsEntries) {
        $png = $PngBySize[$entry.Size]
        $icnsWriter.Write([Text.Encoding]::ASCII.GetBytes($entry.Type))
        Write-BigEndianUInt32 $icnsWriter (8 + $png.Length)
        $icnsWriter.Write($png)
    }
    $icnsWriter.Dispose()
    $icnsFile.Dispose()
}

$macOutputPath = Join-Path $macAssetDirectory "Crystune.icns"
$previewDirectory = Join-Path $projectRoot "build"
if ($Preview) { New-Item -ItemType Directory -Force -Path $previewDirectory | Out-Null }

# 删除旧命名的 variant-a（现已改为 variant-b）
$legacyVariantA = Join-Path $assetDirectory "crystune-variant-a.ico"
if (Test-Path $legacyVariantA) { Remove-Item -Force $legacyVariantA }

foreach ($variant in $variants) {
    $pngBySize = ConvertTo-VariantPngs $variant
    $outputPath = Join-Path $assetDirectory $variant.File
    Write-IcoFile -OutputPath $outputPath -PngBySize $pngBySize
    Write-Output $outputPath

    if ($variant.Key -eq "a") {
        Write-IcnsFile -OutputPath $macOutputPath -PngBySize $pngBySize
        Write-Output $macOutputPath
    }
    if ($Preview) {
        $previewPath = Join-Path $previewDirectory ("icon-preview-" + $variant.Key + ".png")
        [System.IO.File]::WriteAllBytes($previewPath, $pngBySize[256])
        Write-Output $previewPath
    }
}

foreach ($key in $note2.Keys) {
    if ($note2[$key]) { $note2[$key].Path.Dispose() }
}
