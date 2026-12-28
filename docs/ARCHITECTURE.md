# Architecture

This is an experimental, independently implemented Windows x64 native replay
tool. Its candidate profile targets the Ragna-era Steam build 27060441. World,
rollback, and replay-reader facts were updated from
[Sevoii/StriveFrameViewer v1.15](https://github.com/Sevoii/StriveFrameViewer/tree/8560bd7ce2914984503faa42467429f86f5b9f4c),
commit `8560bd7ce2914984503faa42467429f86f5b9f4c`, and combined with
replay-takeover bindings researched from WistfulHopes' `replay-0.2.5` release.
That combination has not been verified in GGST. Matching signatures or passing
portable tests does not establish compatibility with the current Steam patch.

## Components

| Component | Responsibility |
| --- | --- |
| `include/takeover/session.hpp`, `src/session.cpp` | Portable command ordering, checkpoint ownership, selected player, pause, and single-step state. |
| `include/takeover/pattern.hpp`, `src/pattern.cpp` | Signature parsing, unique byte-pattern matching, and signed relative-address resolution. |
| `native/profile.hpp` | Candidate Ragna / Steam 27060441 world, rollback, and reader facts plus replay-specific bindings. This is the boundary to update after a game patch. |
| `native/plugin.cpp` | Windows memory checks, native function discovery and hooks, hotkeys, game snapshots, input routing, and diagnostics. |
| `scripts/Install.ps1`, `scripts/Uninstall.ps1` | Explicit installation ownership and preservation of existing game-directory files. |

The native target builds as `GGSTReplayTakeover.asi`. Ultimate ASI Loader x64
loads it and calls the exported `InitializeASI` outside the Windows loader lock.
`DllMain` only records the module handle. Static CRT thread notifications remain
enabled. The tool does not require the upstream UE4SS replay DLL. Do not run two takeover
implementations together: both may hook the same functions or use the same game
rollback resources.

MinHook supplies x64 detours and is fetched at a pinned source revision during
the Windows build. Its license notices accompany binary packages. No upstream
replay-mod source or game executable is bundled here.

## Discovery and activation

Initialization checks the executable filename and x64 PE headers. Each required
function signature must match exactly once across executable sections. Relative
references use signed 32-bit displacement decoding, and the input-mapping global
must lie in writable executable data. Missing or ambiguous discoveries leave
the plugin inactive and produce a diagnostic log entry. The hook set is created
before it is enabled; failed setup removes the hooks created by that attempt.

The save signature includes the actual `0x8760` backup-record stride, rather
than only its function prologue. This deliberately rejects the older `0x8740`
layout even when the prologues match. The profile regression suite reproduces
that collision with synthetic bytes; it does not test a real executable.

Discovery validates addresses, not the semantics of a new game build. A later
patch may preserve a function signature while changing a structure layout.
Runtime permission and bounds checks reduce invalid access but cannot prove
that an accessible address still represents the expected game object.

The plugin resolves `GWorld`, follows it to the game-common object, and reads
the mode there; it no longer hooks the tiny mode getter. An eligible context
requires replay mode, the world's active game-state pointer to equal the battle
being updated, and that battle's network flag to be false. The replay peer
array is resolved directly from its executable reference rather than through
the former replay-manager getter.

The system hook observes the controller owner. The match hook advances a
lifecycle epoch. Replay commands are accepted on the atomically established
battle owner thread, while the game is foreground, only when that eligible
context is available. Eligibility is rechecked at native input/replay hooks.
Other game modes pass through the original functions without checkpoint or
input substitution.

## Session and checkpoint ownership

A `SessionContext` identifies the battle object, engine, replay manager,
rollback owner, and round. Changing any identity discards the portable
checkpoint, input selection, pause, and pending step. Leaving replay or observing
a new match also invalidates the session. This protects against restoring a
snapshot into a different live replay; the manual acceptance gate must verify
that every replay lifecycle transition is observed.

The portable controller owns no game pointers beyond context identities and
makes no memory writes. Its `Backend` interface has two operations:

- `capture(context)` preserves a simulation snapshot and the six replay reader
  heads under that exact context.
- `restore(context)` restores the snapshot and reader heads, or reports failure.

The native backend uses the game's own rollback save/restore functions rather
than copying the entire engine object. The candidate rollback layout has a raw
backup-buffer pointer at `+0x10`, ring capacity at `+0x8`, and `0x8760` bytes per
record. Capture uses the last ring slot dynamically instead of assuming slot
19. It temporarily sets the predecessor index, invokes the save routine, checks
the resulting index, copies out the bookmark, and restores the prior slot bytes,
index, and save bookkeeping. The process-local bookmark remains separate from
the rolling ring.

Restore temporarily places that bookmark in the last slot, calls the native
rollback routine with its boolean return ABI, and checks both the return value
and resulting ring index. It preserves the overwritten live slot, resets
rollback control fields, and restores all six reader heads. The backing buffer,
capacity, and replay peer-buffer identities must still match. Unused peer
buffers may be null; their identities are tracked without dereferencing them.
These layout and side-effect assumptions still require game validation. A
checkpoint cannot survive restarting the game and is not a portable replay file.

Takeover and retry require a successfully captured checkpoint. Retry retains the
selected player. Release restores the saved replay first and then returns both
players to original playback, retaining the bookmark for another attempt.
Restoration failure clears the checkpoint, input override, pause, and pending
step. Backend exceptions are treated as operation failure.
The native hotkey path rejects F6 while a player is selected: F10 must restore
and release first, so replacement capture cannot silently pair divergent battle
state with old reader positions.

## Battle timing and input routing

The battle hook refreshes the replay context and polls edge-triggered hotkeys.
Pause suppresses a battle update; a step permits one update and remains paused.
Multiple step requests before the next update coalesce into one. This means
"one frame" depends on the actual game's battle-update cadence and requires
in-game verification.

Retry and release are deferred to the replay-update boundary, where simulation
restoration and replay reader restoration occur together. A pending restore
permits a battle call even while paused so it can reach that boundary. The
surrounding game's update order determines the first visible post-restore
frame; this is part of the acceptance plan, not a portable-test guarantee.

For P1, the input hook selects analyzer slot 0; for P2, slot 3. It reads the
active local controller's raw key flags and calls the game's own key mapping
function so the player's normal bindings are honored. Input for other analyzer
slots follows the original path. The replay hook coordinates playback while
live control is selected. Correct opponent playback, controller mapping, and
repeated restoration remain native game tests.

## Installation and lifetime

Installation validates the supplied package, x64 loader, game location, and
stopped process before copying. Existing unmanaged files are not overwritten.
An installation manifest records only the files installed by this tool and
their hashes. Uninstallation removes unchanged owned files and preserves an
existing loader, other mods, changed files, and logs.

The INI and log live beside the ASI. `Enable=0` prevents hooks on the next launch.
The plugin remains loaded until process exit; hot unloading is unsupported.
Close GGST before installation, replacement, disabling, or removal.
