#requires -Version 7.5
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][ValidateSet('stable', 'preview')][string]$Channel,
    [switch]$VerifyOnly,
    [string]$LocalKeyName
)

$ErrorActionPreference = 'Stop'
$ErrorView = 'NormalView'
if ($Version.Length -gt 64 -or $Version -cnotmatch '\A(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?\z') {
    throw 'Invalid update version'
}
$components = $Matches
foreach ($i in 1..3) {
    if ([uint64]$components[$i] -gt 65535) { throw 'Invalid Windows version' }
}
if ($Channel -cnotin 'stable', 'preview' -or ($components[4] -and $Channel -cne 'preview') -or
    $Version.EndsWith('-') -or $components[4] -cmatch '(^|\.)0[0-9]+(\.|$)') {
    throw 'Invalid update channel or suffix'
}

if ($VerifyOnly -and $LocalKeyName) { throw 'Do not supply LocalKeyName when verifying' }
if (!$VerifyOnly) {
    if ([string]::IsNullOrWhiteSpace($LocalKeyName)) { throw 'LocalKeyName is required for signing' }
    if (!$IsWindows -or $env:GITHUB_ACTIONS -or $env:CI) { throw 'Signing requires a local Windows user key' }
}

# Derive every signed field from the artifact or a checked release input.
# Local packages and CI builds without publishing permission never need a key.
$name = "Crystune-$Version-windows-x64.zip"
$file = Get-Item -LiteralPath $Archive -Force
if ($file.Name -cne $name -or $file.PSIsContainer -or
    ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
    $file.Length -lt 1 -or $file.Length -gt 32MB) { throw 'Invalid Windows release archive' }
$sha = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
$checksumFile = Get-Item -LiteralPath ($file.FullName + '.sha256') -Force
if ($checksumFile.PSIsContainer -or $checksumFile.Length -gt 512 -or
    ($checksumFile.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw 'Invalid checksum file'
}
$checksum = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($checksumFile.FullName))
if ($checksum -cne "$sha  $name`n" -and $checksum -cne "$sha  $name`r`n") {
    throw 'Checksum does not match the archive'
}
$record = @('Crystune update v1', 'MitsukiJoe/Crystune', 'windows-x64', $Channel,
            $Version, $name, $file.Length.ToString([Globalization.CultureInfo]::InvariantCulture),
            $sha, '') -join "`n"
$message = [Text.Encoding]::ASCII.GetBytes($record)
$pinPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'platform/windows/UpdatePublicKey.hex'
$pin = [IO.File]::ReadAllText($pinPath).Trim()
if ($pin -cnotmatch '\A[a-f0-9]{128}\z') { throw 'Invalid P-256 public key' }
$public = [Security.Cryptography.ECParameters]::new()
$public.Curve = [Security.Cryptography.ECCurve+NamedCurves]::nistP256
$point = [Security.Cryptography.ECPoint]::new()
$point.X = [Convert]::FromHexString($pin.Substring(0, 64))
$point.Y = [Convert]::FromHexString($pin.Substring(64))
$public.Q = $point
$verifier = [Security.Cryptography.ECDsa]::Create($public)
$format = [Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation
$algorithm = [Security.Cryptography.HashAlgorithmName]::SHA256
$signaturePath = $file.FullName + '.sig'
$signer = $null
$key = $null
try {
    if ($VerifyOnly) {
        $sigFile = Get-Item -LiteralPath $signaturePath -Force
        if ($sigFile.PSIsContainer -or $sigFile.Length -ne 64 -or
            ($sigFile.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Invalid signature file'
        }
        $signature = [IO.File]::ReadAllBytes($signaturePath)
    } else {
        # The private key stays in the local Windows key store. Check the
        # public point before requesting any signing operation from CNG.
        $key = [Security.Cryptography.CngKey]::Open($LocalKeyName)
        $signer = [Security.Cryptography.ECDsaCng]::new($key)
        $q = $signer.ExportParameters($false).Q
        if (([Convert]::ToHexString($q.X) + [Convert]::ToHexString($q.Y)) -ine $pin) {
            throw 'Local signing key does not match the pinned key'
        }
        $signature = $signer.SignData($message, $algorithm, $format)
    }
    if ($signature.Length -ne 64 -or !$verifier.VerifyData($message, $signature, $algorithm, $format)) {
        throw 'The update signature does not match the pinned key and release'
    }
    if (!$VerifyOnly) {
        # Refuse to overwrite any existing file, including a stale signature.
        if (Test-Path -LiteralPath $signaturePath) { throw 'Signature already exists' }
        $stream = [IO.File]::Open($signaturePath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
        try { $stream.Write($signature, 0, $signature.Length) } finally { $stream.Dispose() }
    }
    Write-Output "Verified $Channel update signature for $name"
} finally {
    if ($signer) { $signer.Dispose() }
    if ($key) { $key.Dispose() }
    $verifier.Dispose()
}
