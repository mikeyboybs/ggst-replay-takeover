#Requires -Version 5.1
[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$GameDirectory)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PeImports.ps1')
$root = (Resolve-Path -LiteralPath $GameDirectory).Path
$bin = $null
foreach ($candidate in @($root, (Join-Path $root 'RED\Binaries\Win64'))) {
    if (Test-Path -LiteralPath (Join-Path $candidate 'GGST-Win64-Shipping.exe') -PathType Leaf) {
        $bin = $candidate
        break
    }
}
if (-not $bin) { throw 'GGST-Win64-Shipping.exe was not found in the supplied game directory.' }
$exe = Join-Path $bin 'GGST-Win64-Shipping.exe'
$aliases = @('version.dll', 'winmm.dll', 'winhttp.dll', 'xinput1_3.dll', 'xinput1_4.dll', 'xinput9_1_0.dll', 'dsound.dll', 'dxgi.dll', 'd3d11.dll', 'd3d9.dll', 'dinput8.dll')
$imports = @(Get-PeImportedLibraries -Path $exe)
$direct = @(Get-PeImportedLibraries -Path $exe -DirectOnly)
[pscustomobject]@{
    Executable = $exe
    SHA256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    PowerShell64Bit = [Environment]::Is64BitProcess
    DirectSupportedLoaderNames = (@($aliases | Where-Object { $_ -in $direct }) -join ', ')
    ImportedLibraries = ($imports -join ', ')
} | Format-List

Write-Output 'Installed files:'
foreach ($relative in @($aliases) + @('scripts\GGSTReplayTakeover.asi', 'scripts\GGSTReplayTakeover.ini', 'scripts\GGSTReplayTakeover.install.json')) {
    $path = Join-Path $bin $relative
    if (Test-Path -LiteralPath $path -PathType Leaf) {
        Get-Item -LiteralPath $path | Select-Object FullName, Length | Format-List
    }
}

$processes = @(Get-Process -Name 'GGST-Win64-Shipping' -ErrorAction SilentlyContinue)
if ($processes.Count -eq 0) { Write-Output 'GGST is not running; runtime loader status was not checked.' }
foreach ($gameProcess in $processes) {
    try {
        if (-not $gameProcess.Path) { throw 'Process path is unreadable from this PowerShell session.' }
        Write-Output "Running executable: $($gameProcess.Path)"
        $allModules = @($gameProcess.Modules)
        if ($allModules.Count -eq 0) { throw 'The process module list is empty or unreadable.' }
        $modules = @($allModules | Where-Object { $_.ModuleName -in $aliases })
        if ($modules.Count -eq 0) { Write-Output 'No supported loader-name module was found in the readable process module list.' }
        else { $modules | Select-Object ModuleName, FileName | Format-List }
    }
    catch { Write-Output "Runtime loader status is unknown: $($_.Exception.Message) Use 64-bit PowerShell with access to the game process." }
}

$log = Join-Path $bin 'scripts\GGSTReplayTakeover.log'
if (Test-Path -LiteralPath $log -PathType Leaf) {
    Write-Output 'Recent native startup log:'
    Get-Content -LiteralPath $log -Tail 30
}
else { Write-Output 'Native startup log does not exist. This alone does not identify the startup failure.' }
Write-Output 'Read-only diagnosis complete; no game, loader, or native settings were changed.'
