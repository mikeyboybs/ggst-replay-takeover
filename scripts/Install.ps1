#Requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$GameDirectory,
    [string]$PackageDirectory = (Split-Path -Parent $PSScriptRoot),
    [string]$LoaderPath,
    [switch]$UseExistingAsiLoader,
    [ValidateSet('Auto', 'version.dll', 'winmm.dll', 'winhttp.dll', 'xinput1_3.dll', 'xinput1_4.dll', 'xinput9_1_0.dll', 'dsound.dll', 'dxgi.dll', 'd3d11.dll', 'd3d9.dll', 'dinput8.dll')]
    [string]$LoaderName = 'Auto'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PeImports.ps1')
$loaderAliases = @('version.dll', 'winmm.dll', 'winhttp.dll', 'xinput1_3.dll', 'xinput1_4.dll', 'xinput9_1_0.dll', 'dsound.dll', 'dxgi.dll', 'd3d11.dll', 'd3d9.dll', 'dinput8.dll')

function Get-GameBin([string]$Directory) {
    $root = (Resolve-Path -LiteralPath $Directory).Path
    foreach ($candidate in @($root, (Join-Path $root 'RED\Binaries\Win64'))) {
        if (Test-Path -LiteralPath (Join-Path $candidate 'GGST-Win64-Shipping.exe') -PathType Leaf) {
            return $candidate
        }
    }
    throw 'GGST-Win64-Shipping.exe was not found. Supply the Steam game folder or RED\Binaries\Win64.'
}

function Assert-X64Pe([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $reader = [IO.BinaryReader]::new($stream)
    try {
        if ($stream.Length -lt 64 -or $reader.ReadUInt16() -ne 0x5A4D) {
            throw "Not a Windows PE file: $Path"
        }
        $stream.Position = 0x3C
        $offset = $reader.ReadInt32()
        if ($offset -lt 64 -or $offset -gt ($stream.Length - 6)) {
            throw "Invalid PE header: $Path"
        }
        $stream.Position = $offset
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "An x64 Windows binary is required: $Path"
        }
    }
    finally { $reader.Dispose() }
}

function Assert-GameStopped {
    if (Get-Process -Name 'GGST-Win64-Shipping' -ErrorAction SilentlyContinue) {
        throw 'Close Guilty Gear Strive before installing or uninstalling the mod.'
    }
}

Assert-GameStopped
$bin = Get-GameBin $GameDirectory
$package = (Resolve-Path -LiteralPath $PackageDirectory).Path
$asiSource = Join-Path $package 'GGSTReplayTakeover.asi'
$configSource = Join-Path $package 'config\GGSTReplayTakeover.ini.example'
foreach ($source in @($asiSource, $configSource)) {
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Package file missing: $source. Use the extracted Windows release ZIP."
    }
}
Assert-X64Pe $asiSource
$modDirectory = Join-Path $bin 'scripts'
if ((Test-Path -LiteralPath $modDirectory) -and -not (Test-Path -LiteralPath $modDirectory -PathType Container)) {
    throw "The loader scripts path is not a directory: $modDirectory"
}
$manifestPath = Join-Path $modDirectory 'GGSTReplayTakeover.install.json'
$destinations = @(
    [pscustomobject]@{ RelativePath = 'scripts\GGSTReplayTakeover.asi'; Source = $asiSource },
    [pscustomobject]@{ RelativePath = 'scripts\GGSTReplayTakeover.ini'; Source = $configSource }
)
$imports = @(Get-PeImportedLibraries -Path (Join-Path $bin 'GGST-Win64-Shipping.exe') -DirectOnly)
$candidates = @($loaderAliases | Where-Object { $_ -in $imports })
if ($candidates.Count -eq 0) {
    throw 'No supported ASI loader name occurs in the executable direct imports. No files were copied; collect diagnostics rather than guessing a DLL name.'
}
if ($LoaderName -ne 'Auto' -and $LoaderName -notin $candidates) {
    throw "The executable does not directly import $LoaderName. Available supported names: $($candidates -join ', ')."
}
$selectedLoader = if ($LoaderName -eq 'Auto') { $candidates[0] } else { $LoaderName.ToLowerInvariant() }

if (Test-Path -LiteralPath $manifestPath) {
    $existing = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    if ($existing.SchemaVersion -ne 1 -or $existing.InstallDirectory -ne $bin) {
        throw 'Existing installation manifest is invalid for this game directory.'
    }
    $allowed = @('scripts\GGSTReplayTakeover.asi', 'scripts\GGSTReplayTakeover.ini') + $loaderAliases
    $seen = @{}
    foreach ($entry in $existing.Files) {
        if ($entry.RelativePath -notin $allowed -or $seen.ContainsKey($entry.RelativePath) -or $entry.Sha256 -notmatch '^[0-9a-fA-F]{64}$') {
            throw 'Existing manifest contains an invalid or repeated file entry.'
        }
        $seen[$entry.RelativePath] = $true
        $target = Join-Path $bin $entry.RelativePath
        if (-not (Test-Path -LiteralPath $target -PathType Leaf) -or (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $entry.Sha256) {
            throw "An installed file changed or is missing: $target. Preserve your edits and resolve the installation manually."
        }
    }
    foreach ($destination in $destinations) {
        $entry = @($existing.Files | Where-Object { $_.RelativePath -eq $destination.RelativePath })
        if ($entry.Count -ne 1 -or $entry[0].Sha256 -ne (Get-FileHash -LiteralPath $destination.Source -Algorithm SHA256).Hash) {
            throw 'A different package or configuration is installed. Uninstall the existing owned files before upgrading.'
        }
    }
    $ownedLoaders = @($existing.Files | Where-Object { $_.RelativePath -in $loaderAliases })
    if ($ownedLoaders.Count -gt 1) { throw 'Manifest owns multiple proxy loaders. No files were changed.' }
    if ($ownedLoaders.Count -eq 1) {
        $installedLoader = $ownedLoaders[0].RelativePath
        if ($installedLoader -notin $candidates -or ($LoaderName -ne 'Auto' -and $installedLoader -ine $selectedLoader)) {
            throw "The existing loader $installedLoader does not match the selected imported loader. Close GGST and run the updated Repair-Loader.ps1."
        }
        $selectedLoader = $installedLoader
    }
    elseif ($LoaderName -eq 'Auto') {
        $present = @($candidates | Where-Object { Test-Path -LiteralPath (Join-Path $bin $_) -PathType Leaf })
        if ($present.Count -ne 1) { throw 'The installation has no owned loader and its external imported loader is ambiguous or missing.' }
        $selectedLoader = $present[0]
    }
    $loaderDestination = Join-Path $bin $selectedLoader
    if (-not (Test-Path -LiteralPath $loaderDestination -PathType Leaf)) {
        throw "The installation exists, but $selectedLoader is missing. Restore the ASI loader first."
    }
    Write-Output "This package is already installed at $bin"
    return
}

if ($LoaderName -eq 'Auto' -and $UseExistingAsiLoader) {
    $present = @($candidates | Where-Object { Test-Path -LiteralPath (Join-Path $bin $_) -PathType Leaf })
    if ($present.Count -ne 1) { throw 'Select -LoaderName explicitly: exactly one existing imported ASI loader is required.' }
    $selectedLoader = $present[0]
}
$loaderDestination = Join-Path $bin $selectedLoader

foreach ($destination in $destinations) {
    $target = Join-Path $bin $destination.RelativePath
    if (Test-Path -LiteralPath $target) {
        throw "Refusing to overwrite an unmanaged file: $target"
    }
}
if (Test-Path -LiteralPath $loaderDestination) {
    if ($LoaderPath -or -not $UseExistingAsiLoader) {
        throw "$selectedLoader already exists. It may belong to another mod. Use -UseExistingAsiLoader only if it is already Ultimate ASI Loader x64."
    }
    Assert-X64Pe $loaderDestination
}
else {
    if ($UseExistingAsiLoader -or -not $LoaderPath) {
        throw 'Supply -LoaderPath pointing to the official Ultimate ASI Loader x64 DLL, or install that loader first and use -UseExistingAsiLoader.'
    }
    $otherProxies = @($loaderAliases | Where-Object { Test-Path -LiteralPath (Join-Path $bin $_) })
    if ($otherProxies.Count -gt 0) { throw "An imported proxy DLL already exists: $($otherProxies -join ', '). Inspect that installation before adding another loader." }
    $resolvedLoader = (Resolve-Path -LiteralPath $LoaderPath).Path
    if ((Split-Path -Leaf $resolvedLoader) -notin $loaderAliases) {
        throw 'LoaderPath must point to a supported x64 Ultimate ASI Loader DLL.'
    }
    Assert-X64Pe $resolvedLoader
    $destinations += [pscustomobject]@{ RelativePath = $selectedLoader; Source = $resolvedLoader }
}

# Finish every validation before copying. Never overwrite any existing file.
Assert-GameStopped
$created = New-Object 'System.Collections.Generic.List[string]'
$temporaryCopies = New-Object 'System.Collections.Generic.List[string]'
$ownedFiles = @()
$temporaryManifest = Join-Path $modDirectory ('GGSTReplayTakeover.install.' + [Guid]::NewGuid().ToString('N') + '.tmp')
try {
    if (-not (Test-Path -LiteralPath $modDirectory)) {
        New-Item -ItemType Directory -Path $modDirectory | Out-Null
    }
    foreach ($destination in $destinations) {
        $target = Join-Path $bin $destination.RelativePath
        $temporaryCopy = $target + '.' + [Guid]::NewGuid().ToString('N') + '.tmp'
        $temporaryCopies.Add($temporaryCopy)
        [IO.File]::Copy($destination.Source, $temporaryCopy, $false)
        $sourceHash = (Get-FileHash -LiteralPath $destination.Source -Algorithm SHA256).Hash
        $targetHash = (Get-FileHash -LiteralPath $temporaryCopy -Algorithm SHA256).Hash
        if ($sourceHash -ne $targetHash) { throw "Copy verification failed: $target" }
        [IO.File]::Move($temporaryCopy, $target)
        $created.Add($target)
        $ownedFiles += [pscustomobject]@{ RelativePath = $destination.RelativePath; Sha256 = $targetHash }
    }
    $manifest = [ordered]@{
        SchemaVersion = 1
        InstallDirectory = $bin
        InstalledAtUtc = [DateTime]::UtcNow.ToString('o')
        Files = $ownedFiles
    } | ConvertTo-Json -Depth 4
    $manifestStream = [IO.File]::Open($temporaryManifest, [IO.FileMode]::CreateNew)
    $writer = [IO.StreamWriter]::new($manifestStream, [Text.UTF8Encoding]::new($false))
    try { $writer.WriteLine($manifest) } finally { $writer.Dispose() }
    # File.Move refuses an existing destination, including a concurrent manifest.
    [IO.File]::Move($temporaryManifest, $manifestPath)
}
catch {
    foreach ($temporaryCopy in $temporaryCopies) {
        if (Test-Path -LiteralPath $temporaryCopy -PathType Leaf) {
            Remove-Item -LiteralPath $temporaryCopy
        }
    }
    if (Test-Path -LiteralPath $temporaryManifest -PathType Leaf) {
        Remove-Item -LiteralPath $temporaryManifest
    }
    foreach ($createdPath in $created) {
        # Roll back only bytes still matching the source we copied.
        $sourceEntry = @($destinations | Where-Object { (Join-Path $bin $_.RelativePath) -eq $createdPath })
        if ((Test-Path -LiteralPath $createdPath -PathType Leaf) -and $sourceEntry.Count -eq 1) {
            if ((Get-FileHash -LiteralPath $createdPath -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $sourceEntry[0].Source -Algorithm SHA256).Hash) {
                Remove-Item -LiteralPath $createdPath
            }
        }
    }
    throw
}
Write-Output "Installed GGST Replay Takeover at $bin"
Write-Output "Loader name: $selectedLoader (present in this executable's direct imports; startup still requires a game launch)."
Write-Output 'Native replay controls remain inactive until an exact executable build passes replay-only exclusion verification.'
Write-Output 'The Ragna / Steam build 27060441 profile is provisional; consult GGSTReplayTakeover.log for compatibility diagnostics.'
Write-Output 'This build installs no game hooks: the verified executable catalog is empty pending replay-only exclusion testing. Enable cannot override this lock.'
