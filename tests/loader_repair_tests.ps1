#Requires -Version 5.1
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$repair = Join-Path $repo 'scripts\Repair-Loader.ps1'
. (Join-Path $PSScriptRoot 'PeFixtures.ps1')
$fixtureRoot = Join-Path $repo ('build-loader-repair-tests-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null
$scenarios = 0

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw "Assertion failed: $Message" }
}
function Assert-Throws([scriptblock]$Action, [string]$Pattern) {
    try { & $Action | Out-Null }
    catch {
        if ($_.Exception.Message -match $Pattern) { return }
        throw "Unexpected failure: $($_.Exception.Message); expected: $Pattern"
    }
    throw "Expected a failure matching: $Pattern"
}
function Get-TestHash([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}
function Write-TestManifest([object]$Manifest, [string]$Path) {
    [IO.File]::WriteAllText($Path, ($Manifest | ConvertTo-Json -Depth 10), [Text.UTF8Encoding]::new($false))
}
function New-RepairFixture([string]$Name, [string[]]$Imports = @('version.dll'), [string[]]$DelayImports = @()) {
    $game = Join-Path $fixtureRoot $Name
    $bin = Join-Path $game 'RED\Binaries\Win64'
    $scripts = Join-Path $bin 'scripts'
    New-Item -ItemType Directory -Path $scripts | Out-Null
    Write-TestPe -Path (Join-Path $bin 'GGST-Win64-Shipping.exe') -Imports $Imports -DelayImports $DelayImports
    $loader = Join-Path $bin 'dinput8.dll'
    Write-TestPe -Path $loader
    $asi = Join-Path $scripts 'GGSTReplayTakeover.asi'
    Write-TestPe -Path $asi -Imports @('bcrypt.dll')
    $ini = Join-Path $scripts 'GGSTReplayTakeover.ini'
    Copy-Item -LiteralPath (Join-Path $repo 'config\GGSTReplayTakeover.ini.example') -Destination $ini
    $manifestPath = Join-Path $scripts 'GGSTReplayTakeover.install.json'
    $manifest = [pscustomobject][ordered]@{
        SchemaVersion = 1
        InstallDirectory = $bin
        InstalledAtUtc = '2026-01-02T03:04:05.1234567Z'
        CustomMetadata = [pscustomobject]@{ RelativePath = 'dinput8.dll'; Note = 'preserve this unrelated path and precision exactly' }
        Files = @(
            [pscustomobject]@{ RelativePath = 'scripts\GGSTReplayTakeover.asi'; Sha256 = (Get-TestHash $asi) },
            [pscustomobject]@{ RelativePath = 'scripts\GGSTReplayTakeover.ini'; Sha256 = (Get-TestHash $ini) },
            [pscustomobject]@{ RelativePath = 'dinput8.dll'; Sha256 = (Get-TestHash $loader); OriginalLoaderSource = 'fixture-owned' }
        )
    }
    Write-TestManifest $manifest $manifestPath
    return [pscustomobject]@{
        Game = $game; Bin = $bin; Loader = $loader; Asi = $asi; Ini = $ini
        ManifestPath = $manifestPath; Manifest = $manifest
    }
}
function Assert-UnchangedFixture([object]$Fixture, [string]$ManifestHash, [string]$LoaderHash) {
    Assert-True ((Get-TestHash $Fixture.ManifestPath) -eq $ManifestHash) 'Refused operation must preserve exact manifest bytes.'
    Assert-True ((Get-TestHash $Fixture.Loader) -eq $LoaderHash) 'Refused operation must preserve the original loader exactly.'
}

try {
    $fixture = New-RepairFixture 'version-and-idempotence' @('KERNEL32.dll', 'winmm.dll', 'VERSION.dll')
    $original = [IO.File]::ReadAllText($fixture.ManifestPath)
    $loaderHash = Get-TestHash $fixture.Loader
    $asiHash = Get-TestHash $fixture.Asi
    $iniHash = Get-TestHash $fixture.Ini
    & $repair -GameDirectory $fixture.Game
    $destination = Join-Path $fixture.Bin 'version.dll'
    Assert-True (-not (Test-Path -LiteralPath $fixture.Loader)) 'The owned nonimported loader name must disappear.'
    Assert-True ((Get-TestHash $destination) -eq $loaderHash) 'The moved DLL must retain identical bytes.'
    # Metadata has another identical RelativePath string: only Files[2] changes.
    $last = $original.LastIndexOf('"dinput8.dll"', [StringComparison]::Ordinal)
    $expected = $original.Substring(0, $last) + '"version.dll"' + $original.Substring($last + '"dinput8.dll"'.Length)
    Assert-True ([IO.File]::ReadAllText($fixture.ManifestPath) -ceq $expected) 'Only the owned loader path token may change in the manifest.'
    $repairedHash = Get-TestHash $fixture.ManifestPath
    & $repair -GameDirectory $fixture.Bin
    Assert-True ((Get-TestHash $fixture.ManifestPath) -eq $repairedHash) 'A second repair must be idempotent.'
    Assert-True ((Get-TestHash $fixture.Asi) -eq $asiHash -and (Get-TestHash $fixture.Ini) -eq $iniHash) 'Repair must preserve native plugin and configuration bytes.'
    $scenarios++

    $fixture = New-RepairFixture 'winmm-direct-not-delay' @('kernel32.dll', 'WINMM.dll') @('version.dll')
    & $repair -GameDirectory $fixture.Game
    Assert-True (Test-Path -LiteralPath (Join-Path $fixture.Bin 'winmm.dll')) 'Direct winmm must be selected instead of delayed version.'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'version.dll'))) 'A delay-only import must not select the proxy.'
    $scenarios++

    $fixture = New-RepairFixture 'collision' @('version.dll', 'winmm.dll')
    $external = Join-Path $fixture.Bin 'version.dll'
    [IO.File]::WriteAllText($external, 'external loader, never overwrite')
    $externalHash = Get-TestHash $external
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    Assert-Throws { & $repair -GameDirectory $fixture.Game } 'existing destination'
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    Assert-True ((Get-TestHash $external) -eq $externalHash) 'External destination DLL must be preserved.'
    # An explicit alternate is allowed only because this executable imports it.
    & $repair -GameDirectory $fixture.Game -LoaderName 'winmm.dll'
    Assert-True (Test-Path -LiteralPath (Join-Path $fixture.Bin 'winmm.dll')) 'An explicitly chosen actual import must work.'
    Assert-True ((Get-TestHash $external) -eq $externalHash) 'Explicit alternate selection must preserve the occupied first choice.'
    $scenarios++

    $fixture = New-RepairFixture 'changed-loader'
    Add-Content -LiteralPath $fixture.Loader -Value 'user changed bytes'
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    Assert-Throws { & $repair -GameDirectory $fixture.Game } 'owned file changed'
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    $scenarios++

    $fixture = New-RepairFixture 'unowned-external'
    $fixture.Manifest.Files = @($fixture.Manifest.Files | Where-Object { $_.RelativePath -ne 'dinput8.dll' })
    Write-TestManifest $fixture.Manifest $fixture.ManifestPath
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    Assert-Throws { & $repair -GameDirectory $fixture.Game } 'No manifest-owned loader'
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    $scenarios++

    $fixture = New-RepairFixture 'no-supported-direct-import' @('kernel32.dll') @('version.dll')
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    Assert-Throws { & $repair -GameDirectory $fixture.Game } 'Observed direct imports: kernel32.dll'
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    $scenarios++

    $fixture = New-RepairFixture 'explicit-unimported'
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    Assert-Throws { & $repair -GameDirectory $fixture.Game -LoaderName 'winmm.dll' } 'actual executable direct imports'
    Assert-Throws { & $repair -GameDirectory $fixture.Game -LoaderName 'bink2w64.dll' } 'actual executable direct imports'
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    $scenarios++

    foreach ($kind in @('path-traversal', 'duplicate', 'bad-hash', 'wrong-directory', 'bad-schema-type', 'changed-ini', 'multiple-owned-loaders')) {
        $fixture = New-RepairFixture ('invalid-' + $kind)
        switch ($kind) {
            'path-traversal' { $fixture.Manifest.Files[0].RelativePath = '..\outside.dll' }
            'duplicate' { $fixture.Manifest.Files += $fixture.Manifest.Files[2] }
            'bad-hash' { $fixture.Manifest.Files[2].Sha256 = 'invalid' }
            'wrong-directory' { $fixture.Manifest.InstallDirectory = $fixture.Game }
            'bad-schema-type' { $fixture.Manifest.SchemaVersion = '1' }
            'changed-ini' { Add-Content -LiteralPath $fixture.Ini -Value '; preserve user edit' }
            'multiple-owned-loaders' {
                $extra = Join-Path $fixture.Bin 'winhttp.dll'
                Write-TestPe -Path $extra
                $fixture.Manifest.Files += [pscustomobject]@{ RelativePath = 'winhttp.dll'; Sha256 = (Get-TestHash $extra) }
            }
        }
        Write-TestManifest $fixture.Manifest $fixture.ManifestPath
        $manifestHash = Get-TestHash $fixture.ManifestPath
        $loaderHash = Get-TestHash $fixture.Loader
        Assert-Throws { & $repair -GameDirectory $fixture.Game } 'Invalid manifest|owned file changed'
        Assert-UnchangedFixture $fixture $manifestHash $loaderHash
        $scenarios++
    }

    $fixture = New-RepairFixture 'game-starts-before-move'
    $manifestHash = Get-TestHash $fixture.ManifestPath
    $loaderHash = Get-TestHash $fixture.Loader
    $global:GGSTRepairFixtureProcessChecks = 0
    function Get-Process {
        param([string]$Name, [string]$ErrorAction)
        $global:GGSTRepairFixtureProcessChecks++
        if ($global:GGSTRepairFixtureProcessChecks -ge 2) { return [pscustomobject]@{ ProcessName = 'GGST-Win64-Shipping' } }
    }
    try { Assert-Throws { & $repair -GameDirectory $fixture.Game } 'Close Guilty Gear Strive' }
    finally {
        Remove-Item -LiteralPath Function:\Get-Process
        Remove-Variable -Name GGSTRepairFixtureProcessChecks -Scope Global
    }
    Assert-UnchangedFixture $fixture $manifestHash $loaderHash
    $scenarios++

    # Real Windows sharing semantics force manifest replacement to fail after
    # the loader rename, proving transaction rollback under the target OS.
    if ([Environment]::OSVersion.Platform -eq [PlatformID]::Win32NT) {
        $fixture = New-RepairFixture 'locked-manifest-rollback'
        $manifestHash = Get-TestHash $fixture.ManifestPath
        $loaderHash = Get-TestHash $fixture.Loader
        $handle = [IO.File]::Open($fixture.ManifestPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
        try { Assert-Throws { & $repair -GameDirectory $fixture.Game } 'Loader repair failed;.*preserved/restored' }
        finally { $handle.Dispose() }
        Assert-UnchangedFixture $fixture $manifestHash $loaderHash
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'version.dll'))) 'Rollback must undo the loader rename.'
        $scenarios++
    }
    Write-Output "Passed $scenarios loader-repair scenarios using real synthetic PE import tables."
}
finally {
    Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
}
