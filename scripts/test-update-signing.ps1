#requires -Version 7.5
# Exercise verification on every platform. Only a local Windows run creates a
# disposable named key, never the application's signing key.
$ErrorActionPreference = 'Stop'
$dir = [IO.Directory]::CreateTempSubdirectory('crystune-sign-')
$key = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve+NamedCurves]::nistP256)
$oldCi = $env:CI
$temporaryKey = $null
function Assert-SigningRejected {
    param([scriptblock]$Operation, [string]$Expected)
    try {
        & $Operation | Out-Null
    } catch {
        if ($_.Exception.Message -like "*$Expected*") { return }
        throw
    }
    throw "Signing check should have failed ($Expected)"
}
try {
    $scripts = $dir.CreateSubdirectory('scripts')
    $windows = $dir.CreateSubdirectory('platform/windows')
    $script = Join-Path $scripts.FullName 'sign-update.ps1'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'sign-update.ps1') -Destination $script
    $pin = Join-Path $windows.FullName 'UpdatePublicKey.hex'
    $q = $key.ExportParameters($false).Q
    $testKey = ([Convert]::ToHexString($q.X) + [Convert]::ToHexString($q.Y)).ToLowerInvariant()
    [IO.File]::WriteAllText($pin, $testKey)
    $name = 'Crystune-1.2.3-windows-x64.zip'
    $archive = Join-Path $dir.FullName $name
    [IO.File]::WriteAllBytes($archive, [byte[]]@(97, 98, 99))
    $hash = (Get-FileHash -LiteralPath $archive).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$archive.sha256", "$hash  $name`n")
    $keyName = 'Crystune.Test.' + [guid]::NewGuid().ToString('N')
    Assert-SigningRejected { & $script $archive 1.2.3 stable } 'LocalKeyName'
    Assert-SigningRejected { & $script $archive 1.2.3 stable -VerifyOnly -LocalKeyName $keyName } 'LocalKeyName'
    $env:CI = 'true'
    Assert-SigningRejected { & $script $archive 1.2.3 stable -LocalKeyName $keyName } 'local Windows'
    $env:CI = $oldCi
    if (Test-Path -LiteralPath "$archive.sig") { throw 'Unexpected signature after failure' }
    $message = [Text.Encoding]::ASCII.GetBytes("Crystune update v1`nMitsukiJoe/Crystune`nwindows-x64`nstable`n1.2.3`n$name`n3`n$hash`n")
    $algorithm = [Security.Cryptography.HashAlgorithmName]::SHA256
    if ($IsWindows -and !$oldCi -and !$env:GITHUB_ACTIONS) {
        $temporaryKey = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, $keyName)
        Assert-SigningRejected { & $script $archive 1.2.3 stable -LocalKeyName $keyName } 'pinned key'
        if (Test-Path -LiteralPath "$archive.sig") { throw 'Unexpected signature with wrong key' }
        $key.Dispose()
        $key = [Security.Cryptography.ECDsaCng]::new($temporaryKey)
        $q = $key.ExportParameters($false).Q
        $testKey = ([Convert]::ToHexString($q.X) + [Convert]::ToHexString($q.Y)).ToLowerInvariant()
        [IO.File]::WriteAllText($pin, $testKey)
        & $script $archive 1.2.3 stable -LocalKeyName $keyName
        Assert-SigningRejected { & $script $archive 1.2.3 stable -LocalKeyName $keyName } 'already exists'
    } else {
        [IO.File]::WriteAllBytes("$archive.sig", $key.SignData($message, $algorithm))
    }
    $preview = Join-Path $dir.FullName 'Crystune-1.2.4-rc.1-windows-x64.zip'
    Copy-Item -LiteralPath $archive -Destination $preview
    [IO.File]::WriteAllText("$preview.sha256", "$hash  $([IO.Path]::GetFileName($preview))`r`n")
    $previewRecord = "Crystune update v1`nMitsukiJoe/Crystune`nwindows-x64`npreview`n1.2.4-rc.1`n$([IO.Path]::GetFileName($preview))`n3`n$hash`n"
    [IO.File]::WriteAllBytes("$preview.sig", $key.SignData([Text.Encoding]::ASCII.GetBytes($previewRecord), $algorithm))
    & $script $archive 1.2.3 stable -VerifyOnly
    & $script $preview 1.2.4-rc.1 preview -VerifyOnly
    [IO.File]::WriteAllText("$preview.sha256", 'x' * 513)
    Assert-SigningRejected { & $script $preview 1.2.4-rc.1 preview -VerifyOnly } 'Invalid checksum file'
    $sig = [IO.File]::ReadAllBytes("$archive.sig")
    if (!$key.VerifyData($message, $sig, [Security.Cryptography.HashAlgorithmName]::SHA256)) {
        throw 'Unexpected signature encoding or message'
    }
    Assert-SigningRejected { & $script $archive 1.2.3 preview -VerifyOnly } 'pinned key'
    Assert-SigningRejected { & $script $archive 1.2.3-rc.1 stable -VerifyOnly } 'channel'
    Assert-SigningRejected { & $script $archive 01.2.3 stable -VerifyOnly } 'version'
    $sig[0] = $sig[0] -bxor 1
    [IO.File]::WriteAllBytes("$archive.sig", $sig)
    Assert-SigningRejected { & $script $archive 1.2.3 stable -VerifyOnly } 'pinned key'
    [IO.File]::WriteAllBytes("$archive.sig", $sig[0..62])
    Assert-SigningRejected { & $script $archive 1.2.3 stable -VerifyOnly } 'Invalid signature file'
    [IO.File]::WriteAllBytes($archive, [byte[]]@(1, 2, 3))
    Assert-SigningRejected { & $script $archive 1.2.3 stable -VerifyOnly } 'Checksum'
} finally {
    $env:CI = $oldCi
    $key.Dispose()
    if ($temporaryKey) { $temporaryKey.Delete(); $temporaryKey.Dispose() }
    $temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\', '/')
    if ($dir.Parent.FullName -eq $temp -and $dir.Name.StartsWith('crystune-sign-') -and
        (Resolve-Path -LiteralPath $dir.FullName).Path -eq $dir.FullName -and
        !($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
        !(Get-ChildItem -LiteralPath $dir.FullName -Recurse -Force -Attributes ReparsePoint)) {
        Remove-Item -LiteralPath $dir.FullName -Force -Recurse
    }
}
