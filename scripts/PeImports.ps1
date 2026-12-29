# Read-only PE metadata library. Dot-sourcing only defines the public function.
function Get-PeImportedLibraries {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        # Validate both tables, but emit only ordinary imports for loader choice.
        [switch]$DirectOnly
    )

    Set-StrictMode -Version Latest
    $file = Get-Item -LiteralPath $Path -Force -ErrorAction Stop
    if ($file -isnot [IO.FileInfo]) { throw 'Expected a filesystem file containing a PE executable.' }
    $peBytes = [IO.File]::ReadAllBytes($file.FullName)
    $fileLength = [uint64]$peBytes.LongLength

    function Assert-PeFileRange([uint64]$Offset, [uint64]$Count) {
        if ($Offset -gt $fileLength -or $Count -gt ($fileLength - $Offset)) {
            throw 'Malformed PE: truncated file range.'
        }
    }
    function Read-PeU16([uint64]$Offset) {
        Assert-PeFileRange $Offset 2
        return [BitConverter]::ToUInt16($peBytes, [int]$Offset)
    }
    function Read-PeU32([uint64]$Offset) {
        Assert-PeFileRange $Offset 4
        return [BitConverter]::ToUInt32($peBytes, [int]$Offset)
    }
    function Read-PeU64([uint64]$Offset) {
        Assert-PeFileRange $Offset 8
        return [BitConverter]::ToUInt64($peBytes, [int]$Offset)
    }

    if ((Read-PeU16 0) -ne 0x5A4D) { throw 'Malformed PE: DOS signature is not MZ.' }
    $peOffset = [uint64](Read-PeU32 0x3C)
    if ($peOffset -lt 0x40) { throw 'Malformed PE: invalid NT header offset.' }
    Assert-PeFileRange $peOffset 24
    if ((Read-PeU32 $peOffset) -ne 0x4550) { throw 'Malformed PE: invalid PE signature.' }
    if ((Read-PeU16 ($peOffset + 4)) -ne 0x8664) { throw 'Expected an x64 PE executable (machine 8664).' }
    $sectionCount = [uint64](Read-PeU16 ($peOffset + 6))
    if ($sectionCount -lt 1 -or $sectionCount -gt 96) { throw 'Malformed PE: invalid section count.' }
    $optionalSize = [uint64](Read-PeU16 ($peOffset + 20))
    $optionalOffset = $peOffset + 24
    Assert-PeFileRange $optionalOffset $optionalSize
    if ($optionalSize -lt 112 -or (Read-PeU16 $optionalOffset) -ne 0x20B) {
        throw 'Expected a complete PE32+ optional header.'
    }
    $imageBase = [uint64](Read-PeU64 ($optionalOffset + 24))
    $imageSize = [uint64](Read-PeU32 ($optionalOffset + 56))
    $headerSize = [uint64](Read-PeU32 ($optionalOffset + 60))
    $directoryCount = [uint64](Read-PeU32 ($optionalOffset + 108))
    if ($directoryCount -gt [Math]::Floor(($optionalSize - 112) / 8.0)) {
        throw 'Malformed PE: data directories exceed the optional header.'
    }
    $sectionTable = $optionalOffset + $optionalSize
    $sectionTableEnd = $sectionTable + $sectionCount * 40
    Assert-PeFileRange $sectionTable ($sectionCount * 40)
    if ($imageSize -eq 0 -or $headerSize -lt $sectionTableEnd -or
        $headerSize -gt $fileLength -or $headerSize -gt $imageSize) {
        throw 'Malformed PE: invalid image/header bounds.'
    }

    $sections = New-Object 'System.Collections.Generic.List[object]'
    for ($index = 0; $index -lt $sectionCount; ++$index) {
        $offset = $sectionTable + $index * 40
        $virtualSize = [uint64](Read-PeU32 ($offset + 8))
        $rva = [uint64](Read-PeU32 ($offset + 12))
        $rawSize = [uint64](Read-PeU32 ($offset + 16))
        $rawOffset = [uint64](Read-PeU32 ($offset + 20))
        $span = [Math]::Max($virtualSize, $rawSize)
        if ($span -eq 0) { continue }
        if ($rva -lt $headerSize -or $rva -ge $imageSize -or $span -gt ($imageSize - $rva)) {
            throw 'Malformed PE: section virtual bounds are invalid.'
        }
        if ($rawSize -gt 0) {
            Assert-PeFileRange $rawOffset $rawSize
            if ($rawOffset -lt $headerSize) { throw 'Malformed PE: section raw data overlaps headers.' }
        }
        foreach ($prior in $sections) {
            if ($rva -lt ($prior.Rva + $prior.Span) -and $prior.Rva -lt ($rva + $span)) {
                throw 'Malformed PE: ambiguous overlapping virtual sections.'
            }
            if ($rawSize -gt 0 -and $prior.RawSize -gt 0 -and
                $rawOffset -lt ($prior.RawOffset + $prior.RawSize) -and $prior.RawOffset -lt ($rawOffset + $rawSize)) {
                throw 'Malformed PE: ambiguous overlapping raw sections.'
            }
        }
        $sections.Add([pscustomobject]@{ Rva = $rva; Span = [uint64]$span; RawOffset = $rawOffset; RawSize = $rawSize })
    }

    function Get-PeRvaMapping([uint64]$Rva) {
        if ($Rva -ge $imageSize) { throw 'Malformed PE: RVA is outside SizeOfImage.' }
        if ($Rva -lt $headerSize) {
            return [pscustomobject]@{ FileOffset = $Rva; Available = $headerSize - $Rva }
        }
        foreach ($section in $sections) {
            if ($Rva -ge $section.Rva -and ($Rva - $section.Rva) -lt $section.Span) {
                $delta = $Rva - $section.Rva
                if ($delta -ge $section.RawSize) { throw 'Malformed PE: RVA has no file-backed data.' }
                return [pscustomobject]@{ FileOffset = $section.RawOffset + $delta; Available = $section.RawSize - $delta }
            }
        }
        throw 'Malformed PE: RVA is not mapped by headers or a section.'
    }
    function Assert-PeRvaRange([uint64]$Rva, [uint64]$Count) {
        if ($Rva -ge $imageSize -or $Count -gt ($imageSize - $Rva)) {
            throw 'Malformed PE: data-directory RVA range exceeds the image.'
        }
        $remaining = $Count
        while ($remaining -gt 0) {
            $mapping = Get-PeRvaMapping $Rva
            $part = [uint64][Math]::Min($remaining, $mapping.Available)
            Assert-PeFileRange $mapping.FileOffset $part
            $Rva += $part
            $remaining -= $part
        }
    }
    function Read-PeRvaBlock([uint64]$Rva, [int]$Count) {
        if ($Count -le 0) { throw 'Malformed PE: invalid requested block size.' }
        Assert-PeRvaRange $Rva ([uint64]$Count)
        $result = New-Object byte[] $Count
        $copied = 0
        while ($copied -lt $Count) {
            $mapping = Get-PeRvaMapping ($Rva + $copied)
            $part = [int][Math]::Min(($Count - $copied), $mapping.Available)
            [Array]::Copy($peBytes, [int]$mapping.FileOffset, $result, $copied, $part)
            $copied += $part
        }
        return ,$result
    }
    function Read-PeLibraryName([uint64]$Rva) {
        $name = New-Object 'System.Collections.Generic.List[byte]'
        # Bound scanning even when a corrupt image never supplies a NUL.
        while ($name.Count -lt 4096) {
            $mapping = Get-PeRvaMapping ($Rva + $name.Count)
            $available = [int][Math]::Min((4096 - $name.Count), $mapping.Available)
            for ($position = 0; $position -lt $available; ++$position) {
                $character = $peBytes[([int]$mapping.FileOffset + $position)]
                if ($character -eq 0) {
                    if ($name.Count -eq 0) { throw 'Malformed PE: empty imported library name.' }
                    return [Text.Encoding]::ASCII.GetString($name.ToArray())
                }
                if ($character -lt 0x20 -or $character -gt 0x7E) {
                    throw 'Malformed PE: imported library name is not printable ASCII.'
                }
                $name.Add($character)
            }
        }
        throw 'Malformed PE: imported library name is not NUL terminated within 4096 bytes.'
    }

    $names = New-Object 'System.Collections.Generic.List[string]'
    $seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($kind in @('Direct', 'Delay')) {
        $directoryIndex = if ($kind -eq 'Direct') { 1 } else { 13 }
        if ($directoryIndex -ge $directoryCount) { continue }
        $directory = $optionalOffset + 112 + $directoryIndex * 8
        $rva = [uint64](Read-PeU32 $directory)
        $size = [uint64](Read-PeU32 ($directory + 4))
        if ($rva -eq 0 -and $size -eq 0) { continue }
        if ($rva -eq 0 -or $size -eq 0) { throw 'Malformed PE: incomplete import directory address/size.' }
        Assert-PeRvaRange $rva $size
        $descriptorSize = if ($kind -eq 'Direct') { 20 } else { 32 }
        $terminated = $false
        $descriptors = 0
        for ([uint64]$consumed = 0; ($size - $consumed) -ge $descriptorSize; $consumed += $descriptorSize) {
            if (++$descriptors -gt 4096) { throw 'Malformed PE: excessive import descriptor count.' }
            $descriptor = Read-PeRvaBlock ($rva + $consumed) $descriptorSize
            $nonzero = $false
            foreach ($character in $descriptor) {
                if ($character -ne 0) { $nonzero = $true; break }
            }
            if (-not $nonzero) { $terminated = $true; break }
            if ($kind -eq 'Direct') {
                $nameRva = [uint64][BitConverter]::ToUInt32($descriptor, 12)
            } else {
                $attributes = [BitConverter]::ToUInt32($descriptor, 0)
                if ($attributes -gt 1) { throw 'Malformed PE: unsupported delay-import attributes.' }
                $nameRva = [uint64][BitConverter]::ToUInt32($descriptor, 4)
                if ($attributes -eq 0) {
                    if ($nameRva -lt $imageBase) { throw 'Malformed PE: delay-import VA is below ImageBase.' }
                    $nameRva -= $imageBase
                }
            }
            if ($nameRva -eq 0) { throw 'Malformed PE: missing imported library name RVA.' }
            $name = Read-PeLibraryName $nameRva
            if (($kind -eq 'Direct' -or -not $DirectOnly) -and $seen.Add($name)) { $names.Add($name) }
        }
        if (-not $terminated) { throw 'Malformed PE: import directory has no bounded terminator.' }
    }
    # Emit only after every table validates, so a late error cannot leak a
    # partially trusted import list to a caller that chooses a loader proxy.
    foreach ($name in $names) { Write-Output $name }
}
