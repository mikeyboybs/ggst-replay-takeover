# Synthetic byte fixtures only. Dot-sourcing defines a helper and performs no I/O.
function Write-TestPe {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [string[]]$Imports = @(),
        [string[]]$DelayImports = @()
    )

    function Set-TestU16([byte[]]$Bytes, [int]$Offset, [uint16]$Value) {
        [BitConverter]::GetBytes($Value).CopyTo($Bytes, $Offset)
    }
    function Set-TestU32([byte[]]$Bytes, [int]$Offset, [uint32]$Value) {
        [BitConverter]::GetBytes($Value).CopyTo($Bytes, $Offset)
    }
    $direct = @($Imports)
    $delayed = @($DelayImports)
    foreach ($name in @($direct + $delayed)) {
        if ([string]::IsNullOrEmpty($name) -or $name.IndexOf([char]0) -ge 0) {
            throw 'Fixture DLL names must be nonempty ASCII strings without embedded NUL.'
        }
        foreach ($character in $name.ToCharArray()) {
            if ([int]$character -gt 127) { throw 'Fixture DLL names must be ASCII.' }
        }
    }
    $directSize = if ($direct.Count) { ($direct.Count + 1) * 20 } else { 0 }
    $delayOffset = [int]([Math]::Ceiling($directSize / 16.0) * 16)
    $delaySize = if ($delayed.Count) { ($delayed.Count + 1) * 32 } else { 0 }
    $cursor = [int]([Math]::Ceiling(($delayOffset + $delaySize) / 16.0) * 16)
    $stringSize = 0
    foreach ($name in @($direct + $delayed)) { $stringSize += $name.Length + 1 }
    $rawSize = [int]([Math]::Ceiling([Math]::Max(512, $cursor + $stringSize) / 512.0) * 512)
    if ($rawSize -gt 1048576) { throw 'Synthetic PE fixture is too large.' }
    $bytes = New-Object byte[] (512 + $rawSize)
    $bytes[0] = 0x4D
    $bytes[1] = 0x5A
    Set-TestU32 $bytes 0x3C 0x80
    Set-TestU32 $bytes 0x80 0x4550
    Set-TestU16 $bytes 0x84 0x8664
    Set-TestU16 $bytes 0x86 1
    Set-TestU16 $bytes 0x94 0xF0
    Set-TestU16 $bytes 0x96 0x22
    $optional = 0x98
    Set-TestU16 $bytes $optional 0x20B
    [BitConverter]::GetBytes([uint64]0x180000000).CopyTo($bytes, $optional + 24)
    Set-TestU32 $bytes ($optional + 32) 0x1000
    Set-TestU32 $bytes ($optional + 36) 0x200
    Set-TestU32 $bytes ($optional + 56) ([uint32]([Math]::Ceiling((0x1000 + $rawSize) / 4096.0) * 4096))
    Set-TestU32 $bytes ($optional + 60) 0x200
    Set-TestU32 $bytes ($optional + 108) 16
    $section = $optional + 0xF0
    [Text.Encoding]::ASCII.GetBytes('.rdata').CopyTo($bytes, $section)
    Set-TestU32 $bytes ($section + 8) $rawSize
    Set-TestU32 $bytes ($section + 12) 0x1000
    Set-TestU32 $bytes ($section + 16) $rawSize
    Set-TestU32 $bytes ($section + 20) 0x200
    Set-TestU32 $bytes ($section + 36) 0x40000040
    if ($direct.Count) {
        Set-TestU32 $bytes ($optional + 120) 0x1000
        Set-TestU32 $bytes ($optional + 124) $directSize
    }
    if ($delayed.Count) {
        Set-TestU32 $bytes ($optional + 216) (0x1000 + $delayOffset)
        Set-TestU32 $bytes ($optional + 220) $delaySize
    }
    for ($index = 0; $index -lt $direct.Count; ++$index) {
        $nameBytes = [Text.Encoding]::ASCII.GetBytes($direct[$index])
        Set-TestU32 $bytes (0x200 + $index * 20 + 12) (0x1000 + $cursor)
        $nameBytes.CopyTo($bytes, 0x200 + $cursor)
        $cursor += $nameBytes.Length + 1
    }
    for ($index = 0; $index -lt $delayed.Count; ++$index) {
        $descriptor = 0x200 + $delayOffset + $index * 32
        Set-TestU32 $bytes $descriptor 1
        Set-TestU32 $bytes ($descriptor + 4) (0x1000 + $cursor)
        $nameBytes = [Text.Encoding]::ASCII.GetBytes($delayed[$index])
        $nameBytes.CopyTo($bytes, 0x200 + $cursor)
        $cursor += $nameBytes.Length + 1
    }
    [IO.File]::WriteAllBytes($Path, $bytes)
}
