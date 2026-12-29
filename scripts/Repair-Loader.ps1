#Requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$GameDirectory,
    [string]$LoaderName = 'Auto'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PeImports.ps1')

function Assert-RepairGameStopped {
    if (Get-Process -Name 'GGST-Win64-Shipping' -ErrorAction SilentlyContinue) {
        throw 'Close Guilty Gear Strive before repairing the loader. No files were changed.'
    }
}

function Get-RepairGameBin([string]$Directory) {
    $root = (Resolve-Path -LiteralPath $Directory).Path
    foreach ($candidate in @($root, (Join-Path $root 'RED\Binaries\Win64'))) {
        if (Test-Path -LiteralPath (Join-Path $candidate 'GGST-Win64-Shipping.exe') -PathType Leaf) {
            return $candidate
        }
    }
    throw 'GGST-Win64-Shipping.exe was not found. Supply the Steam game folder or RED\Binaries\Win64.'
}

function Get-RepairSha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Assert-RepairOwnedFile([string]$Path, [string]$Hash) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if (-not $item -or $item.PSIsContainer -or
        ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0 -or
        (Get-RepairSha256 $Path) -ne $Hash) {
        throw "An owned file changed, is missing, or is a link: $Path. No files were changed."
    }
}

function Get-RepairJsonString([string]$Token) {
    # Wrapping the token in an array works with Windows PowerShell 5.1 as well
    # as PowerShell 7 and decodes JSON escapes without changing the source text.
    $decoded = @(('[' + $Token + ']') | ConvertFrom-Json)
    return [string]$decoded[0]
}

function Get-RepairPathToken([string]$Json, [int]$FileIndex, [string]$Expected) {
    # Locate the single Files[index].RelativePath value lexically. Replacing only
    # that string preserves other properties, timestamps, numeric values, JSON
    # escapes, and formatting instead of round-tripping them through serializers.
    $tokens = [regex]::Matches($Json, '"(?:\\.|[^"\\])*"|[{}\[\]:,]')
    $depth = 0
    $arrayIndex = -1
    for ($index = 0; $index -lt $tokens.Count; $index++) {
        $value = $tokens[$index].Value
        if ($depth -eq 1 -and $value.StartsWith('"') -and
            (Get-RepairJsonString $value) -ieq 'Files' -and
            $index + 2 -lt $tokens.Count -and $tokens[$index + 1].Value -eq ':' -and
            $tokens[$index + 2].Value -eq '[') {
            if ($arrayIndex -ne -1) { throw 'Invalid manifest: repeated Files property.' }
            $arrayIndex = $index + 2
        }
        if ($value -eq '{' -or $value -eq '[') { $depth++ }
        elseif ($value -eq '}' -or $value -eq ']') { $depth-- }
    }
    if ($arrayIndex -lt 0) { throw 'Invalid manifest: Files must be an array.' }
    $depth = 1
    $entryIndex = 0
    $found = $null
    for ($index = $arrayIndex + 1; $index -lt $tokens.Count; $index++) {
        $value = $tokens[$index].Value
        if ($depth -eq 1 -and $value -eq ']') { break }
        if ($depth -eq 1 -and $value -eq ',') { $entryIndex++ }
        if ($depth -eq 2 -and $entryIndex -eq $FileIndex -and $value.StartsWith('"') -and
            (Get-RepairJsonString $value) -ieq 'RelativePath' -and
            $index + 2 -lt $tokens.Count -and $tokens[$index + 1].Value -eq ':' -and
            $tokens[$index + 2].Value.StartsWith('"')) {
            if ($found) { throw 'Invalid manifest: repeated RelativePath property.' }
            $found = $tokens[$index + 2]
        }
        if ($value -eq '{' -or $value -eq '[') { $depth++ }
        elseif ($value -eq '}' -or $value -eq ']') { $depth-- }
    }
    if (-not $found -or (Get-RepairJsonString $found.Value) -ine $Expected) {
        throw 'Invalid manifest: the owned loader path cannot be located unambiguously.'
    }
    return $found
}

Assert-RepairGameStopped
$bin = Get-RepairGameBin $GameDirectory
$executable = Join-Path $bin 'GGST-Win64-Shipping.exe'
$manifestPath = Join-Path $bin 'scripts\GGSTReplayTakeover.install.json'
$manifestItem = Get-Item -LiteralPath $manifestPath -Force -ErrorAction SilentlyContinue
if (-not $manifestItem -or $manifestItem.PSIsContainer -or
    ($manifestItem.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) {
    throw 'No regular owned installation manifest was found. External/manual loaders are never renamed.'
}
if ($manifestItem.Length -gt 8MB) { throw 'Invalid manifest: the ownership record is unexpectedly large.' }
$originalManifest = [IO.File]::ReadAllBytes($manifestPath)
$snapshotStream = [IO.MemoryStream]::new($originalManifest, $false)
try {
    $originalManifestHash = (Get-FileHash -InputStream $snapshotStream -Algorithm SHA256).Hash
    $snapshotStream.Position = 0
    $reader = [IO.StreamReader]::new($snapshotStream, [Text.Encoding]::UTF8, $true)
    try { $manifestText = $reader.ReadToEnd() } finally { $reader.Dispose() }
}
finally { $snapshotStream.Dispose() }
$manifest = $manifestText | ConvertFrom-Json
if ($manifest -isnot [pscustomobject] -or
    -not $manifest.PSObject.Properties['SchemaVersion'] -or
    ($manifest.SchemaVersion -isnot [int] -and $manifest.SchemaVersion -isnot [long]) -or
    $manifest.SchemaVersion -ne 1 -or
    -not $manifest.PSObject.Properties['InstallDirectory'] -or
    $manifest.InstallDirectory -isnot [string] -or
    -not [string]::Equals($manifest.InstallDirectory, $bin, [StringComparison]::OrdinalIgnoreCase) -or
    -not $manifest.PSObject.Properties['Files'] -or $manifest.Files -isnot [array]) {
    throw 'Invalid manifest: schema, game directory, or Files array does not match this installation.'
}

$supported = @('version.dll', 'winmm.dll', 'winhttp.dll', 'xinput1_3.dll', 'xinput1_4.dll',
    'xinput9_1_0.dll', 'dsound.dll', 'dxgi.dll', 'd3d11.dll', 'd3d9.dll', 'dinput8.dll')
$allowed = @('scripts\GGSTReplayTakeover.asi', 'scripts\GGSTReplayTakeover.ini') + $supported
$seen = @{}
$ownedLoader = $null
$ownedLoaderIndex = -1
for ($index = 0; $index -lt $manifest.Files.Count; $index++) {
    $entry = $manifest.Files[$index]
    if ($entry -isnot [pscustomobject] -or -not $entry.PSObject.Properties['RelativePath'] -or
        -not $entry.PSObject.Properties['Sha256'] -or $entry.RelativePath -isnot [string] -or
        $entry.Sha256 -isnot [string] -or $entry.RelativePath -notin $allowed -or
        $seen.ContainsKey($entry.RelativePath) -or $entry.Sha256 -notmatch '^[0-9a-fA-F]{64}$') {
        throw 'Invalid manifest: unexpected path, duplicate entry, or malformed SHA256. No files were changed.'
    }
    $seen[$entry.RelativePath] = $true
    Assert-RepairOwnedFile (Join-Path $bin $entry.RelativePath) $entry.Sha256
    if ($entry.RelativePath -in $supported) {
        if ($ownedLoader) { throw 'Invalid manifest: more than one loader DLL is owned. No files were changed.' }
        $ownedLoader = $entry
        $ownedLoaderIndex = $index
    }
}
if (-not $seen.ContainsKey('scripts\GGSTReplayTakeover.asi') -or
    -not $seen.ContainsKey('scripts\GGSTReplayTakeover.ini')) {
    throw 'Invalid manifest: required owned ASI and INI entries are missing. No files were changed.'
}
if (-not $ownedLoader) {
    throw 'No manifest-owned loader DLL was found. External/manual loaders are never renamed.'
}

$imports = @(Get-PeImportedLibraries -Path $executable -DirectOnly)
$candidates = @($supported | Where-Object { $_ -in $imports })
if ($candidates.Count -eq 0) {
    throw ('No supported Ultimate ASI Loader proxy appears in the executable direct imports. No fallback was guessed. Observed direct imports: ' + ($imports -join ', '))
}
if ($LoaderName -ieq 'Auto') { $chosen = $candidates[0] }
else {
    $chosen = $LoaderName.ToLowerInvariant()
    if ($chosen -notin $supported -or $chosen -notin $candidates) {
        throw ('LoaderName must be a supported proxy present in the actual executable direct imports. Available choices: ' + ($candidates -join ', '))
    }
}
$source = Join-Path $bin $ownedLoader.RelativePath
$destination = Join-Path $bin $chosen
if ($ownedLoader.RelativePath -ieq $chosen) {
    Write-Output "The unchanged owned loader is already installed as imported proxy $chosen. No files were changed."
    Write-Output 'Native executable approval and hook restrictions are unchanged.'
    return
}
if (Test-Path -LiteralPath $destination) {
    throw "Refusing to replace an existing destination: $destination. External/manual DLLs are never modified."
}

$token = Get-RepairPathToken $manifestText $ownedLoaderIndex $ownedLoader.RelativePath
$updatedText = $manifestText.Substring(0, $token.Index) + '"' + $chosen + '"' +
    $manifestText.Substring($token.Index + $token.Length)
$updatedManifest = [Text.UTF8Encoding]::new($false).GetBytes($updatedText)
$temporaryManifest = $manifestPath + '.' + [Guid]::NewGuid().ToString('N') + '.tmp'
$backupManifest = $manifestPath + '.' + [Guid]::NewGuid().ToString('N') + '.rollback'
$moved = $false
$updatedHash = $null
try {
    $stream = [IO.File]::Open($temporaryManifest, [IO.FileMode]::CreateNew)
    try { $stream.Write($updatedManifest, 0, $updatedManifest.Length) } finally { $stream.Dispose() }
    $updatedHash = Get-RepairSha256 $temporaryManifest
    $stream = [IO.File]::Open($backupManifest, [IO.FileMode]::CreateNew)
    try { $stream.Write($originalManifest, 0, $originalManifest.Length) } finally { $stream.Dispose() }
    if ((Get-RepairSha256 $backupManifest) -ne $originalManifestHash) { throw 'Original manifest backup verification failed.' }
    Assert-RepairGameStopped
    if ((Get-RepairSha256 $manifestPath) -ne $originalManifestHash) {
        throw 'The ownership manifest changed during validation.'
    }
    foreach ($entry in $manifest.Files) {
        Assert-RepairOwnedFile (Join-Path $bin $entry.RelativePath) $entry.Sha256
    }
    if (Test-Path -LiteralPath $destination) { throw "The destination appeared during validation: $destination" }
    [IO.File]::Move($source, $destination)
    $moved = $true
    Assert-RepairOwnedFile $destination $ownedLoader.Sha256
    [IO.File]::Replace($temporaryManifest, $manifestPath, [NullString]::Value)
    if ((Get-RepairSha256 $manifestPath) -ne $updatedHash) { throw 'Updated manifest verification failed.' }
    Assert-RepairOwnedFile $destination $ownedLoader.Sha256
}
catch {
    $failure = $_.Exception.Message
    $rollbackErrors = [Collections.Generic.List[string]]::new()
    try {
        $currentHash = Get-RepairSha256 $manifestPath
        if ($updatedHash -and $currentHash -eq $updatedHash) {
            if (-not (Test-Path -LiteralPath $backupManifest -PathType Leaf) -or
                (Get-RepairSha256 $backupManifest) -ne $originalManifestHash) {
                throw 'The original manifest backup is unavailable.'
            }
            [IO.File]::Replace($backupManifest, $manifestPath, [NullString]::Value)
        }
        elseif ($currentHash -ne $originalManifestHash) {
            throw 'The manifest was changed by another operation; it was preserved.'
        }
    }
    catch { $rollbackErrors.Add($_.Exception.Message) }
    if ($moved) {
        try {
            if (Test-Path -LiteralPath $source) { throw 'The original loader path is occupied; it was preserved.' }
            Assert-RepairOwnedFile $destination $ownedLoader.Sha256
            [IO.File]::Move($destination, $source)
        }
        catch { $rollbackErrors.Add($_.Exception.Message) }
    }
    if (Test-Path -LiteralPath $temporaryManifest -PathType Leaf) {
        try {
            if ($updatedHash -and (Get-RepairSha256 $temporaryManifest) -eq $updatedHash) {
                [IO.File]::Delete($temporaryManifest)
            }
        }
        catch { $rollbackErrors.Add($_.Exception.Message) }
    }
    if (Test-Path -LiteralPath $backupManifest -PathType Leaf) {
        try {
            if ((Get-RepairSha256 $manifestPath) -eq $originalManifestHash -and
                (Get-RepairSha256 $backupManifest) -eq $originalManifestHash) {
                [IO.File]::Delete($backupManifest)
            }
        }
        catch { $rollbackErrors.Add($_.Exception.Message) }
    }
    if ($rollbackErrors.Count -gt 0) {
        throw ('Loader repair failed: ' + $failure + ' Rollback needs manual review: ' + ($rollbackErrors -join ' '))
    }
    throw ('Loader repair failed; the original loader and manifest were preserved/restored. ' + $failure)
}
if (Test-Path -LiteralPath $backupManifest -PathType Leaf) {
    try {
        if ((Get-RepairSha256 $backupManifest) -eq $originalManifestHash) { [IO.File]::Delete($backupManifest) }
    }
    catch { Write-Warning "Repair completed, but its original manifest backup remains at $backupManifest" }
}
Write-Output "Moved the unchanged owned loader from $($ownedLoader.RelativePath) to actual imported proxy $chosen."
Write-Output 'Updated only its manifest RelativePath. The ASI, INI, other DLLs, and native hook approval restrictions are unchanged.'
