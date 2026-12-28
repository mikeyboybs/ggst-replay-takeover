# GGST Replay Takeover

An experimental native replay practice tool for **Guilty Gear Strive on Windows Steam**. Save a position in a replay, control either player with your normal game bindings, and retry that position. Includes pause and single-frame advance.

**Status: implementation and automated tests, awaiting in-game validation.** The current candidate targets the **Ragna patch / Steam build 27060441**, using newer rollback and world-layout facts from [StriveFrameViewer v1.15](https://github.com/Sevoii/StriveFrameViewer/releases/tag/v1.15) together with replay-input bindings researched from [WistfulHopes' replay-0.2.5 release](https://github.com/WistfulHopes/UE4SSMods/releases/tag/replay-0.2.5). Their combined compatibility has **not** been established in-game. This is a development build, not a verified replacement for the reference mod.

## Controls

Open a replay in GGST and keep the game window focused.

| Key | Action |
| --- | --- |
| F3 | Pause / resume simulation |
| F4 | Advance one simulation frame while paused |
| F6 | Save a bookmark before takeover (use F10 before replacing it) |
| F7 | Take over P1 after saving |
| F8 | Take over P2 after saving |
| F9 | Retry the bookmark, keeping your selected player |
| F10 | Restore the bookmark and return control to the replay |

Your main controller supplies live input using the game's own button mapping. Retry restores the simulation and all six replay reader positions. Bookmarks are process-local and expire on a replay, match, or round change. One bookmark is available; there is no arbitrary seeking or disk save-state support. Controls are fixed in this first version.

The log beside the installed ASI records startup, signature resolution, context changes, and command outcomes. There is no in-game overlay yet. A rejected command does not mean a bookmark was saved.

## Windows installation

1. Download the `GGSTReplayTakeover-windows-x64` artifact from a successful [Build and test workflow](https://github.com/mikeyboybs/ggst-replay-takeover/actions/workflows/build.yml) and extract the outer artifact ZIP, then the contained release ZIP.
2. Download the **x64 dinput8** build of [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases). Extract its `dinput8.dll`. This loader is an external dependency; it is not bundled.
3. Close GGST. In PowerShell, from the extracted release directory, run:

   ```powershell
   .\scripts\Install.ps1 -GameDirectory 'C:\Program Files (x86)\Steam\steamapps\common\GUILTY GEAR STRIVE' -LoaderPath 'C:\Downloads\UAL-x64\dinput8.dll'
   ```

The installer accepts the Steam game root or `RED\Binaries\Win64`. It installs the mod under `RED\Binaries\Win64\scripts` and records ownership hashes. If PowerShell blocks a downloaded script, inspect it and use `Unblock-File` for the reviewed scripts according to your local policy.

If you already have **Ultimate ASI Loader x64** installed as `dinput8.dll`, omit `-LoaderPath` and explicitly pass `-UseExistingAsiLoader`. Do not use that flag for an arbitrary DLL: an x64 PE check does not identify its loader implementation. Leave Ultimate ASI Loader's default `DontLoadFromDllMain=1` enabled; this plugin initializes through its `InitializeASI` callback.

UE4SS and the reference frame-viewer/takeover mod are not dependencies. Do not enable another replay takeover or a mod that hooks the same game functions alongside this one. The installer refuses to replace an existing unmanaged DLL or configuration. It does not automatically migrate other mod loaders.

To disable the tool, close GGST and set `Enable=0` in `scripts\GGSTReplayTakeover.ini`. To uninstall:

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

The plugin is `build\Release\GGSTReplayTakeover.asi`. CMake fetches the pinned MinHook 1.3.4 source. Linux can build the portable controller and signature tests without fetching a Windows dependency:

```sh
cmake -S . -B build -DTAKEOVER_BUILD_NATIVE=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Windows CI package also contains the installer, configuration, and license notices. See [architecture](docs/ARCHITECTURE.md) and [testing](docs/TESTING.md) for boundaries and the remaining real-game acceptance checklist.

## Compatibility and provenance

The native adapter permits takeover only in the active world's offline replay mode. It requires every signature to resolve uniquely in executable sections before enabling hooks, validates signed relative references, checks pointer regions and backup-buffer bounds, and invalidates checkpoints when their context changes. The save-function signature includes the current `0x8760` slot stride, rejecting the older GGST 2.00 `0x8740` layout. These checks reduce accidental misuse; signatures cannot prove that every other internal layout is unchanged. Online matches and training mode are outside this version's scope.

Inspired by [WistfulHopes/UE4SSMods](https://github.com/WistfulHopes/UE4SSMods) and its Strive frame viewer lineage. This repository contains an original controller and native adapter, not a redistributed upstream mod. See [third-party notices](THIRD_PARTY_NOTICES.md). This project is unofficial and is not affiliated with Arc System Works.
