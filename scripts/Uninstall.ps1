#Requires -Version 5.1
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$GameDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (Get-Process -Name 'GGST-Win64-Shipping' -ErrorAction SilentlyContinue) {
    throw 'Close Guilty Gear Strive before installing or uninstalling the mod.'
}
$root = (Resolve-Path -LiteralPath $GameDirectory).Path
$bin = $null
foreach ($candidate in @($root, (Join-Path $root 'RED\Binaries\Win64'))) {
    if (Test-Path -LiteralPath (Join-Path $candidate 'GGST-Win64-Shipping.exe') -PathType Leaf) {
        $bin = $candidate
        break
    }
}
if (-not $bin) { throw 'GGST-Win64-Shipping.exe was not found in the supplied game directory.' }
$manifestPath = Join-Path $bin 'scripts\GGSTReplayTakeover.install.json'
if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
    throw 'No owned installation manifest was found. No files were removed.'
}
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.SchemaVersion -ne 1 -or $manifest.InstallDirectory -ne $bin) {
    throw 'The installation manifest does not match this game directory. No files were removed.'
}
$allowed = @('scripts\GGSTReplayTakeover.asi', 'scripts\GGSTReplayTakeover.ini', 'version.dll', 'winmm.dll', 'winhttp.dll', 'xinput1_3.dll', 'xinput1_4.dll', 'xinput9_1_0.dll', 'dsound.dll', 'dxgi.dll', 'd3d11.dll', 'd3d9.dll', 'dinput8.dll')
$seen = @{}
$targets = @()
foreach ($entry in $manifest.Files) {
    if ($entry.RelativePath -notin $allowed -or $seen.ContainsKey($entry.RelativePath) -or $entry.Sha256 -notmatch '^[0-9a-fA-F]{64}$') {
        throw 'Invalid or repeated manifest file entry. No files were removed.'
    }
    $seen[$entry.RelativePath] = $true
    $target = Join-Path $bin $entry.RelativePath
    if (Test-Path -LiteralPath $target) {
        if (-not (Test-Path -LiteralPath $target -PathType Leaf) -or (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $entry.Sha256) {
            throw "Installed file changed: $target. Back up your changes and resolve this file manually. No files were removed."
        }
        $targets += [pscustomobject]@{ Path = $target; Sha256 = $entry.Sha256 }
    }
}
if (-not $seen.ContainsKey('scripts\GGSTReplayTakeover.asi') -or -not $seen.ContainsKey('scripts\GGSTReplayTakeover.ini')) {
    throw 'The manifest is missing required owned files. No files were removed.'
}
# All paths are validated before deletion. Recheck each hash at the moment of removal.
foreach ($target in $targets) {
    if ((Get-FileHash -LiteralPath $target.Path -Algorithm SHA256).Hash -ne $target.Sha256) {
        throw "A file changed during uninstall: $($target.Path). Remaining files were preserved."
    }
    Remove-Item -LiteralPath $target.Path
}
Remove-Item -LiteralPath $manifestPath
Write-Output 'Removed the unchanged files owned by GGST Replay Takeover. Existing loaders, other mods, and logs were preserved.'
