#Requires -Version 5.1
# Self-contained fixture checks: no game, loader download, administrator access, or Pester required.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PeFixtures.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$install = Join-Path $repo 'scripts\Install.ps1'
$uninstall = Join-Path $repo 'scripts\Uninstall.ps1'
$fixtureRoot = Join-Path $repo ('build-installer-tests-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null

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

function Write-FakePe([string]$Path, [uint16]$Machine = 0x8664) {
    $bytes = New-Object byte[] 256
    $bytes[0] = 0x4D
    $bytes[1] = 0x5A
    [BitConverter]::GetBytes([int32]0x80).CopyTo($bytes, 0x3C)
    [BitConverter]::GetBytes([uint32]0x4550).CopyTo($bytes, 0x80)
    [BitConverter]::GetBytes($Machine).CopyTo($bytes, 0x84)
    [IO.File]::WriteAllBytes($Path, $bytes)
}

function New-Fixture([string]$Name) {
    $base = Join-Path $fixtureRoot $Name
    $game = Join-Path $base 'game'
    $bin = Join-Path $game 'RED\Binaries\Win64'
    $package = Join-Path $base 'package'
    New-Item -ItemType Directory -Path $bin, (Join-Path $package 'config') | Out-Null
    Write-TestPe -Path (Join-Path $bin 'GGST-Win64-Shipping.exe') -Imports @('dinput8.dll')
    Write-FakePe (Join-Path $package 'GGSTReplayTakeover.asi')
    Copy-Item -LiteralPath (Join-Path $repo 'config\GGSTReplayTakeover.ini.example') -Destination (Join-Path $package 'config\GGSTReplayTakeover.ini.example')
    $loader = Join-Path $base 'dinput8.dll'
    Write-FakePe $loader
    return [pscustomobject]@{ Game = $game; Bin = $bin; Package = $package; Loader = $loader }
}

try {
    $fixture = New-Fixture 'missing-loader'
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package } 'Supply -LoaderPath'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'scripts'))) 'Validation failure must not create an installation directory.'

    $fixture = New-Fixture 'existing-loader'
    $externalLoader = Join-Path $fixture.Bin 'dinput8.dll'
    Copy-Item -LiteralPath $fixture.Loader -Destination $externalLoader
    $loaderHash = (Get-FileHash -LiteralPath $externalLoader -Algorithm SHA256).Hash
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package } 'already exists'
    & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -UseExistingAsiLoader
    & $install -GameDirectory $fixture.Bin -PackageDirectory $fixture.Package -UseExistingAsiLoader
    $mod = Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.asi'
    $ini = Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.ini'
    $manifest = Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.install.json'
    $unrelated = Join-Path $fixture.Bin 'scripts\other-mod.txt'
    Set-Content -LiteralPath $unrelated -Value 'preserve'
    Add-Content -LiteralPath $ini -Value '; user configuration edit'
    Assert-Throws { & $uninstall -GameDirectory $fixture.Game } 'Installed file changed'
    Assert-True ((Test-Path -LiteralPath $mod) -and (Test-Path -LiteralPath $manifest)) 'Refused uninstall must preserve every installed file.'
    Copy-Item -LiteralPath (Join-Path $fixture.Package 'config\GGSTReplayTakeover.ini.example') -Destination $ini -Force
    & $uninstall -GameDirectory $fixture.Game
    Assert-True (-not (Test-Path -LiteralPath $mod)) 'Owned ASI must be removed.'
    Assert-True (-not (Test-Path -LiteralPath $manifest)) 'Owned manifest must be removed.'
    Assert-True (Test-Path -LiteralPath $unrelated) 'Unrelated mod must survive uninstall.'
    Assert-True ((Get-FileHash -LiteralPath $externalLoader -Algorithm SHA256).Hash -eq $loaderHash) 'Pre-existing loader must be preserved exactly.'

    $fixture = New-Fixture 'owned-loader'
    & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader
    Assert-True (Test-Path -LiteralPath (Join-Path $fixture.Bin 'dinput8.dll')) 'User-supplied loader must be copied.'
    & $uninstall -GameDirectory $fixture.Game
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'dinput8.dll'))) 'Unchanged owned loader must be removed.'

    $fixture = New-Fixture 'unmanaged-mod'
    New-Item -ItemType Directory -Path (Join-Path $fixture.Bin 'scripts') | Out-Null
    $unmanaged = Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.asi'
    Set-Content -LiteralPath $unmanaged -Value 'unmanaged'
    $before = (Get-FileHash -LiteralPath $unmanaged -Algorithm SHA256).Hash
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader } 'unmanaged file'
    Assert-True ((Get-FileHash -LiteralPath $unmanaged -Algorithm SHA256).Hash -eq $before) 'Unmanaged ASI must be preserved exactly.'

    $fixture = New-Fixture 'wrong-architecture'
    Write-FakePe $fixture.Loader 0x14C
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader } 'x64 Windows binary'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'scripts'))) 'Invalid loader must not create installation files.'

    $fixture = New-Fixture 'manifest-path-traversal'
    & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader
    $manifest = Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.install.json'
    $json = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    $json.Files[0].RelativePath = '..\outside.txt'
    $json | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifest
    Assert-Throws { & $uninstall -GameDirectory $fixture.Game } 'Invalid or repeated manifest'
    Assert-True (Test-Path -LiteralPath (Join-Path $fixture.Bin 'scripts\GGSTReplayTakeover.asi')) 'Invalid manifest must not delete the native mod.'

    $fixture = New-Fixture 'version-import-only'
    Write-TestPe -Path (Join-Path $fixture.Bin 'GGST-Win64-Shipping.exe') -Imports @('version.dll')
    & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader
    Assert-True (Test-Path -LiteralPath (Join-Path $fixture.Bin 'version.dll')) 'Installer must choose an actually imported loader name.'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'dinput8.dll'))) 'Installer must not place an unused dinput8 proxy.'
    & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader
    & $uninstall -GameDirectory $fixture.Game
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'version.dll'))) 'Updated uninstaller must remove the unchanged owned alias.'

    $fixture = New-Fixture 'explicit-unused-name'
    Write-TestPe -Path (Join-Path $fixture.Bin 'GGST-Win64-Shipping.exe') -Imports @('winmm.dll')
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader -LoaderName dinput8.dll } 'does not directly import'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'scripts'))) 'Unused explicit loader name must not copy files.'

    $fixture = New-Fixture 'no-supported-import'
    Write-TestPe -Path (Join-Path $fixture.Bin 'GGST-Win64-Shipping.exe') -Imports @('kernel32.dll')
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader } 'No supported ASI loader name'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'scripts'))) 'Unsupported executable must fail before copying.'

    $fixture = New-Fixture 'unused-external-proxy'
    Write-TestPe -Path (Join-Path $fixture.Bin 'GGST-Win64-Shipping.exe') -Imports @('version.dll')
    Copy-Item -LiteralPath $fixture.Loader -Destination (Join-Path $fixture.Bin 'dinput8.dll')
    Assert-Throws { & $install -GameDirectory $fixture.Game -PackageDirectory $fixture.Package -LoaderPath $fixture.Loader } 'imported proxy DLL already exists'
    Assert-True (-not (Test-Path -LiteralPath (Join-Path $fixture.Bin 'version.dll'))) 'Unknown pre-existing proxy must not be bypassed with a second loader.'

    Write-Output 'Passed 10 installer scenarios including actual-import selection, unused-name rejection, and alias ownership.'
}
finally {
    # This directory was created by this invocation exclusively for synthetic fixtures.
    Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
}
