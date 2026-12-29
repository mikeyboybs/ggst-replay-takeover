#Requires -Version 5.1
# Synthetic PE metadata only: no LoadLibrary, process launch, or game binary.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$fixtureRoot = Join-Path $repository ('build-pe-import-tests-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $fixtureRoot | Out-Null
$script:checks = 0

function Assert-PeTest([bool]$Condition, [string]$Message) {
    ++$script:checks
    if (-not $Condition) { throw "Assertion failed: $Message" }
}
function Assert-PeThrows([scriptblock]$Action, [string]$Message) {
    $thrown = $false
    try { & $Action | Out-Null } catch { $thrown = $true }
    Assert-PeTest $thrown $Message
}
function Assert-PeNames([object[]]$Actual, [string[]]$Expected, [string]$Message) {
    Assert-PeTest ($Actual.Count -eq $Expected.Count) "$Message (count)"
    for ($index = 0; $index -lt $Expected.Count; ++$index) {
        Assert-PeTest ($Actual[$index] -is [string]) "$Message (string result)"
        Assert-PeTest ([string]::Equals($Actual[$index], $Expected[$index], [StringComparison]::Ordinal)) "$Message (order/spelling)"
    }
}
function Set-PeTestU16([byte[]]$Bytes, [int]$Offset, [uint16]$Value) {
    [BitConverter]::GetBytes($Value).CopyTo($Bytes, $Offset)
}
function Set-PeTestU32([byte[]]$Bytes, [int]$Offset, [uint32]$Value) {
    [BitConverter]::GetBytes($Value).CopyTo($Bytes, $Offset)
}
function New-CorruptPe([string]$Name, [scriptblock]$Mutation, [switch]$DirectOnly) {
    $path = Join-Path $fixtureRoot ($Name + '.exe')
    Write-TestPe -Path $path -Imports @('version.dll') -DelayImports @('winmm.dll')
    $bytes = [IO.File]::ReadAllBytes($path)
    & $Mutation $bytes
    [IO.File]::WriteAllBytes($path, $bytes)
    Assert-PeThrows { Get-PeImportedLibraries -Path $path -DirectOnly:$DirectOnly } $Name
}

try {
    $sentinel = 'unchanged'
    $dotSourceOutput = @(. (Join-Path $repository 'scripts/PeImports.ps1'))
    Assert-PeTest ($dotSourceOutput.Count -eq 0 -and $sentinel -eq 'unchanged') 'Dot-source has no output or work side effects.'
    . (Join-Path $PSScriptRoot 'PeFixtures.ps1')

    $path = Join-Path $fixtureRoot 'normal and delayed imports.exe'
    Write-TestPe -Path $path -Imports @('KERNEL32.dll', 'version.dll', 'VERSION.DLL') -DelayImports @('Version.dll', 'winmm.dll', 'WINMM.DLL')
    $original = [Convert]::ToBase64String([IO.File]::ReadAllBytes($path))
    Assert-PeNames @(Get-PeImportedLibraries -Path $path) @('KERNEL32.dll', 'version.dll', 'winmm.dll') 'Stable normal-first and case-insensitive duplicate removal'
    Assert-PeNames @(Get-PeImportedLibraries -Path $path -DirectOnly) @('KERNEL32.dll', 'version.dll') 'DirectOnly omits delayed libraries'
    Push-Location -LiteralPath $fixtureRoot
    try {
        Assert-PeNames @(Get-PeImportedLibraries -Path 'normal and delayed imports.exe' -DirectOnly) @('KERNEL32.dll', 'version.dll') 'Relative paths follow the PowerShell location'
    }
    finally { Pop-Location }
    Assert-PeTest ([Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -eq $original) 'Parsing preserves source bytes.'
    Assert-PeTest (-not (Test-Path Function:\Read-PeU32)) 'Internal parser helpers do not leak into the caller scope.'

    $empty = Join-Path $fixtureRoot 'no-imports.exe'
    Write-TestPe -Path $empty
    Assert-PeNames @(Get-PeImportedLibraries -Path $empty) @() 'No imports emits no pipeline objects'
    $bytes = [IO.File]::ReadAllBytes($empty)
    Set-PeTestU32 $bytes (0x98 + 108) 0
    [IO.File]::WriteAllBytes($empty, $bytes)
    Assert-PeNames @(Get-PeImportedLibraries -Path $empty) @() 'Absent data-directory slots are valid'

    $delayed = Join-Path $fixtureRoot 'delay-only.exe'
    Write-TestPe -Path $delayed -DelayImports @('winmm.dll')
    Assert-PeNames @(Get-PeImportedLibraries -Path $delayed) @('winmm.dll') 'Delay-only RVA descriptor'
    Assert-PeNames @(Get-PeImportedLibraries -Path $delayed -DirectOnly) @() 'Delay-only is not a direct loader candidate'
    # Legacy delay descriptors store VAs when attributes==0. Use a low image
    # base so that the descriptor's 32-bit fields can represent those VAs.
    $bytes = [IO.File]::ReadAllBytes($delayed)
    [BitConverter]::GetBytes([uint64]0x400000).CopyTo($bytes, 0x98 + 24)
    $delayRva = [BitConverter]::ToUInt32($bytes, 0x98 + 216)
    $delayRaw = [int]($delayRva - 0x1000 + 0x200)
    Set-PeTestU32 $bytes $delayRaw 0
    $nameRva = [BitConverter]::ToUInt32($bytes, $delayRaw + 4)
    Set-PeTestU32 $bytes ($delayRaw + 4) (0x400000 + $nameRva)
    [IO.File]::WriteAllBytes($delayed, $bytes)
    Assert-PeNames @(Get-PeImportedLibraries -Path $delayed) @('winmm.dll') 'Delay-only VA descriptor'

    # An import name can be file-backed by the headers rather than a section.
    $headerName = Join-Path $fixtureRoot 'header-name.exe'
    Write-TestPe -Path $headerName -Imports @('version.dll')
    $bytes = [IO.File]::ReadAllBytes($headerName)
    Set-PeTestU32 $bytes (0x200 + 12) 0x1E0
    [Text.Encoding]::ASCII.GetBytes("version.dll`0").CopyTo($bytes, 0x1E0)
    [IO.File]::WriteAllBytes($headerName, $bytes)
    Assert-PeNames @(Get-PeImportedLibraries -Path $headerName) @('version.dll') 'Header RVA maps directly to file bytes'

    # Two adjacent virtual sections deliberately have a gap in their file
    # offsets. Parsing must translate each part, not treat an RVA as a raw offset.
    foreach ($crossName in @($false, $true)) {
        $cross = Join-Path $fixtureRoot ('cross-section-' + $crossName + '.exe')
        Write-TestPe -Path $cross -Imports @('unused.dll')
        $baseBytes = [IO.File]::ReadAllBytes($cross)
        $bytes = New-Object byte[] 0x800
        [Array]::Copy($baseBytes, 0, $bytes, 0, $baseBytes.Length)
        Set-PeTestU16 $bytes 0x86 2
        $second = 0x98 + 0xF0 + 40
        Set-PeTestU32 $bytes ($second + 8) 0x200
        Set-PeTestU32 $bytes ($second + 12) 0x1200
        Set-PeTestU32 $bytes ($second + 16) 0x200
        Set-PeTestU32 $bytes ($second + 20) 0x600
        if ($crossName) {
            Set-PeTestU32 $bytes (0x200 + 12) 0x11FC
            $name = [Text.Encoding]::ASCII.GetBytes("cross.dll`0")
            [Array]::Copy($name, 0, $bytes, 0x3FC, 4)
            [Array]::Copy($name, 4, $bytes, 0x600, $name.Length - 4)
        } else {
            Set-PeTestU32 $bytes (0x98 + 120) 0x11F8
            Set-PeTestU32 $bytes (0x98 + 124) 40
            $descriptor = New-Object byte[] 20
            Set-PeTestU32 $descriptor 12 0x1240
            [Array]::Copy($descriptor, 0, $bytes, 0x3F8, 8)
            [Array]::Copy($descriptor, 8, $bytes, 0x600, 12)
            [Text.Encoding]::ASCII.GetBytes("cross.dll`0").CopyTo($bytes, 0x640)
        }
        [IO.File]::WriteAllBytes($cross, $bytes)
        Assert-PeNames @(Get-PeImportedLibraries -Path $cross) @('cross.dll') 'RVA reads cross virtually adjacent sections safely'
    }

    New-CorruptPe 'bad-dos-signature' { param($bytes) $bytes[0] = 0 }
    New-CorruptPe 'bad-nt-offset' { param($bytes) Set-PeTestU32 $bytes 0x3C ([uint32]::MaxValue) }
    New-CorruptPe 'bad-pe-signature' { param($bytes) $bytes[0x80] = 0 }
    New-CorruptPe 'wrong-machine' { param($bytes) Set-PeTestU16 $bytes 0x84 0x14C }
    New-CorruptPe 'wrong-optional-magic' { param($bytes) Set-PeTestU16 $bytes 0x98 0x10B }
    New-CorruptPe 'missing-sections' { param($bytes) Set-PeTestU16 $bytes 0x86 0 }
    New-CorruptPe 'too-many-sections' { param($bytes) Set-PeTestU16 $bytes 0x86 97 }
    New-CorruptPe 'short-optional-header' { param($bytes) Set-PeTestU16 $bytes 0x94 111 }
    New-CorruptPe 'directory-count-outside-header' { param($bytes) Set-PeTestU32 $bytes (0x98 + 108) 17 }
    New-CorruptPe 'short-size-of-headers' { param($bytes) Set-PeTestU32 $bytes (0x98 + 60) 64 }
    New-CorruptPe 'headers-beyond-file' { param($bytes) Set-PeTestU32 $bytes (0x98 + 60) 0x10000 }
    New-CorruptPe 'zero-image-size' { param($bytes) Set-PeTestU32 $bytes (0x98 + 56) 0 }
    New-CorruptPe 'section-raw-rva-confusion' { param($bytes) Set-PeTestU32 $bytes (0x200 + 12) 0x230 }
    New-CorruptPe 'section-raw-past-file' { param($bytes) Set-PeTestU32 $bytes (0x98 + 0xF0 + 20) ([uint32]::MaxValue - 15) }
    New-CorruptPe 'section-raw-size-overflow' { param($bytes) Set-PeTestU32 $bytes (0x98 + 0xF0 + 16) ([uint32]::MaxValue) }
    New-CorruptPe 'section-overlaps-headers' { param($bytes) Set-PeTestU32 $bytes (0x98 + 0xF0 + 12) 0x100 }
    New-CorruptPe 'section-raw-overlaps-headers' { param($bytes) Set-PeTestU32 $bytes (0x98 + 0xF0 + 20) 0x100 }
    New-CorruptPe 'name-in-virtual-only-tail' {
        param($bytes)
        Set-PeTestU32 $bytes (0x98 + 0xF0 + 8) 0x1000
        Set-PeTestU32 $bytes (0x200 + 12) 0x1400
    }
    New-CorruptPe 'directory-rva-outside-image' { param($bytes) Set-PeTestU32 $bytes (0x98 + 120) ([uint32]::MaxValue - 15) }
    New-CorruptPe 'directory-size-outside-image' { param($bytes) Set-PeTestU32 $bytes (0x98 + 124) ([uint32]::MaxValue) }
    New-CorruptPe 'directory-rva-without-size' { param($bytes) Set-PeTestU32 $bytes (0x98 + 124) 0 }
    New-CorruptPe 'directory-size-without-rva' { param($bytes) Set-PeTestU32 $bytes (0x98 + 120) 0 }
    New-CorruptPe 'directory-partial-descriptor' { param($bytes) Set-PeTestU32 $bytes (0x98 + 124) 19 }
    New-CorruptPe 'directory-no-terminator' { param($bytes) Set-PeTestU32 $bytes (0x98 + 124) 20 }
    New-CorruptPe 'missing-name-rva' {
        param($bytes)
        Set-PeTestU32 $bytes 0x200 1
        Set-PeTestU32 $bytes (0x200 + 12) 0
    }
    New-CorruptPe 'empty-name' {
        param($bytes)
        $name = [BitConverter]::ToUInt32($bytes, 0x20C) - 0x1000 + 0x200
        $bytes[$name] = 0
    }
    New-CorruptPe 'non-ascii-name' {
        param($bytes)
        $name = [BitConverter]::ToUInt32($bytes, 0x20C) - 0x1000 + 0x200
        $bytes[$name] = 0x80
    }
    New-CorruptPe 'unterminated-name' {
        param($bytes)
        $name = [BitConverter]::ToUInt32($bytes, 0x20C) - 0x1000 + 0x200
        for ($index = $name; $index -lt $bytes.Length; ++$index) { $bytes[$index] = 0x41 }
    }
    New-CorruptPe 'unsupported-delay-attributes' {
        param($bytes)
        $delayRaw = [BitConverter]::ToUInt32($bytes, 0x98 + 216) - 0x1000 + 0x200
        Set-PeTestU32 $bytes $delayRaw 2
    }
    New-CorruptPe 'delay-no-terminator' { param($bytes) Set-PeTestU32 $bytes (0x98 + 220) 32 }
    New-CorruptPe 'delay-va-below-image-base' {
        param($bytes)
        $delayRaw = [BitConverter]::ToUInt32($bytes, 0x98 + 216) - 0x1000 + 0x200
        Set-PeTestU32 $bytes $delayRaw 0
    }
    New-CorruptPe 'direct-only-still-rejects-corrupt-delay' {
        param($bytes)
        Set-PeTestU32 $bytes (0x98 + 216) ([uint32]::MaxValue - 15)
    } -DirectOnly

    $tooLong = Join-Path $fixtureRoot 'overlong-name.exe'
    Write-TestPe -Path $tooLong -Imports @(('A' * 4096))
    Assert-PeThrows { Get-PeImportedLibraries -Path $tooLong } 'Name scanning is bounded.'
    foreach ($length in @(0, 1, 63, 127, 151, 300)) {
        $truncated = Join-Path $fixtureRoot ('truncated-' + $length + '.exe')
        $source = [IO.File]::ReadAllBytes($path)
        $bytes = New-Object byte[] $length
        [Array]::Copy($source, $bytes, $length)
        [IO.File]::WriteAllBytes($truncated, $bytes)
        Assert-PeThrows { Get-PeImportedLibraries -Path $truncated } 'Truncated headers fail closed.'
    }

    $lateError = Join-Path $fixtureRoot 'no-partial-output.exe'
    Write-TestPe -Path $lateError -Imports @('version.dll') -DelayImports @('winmm.dll')
    $bytes = [IO.File]::ReadAllBytes($lateError)
    Set-PeTestU32 $bytes (0x98 + 216) ([uint32]::MaxValue - 15)
    [IO.File]::WriteAllBytes($lateError, $bytes)
    $captured = New-Object 'System.Collections.Generic.List[object]'
    $failed = $false
    try { Get-PeImportedLibraries -Path $lateError | ForEach-Object { $captured.Add($_) } }
    catch { $failed = $true }
    Assert-PeTest ($failed -and $captured.Count -eq 0) 'A malformed delayed table emits no partially trusted direct imports.'
    Assert-PeThrows { Get-PeImportedLibraries -Path (Join-Path $fixtureRoot 'missing.exe') } 'A missing file fails closed.'
    Assert-PeThrows { Get-PeImportedLibraries -Path $fixtureRoot } 'A directory is not a PE file.'
    Write-Output "PE import parser tests passed ($script:checks checks)."
}
finally {
    # Only this invocation's synthetic fixtures are removed.
    Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
}
