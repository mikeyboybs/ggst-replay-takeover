# Repair a loader that never starts

This tools-only bundle repairs an existing installation made by the takeover
installer. It includes no game, ASI, or replacement loader binaries.

1. Close Guilty Gear Strive.
2. Extract `GGSTLoaderFix.zip` into `Downloads\GGSTLoaderFix`.
3. Run in PowerShell:

   ```powershell
   & "$env:USERPROFILE\Downloads\GGSTLoaderFix\Repair-Loader.ps1" -GameDirectory 'G:\SteamLibrary\steamapps\common\GUILTY GEAR STRIVE'
   ```

The script checks the executable's direct imports and the existing ownership
manifest. It selects a supported Ultimate ASI Loader name present in those
imports, renames only the single unchanged loader owned by our installation,
and updates only that manifest path. It refuses modified or unowned files,
collisions, a running game, and unsupported/malformed import evidence. There
is no fallback that guesses a name. Failure rolls back the rename when possible;
a concurrent change is preserved and reported for manual review.

After a successful repair, launch GGST to the main menu and close it. Read:

```powershell
Get-Content -LiteralPath 'G:\SteamLibrary\steamapps\common\GUILTY GEAR STRIVE\RED\Binaries\Win64\scripts\GGSTReplayTakeover.log'
```

The actual startup result must still be checked. A matching import alone does
not prove that the loader or plugin initialized. The native replay controls
remain locked: this repair does not approve a game executable, change the ASI
or INI, or relax replay-only requirements.

`Diagnose.ps1 -GameDirectory <folder>` collects read-only import, file, hash,
and optional running-process information. An unreadable module list is reported
as unknown. `Uninstall.ps1` in this bundle recognizes the repaired loader name;
use it instead of an older uninstaller that only recognized `dinput8.dll`.
