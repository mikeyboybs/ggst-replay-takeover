# GGST Replay Takeover

An experimental native replay practice tool for **Guilty Gear Strive on Windows Steam**. Version **0.3.0** implements a keyboard **B** toggle: arm takeover, return the assigned controller to neutral, then make a movement or attack to save the replay position and take control of that controller's assigned player. Retry, pause, and single-frame advance are also implemented in source.

**The distributed build is intentionally inactive.** Its exact executable SHA-256 approval catalog, `approved_builds()`, is empty. The ASI can load and log the executable hash, but it refuses to install any hooks for an unapproved executable. No INI setting bypasses this lock.

**Version 0.3.0 replaces the earlier control workflow.** Version 0.2.0 also has the executable lock; its controls required manual player selection. Historical 0.1 artifacts predate the lock and replay-permit hardening and must not be used for the strict replay-only requirement.

**Replay only is a hard requirement.** Online matches, local live matches, training, menus, and unknown states must receive the game's original behavior. An approved executable would still need a fresh replay permit for every operation: matching world and battle identities, replay mode, a known false network flag, the active replay manager, and both active input streams positively reading replay data. Losing that permit clears takeover, pause, bookmarks, and queued work.

The candidate ABI targets the **Ragna patch / Steam build 27060441**, using [StriveFrameViewer v1.15](https://github.com/Sevoii/StriveFrameViewer/releases/tag/v1.15) layout facts and replay-input bindings researched from [WistfulHopes' replay-0.2.5 release](https://github.com/WistfulHopes/UE4SSMods/releases/tag/replay-0.2.5). That combination and its exclusion of live play have **not** been validated in GGST. Source inspection, signatures, compilation, and synthetic tests cannot establish that guarantee on an actual game build.

## Automatic takeover after executable approval

These controls have no effect in the current locked build. After an executable passes the [game acceptance tests](docs/TESTING.md) and is admitted with verified controller-assignment fields, they apply only while an eligible replay is open and the game is focused.

Press keyboard **B** once to arm takeover. Release B and every held movement or attack, then make a new movement or attack on the main active controller. That first mapped battle input captures the bookmark and selects the player explicitly assigned to that controller. Holding B, holding a direction before arming, or mapping B to an attack cannot start takeover without that release and neutral interval. Start and Select do not trigger takeover.

The tool reads the game's main controller and explicit P1/P2 assignments. Controller 0 may belong to P2 and controller 3 to P1; controller number and stage position never choose the player. An unreadable, missing, or ambiguous assignment prevents automatic takeover. The required assignment-field offsets are currently unknown and are not guessed. Even a future approved executable remains inactive without its verified assignment layout.

| Key | Action |
| --- | --- |
| B | Toggle automatic takeover on/off |
| F3 | Pause / resume while takeover is enabled |
| F4 | Advance one frame while enabled and paused |
| F6 | Save an optional bookmark while armed, before controlling a player |
| F9 | Retry the current bookmark, keeping the assigned player during takeover |
| F10 | Disable takeover; the same stop operation as B off |

F7/F8 no longer select a player. The game's controller assignment selects the side automatically. F3/F4/F6/F9 do nothing while the toggle is off; F6 is rejected during active takeover. The first automatic input captures its own bookmark even if F6 saved one while armed. Starting automatic control resumes a paused replay.

Press B again, or F10, to stop. During active takeover, live input stops immediately and bookmark restoration waits for the safe replay-update boundary. The tool then turns fully off and clears pause and the bookmark. Turning off while merely armed clears that state without restoring the engine. Focus, device, or assignment loss during active takeover also requests this stop. If the replay context is lost, pending work is discarded without restoring an old context or transferring control to another player.

Live input uses the game's own button mapping. F9 restores the simulation and all six replay reader positions while retaining the assigned side, so the same controller can make the next attempt. Bookmarks are process-local and expire on a replay, match, or round change. One bookmark is available; there is no arbitrary seeking or disk save-state support. Controls are fixed.

The log beside the installed ASI records executable approval or rejection and initialization diagnostics. An admitted build also records context and command outcomes. There is no in-game overlay. A startup log does not mean hooks were installed or a bookmark was saved.

## Windows installation

1. Download the **0.3.0** `GGSTReplayTakeover-windows-x64` artifact from a successful [Build and test workflow](https://github.com/mikeyboybs/ggst-replay-takeover/actions/workflows/build.yml) and extract the outer artifact ZIP, then the contained release ZIP. Check the version and its locked status.
2. Download the **x64 dinput8** build of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases). Extract its `dinput8.dll`. This loader is an external dependency; it is not bundled.
3. Close GGST. In PowerShell, from the extracted release directory, run:

   ```powershell
   .\scripts\Install.ps1 -GameDirectory 'C:\Program Files (x86)\Steam\steamapps\common\GUILTY GEAR STRIVE' -LoaderPath 'C:\Downloads\UAL-x64\dinput8.dll'
   ```

The installer accepts the Steam game root or `RED\Binaries\Win64`. It reads the executable's direct PE imports and names the supplied loader after a supported library the game actually imports. It no longer assumes `dinput8.dll` will load. The ASI and configuration go under `RED\Binaries\Win64\scripts`; ownership hashes cover the selected loader as well. If PowerShell blocks a downloaded script, inspect it and use `Unblock-File` for the reviewed scripts according to your local policy.

Installing the current build checks loading and hash diagnostics only; the empty approval catalog keeps every game executable inactive.

If you already have **Ultimate ASI Loader x64** installed under a supported name imported by this game, omit `-LoaderPath` and explicitly pass `-UseExistingAsiLoader`. When needed, `-LoaderName version.dll` (or another supported imported name) selects it explicitly. Do not use that flag for an arbitrary DLL: an x64 PE check does not identify its loader implementation. Leave Ultimate ASI Loader's default `DontLoadFromDllMain=1` enabled; this plugin initializes through its `InitializeASI` callback.

UE4SS and the reference frame-viewer/takeover mod are not dependencies. Do not enable another replay takeover or a mod that hooks the same game functions alongside this one. The installer refuses to replace an existing unmanaged DLL or configuration. It does not automatically migrate other mod loaders. An executable import establishes a loader-name candidate; only an actual startup log or readable process module list establishes that the loader ran.

### Existing installation has no startup log

Earlier installers always used `dinput8.dll`. A reported GGST installation did not load that library, so no plugin startup log appeared. Close GGST and run the updated repair tool:

```powershell
.\scripts\Repair-Loader.ps1 -GameDirectory 'G:\SteamLibrary\steamapps\common\GUILTY GEAR STRIVE'
```

It reads the actual executable imports, renames only the single unchanged loader owned by the existing installation manifest, and updates that manifest. It refuses collisions, modified files, unknown/unowned loaders, and unsupported import layouts. The ASI, configuration, executable and native verification catalog are unchanged. Use the updated uninstaller after repair, since older scripts only recognize `dinput8.dll` ownership.

For read-only file/import/hash/runtime diagnostics, run:

```powershell
.\scripts\Diagnose.ps1 -GameDirectory 'G:\SteamLibrary\steamapps\common\GUILTY GEAR STRIVE'
```

Keep GGST at its main menu to inspect loaded modules. If process details cannot be read, the report says runtime status is unknown; it does not interpret an unreadable module list as proof of a missing loader.

`Enable=0` in `scripts\GGSTReplayTakeover.ini` disables initialization on the next launch. Configuration cannot approve an executable or unlock hooks. To uninstall, close GGST and run:

```powershell
.\scripts\Uninstall.ps1 -GameDirectory 'C:\Program Files (x86)\Steam\steamapps\common\GUILTY GEAR STRIVE'
```

Uninstall removes only unchanged files listed in its manifest. A loader supplied by this installer is owned; an existing loader is not. Edited files require manual review, and the generated log is retained. Quit the game before updating or uninstalling; hot unloading is unsupported.

## Build

Windows requires Visual Studio 2022 with Desktop development with C++, Git, and CMake 3.24 or later:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The plugin is `build\Release\GGSTReplayTakeover.asi`. CMake fetches the pinned MinHook 1.3.4 source. Linux can build the portable session, automatic takeover, assignment, and guard tests without fetching a Windows dependency:

```sh
cmake -S . -B build -DTAKEOVER_BUILD_NATIVE=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Windows CI package also contains the installer, configuration, and license notices. See [architecture](docs/ARCHITECTURE.md) and [testing](docs/TESTING.md) for the replay boundary and executable admission requirements.

## Compatibility and provenance

Executable approval precedes hook installation. For an admitted executable, required signatures must resolve uniquely, relative references and memory ranges must validate, and paired fresh replay-state observations must agree before an operation proceeds. Guards run again after game callbacks; nested callbacks pass through without starting another mod operation. A lost or uncertain context cancels pending work and returns control to the original game functions.

The save-function signature includes the candidate `0x8760` slot stride, rejecting the older GGST 2.00 `0x8740` layout. This is one ABI check, not proof of compatibility. The approval catalog remains empty until exact-executable replay behavior, controller assignment fields, and negative tests for local live, online, training, and transitions are recorded and reviewed. No configuration can supply assignment offsets or bypass admission.

Inspired by [WistfulHopes/UE4SSMods](https://github.com/WistfulHopes/UE4SSMods) and its Strive frame viewer lineage. This repository contains an original controller and native adapter, not a redistributed upstream mod. See [third-party notices](THIRD_PARTY_NOTICES.md). This project is unofficial and is not affiliated with Arc System Works.
