param([string]$Version = "0.2.0")

$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$cargoOutput = Join-Path $env:TEMP "crystune-cargo"
$builtCoreLibrary = Join-Path $cargoOutput "release\crystune_core.lib"
$windowsSource = Join-Path $projectRoot "platform\windows"
$windowsBuild = Join-Path $projectRoot "build\windows"
$coreLibrary = Join-Path $windowsBuild "crystune_core.lib"
$cmakeCache = Join-Path $windowsBuild "CMakeCache.txt"
$env:CARGO_TARGET_DIR = $cargoOutput
$env:CMAKE_TOOLCHAIN_FILE = Join-Path $projectRoot "cmake\msvc-static-runtime.cmake"
$env:RUSTFLAGS = "-C target-feature=+crt-static"
$cargoRegistryRoot = if ($env:CARGO_HOME) {
    [IO.Path]::GetFullPath($env:CARGO_HOME)
} else {
    Join-Path ([Environment]::GetFolderPath("UserProfile")) ".cargo"
}
$rustBuildFlags = @("-C", "target-feature=+crt-static")
foreach ($mapping in @(
    @{ From = $projectRoot; To = "crystune" },
    @{ From = $cargoRegistryRoot; To = "cargo" }
)) {
    foreach ($prefix in @($mapping.From, $mapping.From.Replace('\', '/')) | Select-Object -Unique) {
        $rustBuildFlags += "--remap-path-prefix=$prefix=$($mapping.To)"
    }
}
$env:CARGO_ENCODED_RUSTFLAGS = $rustBuildFlags -join [char]31
$nativeToolchainHash = (Get-FileHash -LiteralPath $env:CMAKE_TOOLCHAIN_FILE).Hash
$nativeToolchainStamp = Join-Path $cargoOutput "crystune-native-toolchain.sha256"

if (Test-Path -LiteralPath $cmakeCache -PathType Leaf) {
    $cachedSourceLine = Get-Content -LiteralPath $cmakeCache |
        Where-Object { $_.StartsWith("CMAKE_HOME_DIRECTORY:INTERNAL=") } |
        Select-Object -First 1
    $cachedSource = if ($cachedSourceLine) {
        $cachedSourceLine.Substring("CMAKE_HOME_DIRECTORY:INTERNAL=".Length)
    } else {
        ""
    }
    $expectedSource = [IO.Path]::GetFullPath($windowsSource)
    $sourceMatches = $cachedSource -and
        [IO.Path]::GetFullPath($cachedSource).Equals(
            $expectedSource,
            [StringComparison]::OrdinalIgnoreCase
        )

    if (-not $sourceMatches) {
        $expectedBuildPrefix = [IO.Path]::GetFullPath((Join-Path $projectRoot "build")).TrimEnd('\') + '\'
        $resolvedWindowsBuild = [IO.Path]::GetFullPath($windowsBuild)
        if (-not $resolvedWindowsBuild.StartsWith(
            $expectedBuildPrefix,
            [StringComparison]::OrdinalIgnoreCase
        )) {
            throw "Refusing to reset native build directory outside project build root: $resolvedWindowsBuild"
        }
        Remove-Item -LiteralPath $resolvedWindowsBuild -Recurse -Force
    }
}

Push-Location $projectRoot
try {
    if (-not (Test-Path -LiteralPath $nativeToolchainStamp -PathType Leaf) -or
        [IO.File]::ReadAllText($nativeToolchainStamp).Trim() -ne $nativeToolchainHash) {
        cargo clean -p opusic-sys
        if ($LASTEXITCODE -ne 0) { throw "Refreshing debug native dependency cache failed" }
        cargo clean -p opusic-sys --release
        if ($LASTEXITCODE -ne 0) { throw "Refreshing release native dependency cache failed" }
    }
    cargo test --workspace --locked
    if ($LASTEXITCODE -ne 0) { throw "cargo test failed" }
    cargo build --workspace --release --locked
    if ($LASTEXITCODE -ne 0) { throw "cargo build failed" }
    # Exercise the optimized native decoders too. MSVC intrinsics and the
    # bundled C sources can behave differently in the release profile.
    cargo test --workspace --release --locked --lib
    if ($LASTEXITCODE -ne 0) { throw "Release decoder tests failed" }
    [IO.File]::WriteAllText($nativeToolchainStamp, $nativeToolchainHash, [Text.UTF8Encoding]::new($false))
    New-Item -ItemType Directory -Force -Path $windowsBuild | Out-Null
    if (-not (Test-Path -LiteralPath $coreLibrary -PathType Leaf) -or
        (Get-FileHash -LiteralPath $builtCoreLibrary).Hash -ne
        (Get-FileHash -LiteralPath $coreLibrary).Hash) {
        Copy-Item -LiteralPath $builtCoreLibrary -Destination $coreLibrary -Force
        (Get-Item -LiteralPath $coreLibrary).LastWriteTimeUtc = [DateTime]::UtcNow
    }
    cmake -S $windowsSource -B $windowsBuild -A x64 "-DCRYSTUNE_CORE_LIB=$coreLibrary" "-DCRYSTUNE_VERSION=$Version"
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    cmake --build $windowsBuild --config Release
    if ($LASTEXITCODE -ne 0) { throw "Windows build failed" }
    ctest --test-dir $windowsBuild -C Release --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw "Windows tests failed" }
    Write-Output (Join-Path $projectRoot "build\windows\Release\crystune.exe")
}
finally {
    Pop-Location
}
