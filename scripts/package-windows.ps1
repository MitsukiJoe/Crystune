param(
    [string]$Version = "0.2.0",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $PSScriptRoot
$distRoot = Join-Path $projectRoot "dist"
$packageName = "Crystune-$Version-windows-x64"
$packageDirectory = Join-Path $distRoot $packageName
$archive = Join-Path $distRoot "$packageName.zip"
$checksum = "$archive.sha256"

function Resolve-ChildPath {
    param(
        [string]$Path,
        [string]$Parent,
        [string]$Description
    )

    $resolvedParent = [IO.Path]::GetFullPath($Parent).TrimEnd('\') + '\'
    $resolvedPath = [IO.Path]::GetFullPath($Path)
    if (-not $resolvedPath.StartsWith($resolvedParent, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to place $Description outside ${Parent}: $resolvedPath"
    }
    return $resolvedPath
}

if ($Version -cnotmatch '\A[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?\z') {
    throw "Invalid package version: $Version"
}

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot "build-windows.ps1") -Version $Version
    if ($LASTEXITCODE -ne 0) { throw "Windows build failed" }
}

$executable = Join-Path $projectRoot "build\windows\Release\crystune.exe"
if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "Missing release executable: $executable"
}

if ([Diagnostics.FileVersionInfo]::GetVersionInfo($executable).ProductVersion -cne $Version) {
    throw "Executable version does not match package version $Version. Rebuild without -SkipBuild."
}
$executableBytes = [IO.File]::ReadAllBytes($executable)
$executableStrings = @(
    [Text.Encoding]::UTF8.GetString($executableBytes),
    [Text.Encoding]::Unicode.GetString($executableBytes)
)
if ($executableBytes.Length -gt 1) {
    $executableStrings += [Text.Encoding]::Unicode.GetString(
        $executableBytes, 1, $executableBytes.Length - 1
    )
}
$privateRoots = @($projectRoot, [Environment]::GetFolderPath("UserProfile"), $env:CARGO_HOME) |
    Where-Object { -not [string]::IsNullOrWhiteSpace($_) }
foreach ($root in $privateRoots) {
    foreach ($prefix in @($root, $root.Replace('\', '/')) | Select-Object -Unique) {
        foreach ($content in $executableStrings) {
            if ($content.IndexOf($prefix, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                throw "Release executable contains a private build path; rebuild with path remapping."
            }
        }
    }
}

$resolvedPackageDirectory = Resolve-ChildPath $packageDirectory $distRoot "package directory"
$resolvedArchive = Resolve-ChildPath $archive $distRoot "package archive"
$resolvedChecksum = Resolve-ChildPath $checksum $distRoot "package checksum"

foreach ($path in @($distRoot, $resolvedPackageDirectory, $resolvedArchive, $resolvedChecksum)) {
    $item = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
    if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing linked package output: $path"
    }
    if ($item -and ($item.PSIsContainer -ne ($path -in @($distRoot, $resolvedPackageDirectory)))) {
        throw "Unexpected type of package output: $path"
    }
}

$publicFiles = @(
    @{ Source = $executable; Relative = "Crystune.exe" },
    @{ Source = (Join-Path $projectRoot "README.md"); Relative = "README.md" },
    @{ Source = (Join-Path $projectRoot "README.en.md"); Relative = "README.en.md" },
    @{ Source = (Join-Path $projectRoot "LICENSE"); Relative = "LICENSE" },
    @{ Source = (Join-Path $projectRoot "THIRD_PARTY_NOTICES.md"); Relative = "THIRD_PARTY_NOTICES.md" },
    @{ Source = (Join-Path $projectRoot "docs\codec-matrix.md"); Relative = "docs\codec-matrix.md" },
    @{ Source = (Join-Path $projectRoot "docs\packaging.md"); Relative = "docs\packaging.md" },
    @{ Source = (Join-Path $projectRoot "docs\release-notes.md"); Relative = "docs\release-notes.md" },
    @{ Source = (Join-Path $projectRoot "docs\windows-queue-zh.webp"); Relative = "docs\windows-queue-zh.webp" },
    @{ Source = (Join-Path $projectRoot "docs\windows-queue-en.webp"); Relative = "docs\windows-queue-en.webp" },
    @{ Source = (Join-Path $projectRoot "docs\windows-player-zh.webp"); Relative = "docs\windows-player-zh.webp" },
    @{ Source = (Join-Path $projectRoot "docs\windows-player-en.webp"); Relative = "docs\windows-player-en.webp" },
    @{ Source = (Join-Path $projectRoot "docs\windows-mini.webp"); Relative = "docs\windows-mini.webp" },
    @{ Source = (Join-Path $projectRoot "docs\crystune-icon.svg"); Relative = "docs\crystune-icon.svg" },
    @{ Source = (Join-Path $projectRoot "docs\crystune-themes.svg"); Relative = "docs\crystune-themes.svg" },
    @{ Source = (Join-Path $projectRoot "docs\download-zh.svg"); Relative = "docs\download-zh.svg" },
    @{ Source = (Join-Path $projectRoot "docs\download-en.svg"); Relative = "docs\download-en.svg" }
)

foreach ($file in $publicFiles) {
    $item = Get-Item -LiteralPath $file.Source -Force
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected an ordinary public file: $($file.Source)"
    }
}

# Leave the last good package intact if license collection, copying or ZIP
# verification fails. Only stage files from the explicit public list above.
New-Item -ItemType Directory -Force -Path $distRoot | Out-Null
$stage = Join-Path $distRoot (".crystune-windows-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $stage | Out-Null
$keepStage = $false
try {
    $candidate = Join-Path $stage $packageName
    $candidateArchive = Join-Path $stage "$packageName.zip"
    $candidateChecksum = "$candidateArchive.sha256"
    New-Item -ItemType Directory -Path (Join-Path $candidate "docs") -Force | Out-Null
    $sources = Join-Path $candidate "docs\third-party-sources.zip"
    python -B (Join-Path $PSScriptRoot "third_party.py") --sources $sources
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $sources -PathType Leaf)) {
        throw "Third-party checks or source packaging failed"
    }
    foreach ($file in $publicFiles) {
        $destination = Join-Path $candidate $file.Relative
        Copy-Item -LiteralPath $file.Source -Destination $destination
    }

    Compress-Archive -LiteralPath $candidate -DestinationPath $candidateArchive `
        -CompressionLevel Optimal

    # Match names against the allowlist before reading any entry. Removing
    # each name after use also rejects duplicates and unexpected files.
    $expected = @{}
    foreach ($file in $publicFiles) {
        $expected[$file.Relative.Replace('\', '/')] = $file.Source
    }
    $expected["docs/third-party-sources.zip"] = $sources
    $stagedFiles = @(Get-ChildItem -LiteralPath $candidate -Recurse -File -Force)
    if ($stagedFiles.Count -ne $expected.Count) { throw "Unexpected unpacked file count" }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead($candidateArchive)
    try {
        foreach ($item in $zip.Entries) {
            if (-not $item.Name) { continue }
            $name = $item.FullName.Replace('\', '/')
            $prefix = "$packageName/"
            if (-not $name.StartsWith($prefix, [StringComparison]::Ordinal)) {
                throw "Unexpected ZIP path: $name"
            }
            $relative = $name.Substring($prefix.Length)
            if ($relative -cnotin $expected.Keys) { throw "Unexpected ZIP file: $relative" }
            $stream = $item.Open()
            try {
                $zipped = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash
            } finally {
                $stream.Dispose()
            }
            $packed = (Get-FileHash -LiteralPath (Join-Path $candidate $relative)).Hash
            if ($packed -ne $zipped -or $packed -ne (Get-FileHash -LiteralPath $expected[$relative]).Hash) {
                throw "Package bytes differ for $relative"
            }
            $expected.Remove($relative)
        }
        if ($expected.Count) { throw "ZIP is missing $($expected.Keys -join ', ')" }
    } finally {
        $zip.Dispose()
    }
    $hash = (Get-FileHash -LiteralPath $candidateArchive).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText($candidateChecksum, "$hash  $packageName.zip`n", [Text.UTF8Encoding]::new($false))

    if ((Test-Path -LiteralPath $resolvedPackageDirectory) -and
        (Get-ChildItem -LiteralPath $resolvedPackageDirectory -Recurse -Force -Attributes ReparsePoint)) {
        throw "Refusing to replace a package containing links"
    }
    # Windows may deny a rename when the old executable or ZIP is open.
    # Move all three old outputs aside before installing any new ones.
    $backup = Join-Path $stage "previous"
    New-Item -ItemType Directory -Path $backup | Out-Null
    $saved = @()
    $installed = @()
    $outputs = @($resolvedPackageDirectory, $resolvedArchive, $resolvedChecksum)
    try {
        foreach ($path in $outputs) {
            if (Test-Path -LiteralPath $path) {
                Move-Item -LiteralPath $path -Destination $backup
                $saved += $path
            }
        }
        foreach ($path in $outputs) {
            Move-Item -LiteralPath (Join-Path $stage (Split-Path -Leaf $path)) -Destination $path
            $installed += $path
        }
    } catch {
        # If a second I/O error prevents rollback, keep both versions for recovery.
        $keepStage = $true
        foreach ($path in $installed) { Move-Item -LiteralPath $path -Destination $stage }
        foreach ($path in $saved) {
            Move-Item -LiteralPath (Join-Path $backup (Split-Path -Leaf $path)) -Destination $path
        }
        $keepStage = $false
        throw
    }
} finally {
    $cleanup = Resolve-ChildPath $stage $distRoot "private staging directory"
    if ($keepStage) {
        Write-Warning "Recovery files retained in $cleanup"
    } elseif ((Resolve-Path -LiteralPath $cleanup).Path -eq $stage -and
        -not ((Get-Item -LiteralPath $cleanup -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        Remove-Item -LiteralPath $cleanup -Recurse -Force
    }
}

Write-Output $resolvedPackageDirectory
Write-Output $resolvedArchive
Write-Output $resolvedChecksum
