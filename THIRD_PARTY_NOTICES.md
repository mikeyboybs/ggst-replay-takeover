# Third-party notices and interoperability references

The project's original implementation is covered by the root MIT license.

## MinHook

Windows builds statically link [MinHook](https://github.com/TsudaKageyu/minhook) v1.3.4, commit `c3fcafdc10146beb5919319d0683e44e3c30d537`. Its BSD and bundled HDE notices are copied unchanged to `MINHOOK-LICENSE.txt` in the build directory and Windows package. That file must accompany binary redistribution.

## Ultimate ASI Loader

[Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) is a separately installed dependency under its own MIT license. This project does not distribute its binaries. The plugin uses its documented `InitializeASI` entry point outside the loader lock, with default `DontLoadFromDllMain=1`.

## GGST interoperability research

The original replay-input ABI and mechanism were researched from [WistfulHopes/UE4SSMods, tag replay-0.2.5](https://github.com/WistfulHopes/UE4SSMods/tree/replay-0.2.5), commit `e0be42ae133b9be6eeea881a690a1c4b031f596b`, particularly `StriveFrameData/src/dllmain.cpp`, `include/arcsys.h`, and `src/arcsys.cpp`. That release targets GGST 2.00; its rollback layout is deliberately rejected by this newer candidate. The release identifies its authors/lineage as WistfulHopes, pbozai, and Sevoi/Sevoii. The upstream repository did not expose a license at the researched revision.

Current rollback, world and replay-reader facts were researched from [Sevoii/StriveFrameViewer v1.15](https://github.com/Sevoii/StriveFrameViewer/tree/v1.15), commit `8560bd7ce2914984503faa42467429f86f5b9f4c`, which identifies the Ragna patch and Steam build `27060441`. In particular, it establishes a raw rollback buffer with `0x8760` byte records, capacity at `+0x8`, a boolean rollback result, and updated global-discovery signatures. This repository combines those facts with the original replay-input mechanism; that integration is not an upstream-supported compatibility claim. No upstream source files or release binaries are vendored here.

The byte signatures and structure offsets describe the external game's interface; they do not constitute a verified current-patch compatibility claim. UE4SS, PolyHook, hitbox rendering, frame bars, upstream assets, and game binaries are not included.
