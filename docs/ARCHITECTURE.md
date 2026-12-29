# Architecture

Version 0.3.0 is an experimental, independently implemented Windows x64 native
replay tool with B-toggle automatic takeover. Its candidate profile targets the
Ragna-era Steam build 27060441. World,
rollback, and replay-reader facts were updated from
[Sevoii/StriveFrameViewer v1.15](https://github.com/Sevoii/StriveFrameViewer/tree/8560bd7ce2914984503faa42467429f86f5b9f4c),
commit `8560bd7ce2914984503faa42467429f86f5b9f4c`, and combined with
replay-takeover bindings researched from WistfulHopes' `replay-0.2.5` release.
That combination has not been verified in GGST. Matching signatures or passing
portable tests does not establish compatibility or exclusion of live matches.
The exact executable SHA-256 catalog, `approved_builds()`, is currently empty:
the distributed ASI installs no game hooks for any executable.

## Components

| Component | Responsibility |
| --- | --- |
| `include/takeover/session.hpp`, `src/session.cpp` | Portable command ordering, checkpoint ownership, selected player, pause, and single-step state. |
| `include/takeover/auto_takeover.hpp`, `src/auto_takeover.cpp` | Edge-triggered B toggle, neutral gating, assigned-controller ownership, and automatic start/stop policy. |
| `include/takeover/controller_assignment.hpp`, `src/controller_assignment.cpp` | Resolve the main controller against explicit P1/P2 assignments without inferring side from controller index. |
| `include/takeover/pattern.hpp`, `src/pattern.cpp` | Signature parsing, unique byte-pattern matching, and signed relative-address resolution. |
| `include/takeover/replay_guard.hpp`, `src/replay_guard.cpp` | Paired replay evidence, invalidation, and authorization for commands and simulation suppression. |
| `include/takeover/verified_build.hpp`, `src/verified_build.cpp` | Exact executable admission and the deliberately empty production catalog. |
| `native/profile.hpp` | Candidate Ragna / Steam 27060441 world, rollback, and reader facts plus replay-specific bindings. This is the boundary to update after a game patch. |
| `native/plugin.cpp`, `native/executable_hash.cpp` | Windows executable hashing, memory checks, guarded hooks, hotkeys, game snapshots, input routing, and diagnostics. |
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

## Executable approval and discovery

Initialization checks the executable and hashes its file with SHA-256 before
installing hooks. Only an exact hash in the compiled approval catalog can
proceed. The empty catalog therefore leaves all current installations inactive,
with a diagnostic hash and rejection reason. INI settings cannot add approval,
ignore a mismatch, or bypass this boundary. A game update requires a separately
validated catalog entry; matching filenames or Steam version labels do not
authorize it.

Every admitted executable must also provide a verified
`ControllerAssignmentLayout`. It records separate GameCommon-relative P1/P2 pad
field offsets, two one-byte assignment-boolean offsets, and whether the pad
fields are bytes or DWORDs. Widths, bounds, distinct offsets, and nonoverlapping
field ranges are checked before discovery or hooks. A missing or invalid layout
keeps the entire native runtime inactive, even if the executable hash matches.
The actual assignment offsets are currently unknown; none are invented or
provided through configuration. The production approval catalog remains empty.

For an admitted executable, each required function signature must match exactly
once across executable sections. Relative references use signed 32-bit decoding,
and memory ranges and global locations must validate. Missing or ambiguous
discovery leaves the plugin inactive. The hook set is created before it is
enabled; failed setup removes hooks created by that attempt.

The save signature includes the actual `0x8760` backup-record stride, rather
than only its function prologue. This deliberately rejects the older `0x8740`
layout even when the prologues match. The profile regression suite reproduces
that collision with synthetic bytes; it does not test a real executable.

Discovery validates addresses, not the semantics of a new game build. A later
patch may preserve a function signature while changing a structure layout.
Runtime permission and bounds checks reduce invalid access but cannot prove
that an accessible address still represents the expected game object.

## Replay permits

Every feature requires a fresh replay permit on the established battle thread.
Paired observations must agree on the same world, game-common object, active
battle, engine, rollback owner, round, replay manager, and lifecycle epoch.
`GWorld` supplies the world; the world's game-state pointer must identify the
exact battle being updated. The mode must equal replay (`0x17`), the network
flag must be readable and false, and the battle's replay-manager pointer at
`+0xC70` must be present. Replay callbacks must identify that exact manager.

The global replay peer array is resolved from an executable reference. Both
active peers, 0 and 3, must positively report `READ_ONCE` (2) or `READ_LOOP` (3)
at `OperationType +0x20`. Recording (`WRITE`, 1), network operations (4 or 5),
missing fields, inconsistent observations, and all other values deny a permit.
Network false alone never establishes replay activity. Local live matches and
training are denied as well as online matches.

The same boundary covers pause, step, capture, restore, input substitution, and
replay-update suppression. Backends check the expected permit before mutation;
hooks check again after calls into game code. A mutation-depth guard makes
nested callbacks pass through without starting another mod operation. Temporary
changes already made, such as the input-mapping flag, are cleaned up before
the operation is abandoned.

Permit loss clears the automatic phase, cached live input, selected player,
checkpoint, pause, pending step, and deferred restore. No old-context snapshot is
restored. The original game behavior resumes. A match hook advances the
lifecycle epoch; expected identities are copied for an operation so callback
reentry cannot silently reuse a changed session. Foreground focus is also
required for hotkey commands.

These checks implement a strict replay boundary, but depend on the profiled
ABI. They are not an established guarantee for an untested executable. The hash
catalog remains empty until controlled game tests establish that exact build's
replay behavior and exclusion of live play.

## Session and checkpoint ownership

A `SessionContext` identifies the battle object, engine, replay peer storage,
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
selected player. The internal Release command restores the saved replay first
and returns both players to original playback. Although the portable Session
retains that bookmark, the native automatic-stop path then clears the session,
pause, and bookmark when it reaches Off.
Restoration failure clears the checkpoint, input override, pause, and pending
step. Backend exceptions are treated as operation failure.
The native hotkey path rejects F6 while a player is selected. An optional F6
bookmark is allowed while armed; automatic startup captures a new bookmark at
the first eligible battle input rather than reusing an earlier arming position.
Replacement capture cannot silently pair divergent battle state with old reader
positions.

## Battle timing and input routing

The battle hook refreshes the replay context and samples keyboard B every time,
including denied or unfocused observations, to synchronize its edge latch. The
first sample never interprets an already held B as a press. Holding B or carrying
it across a mode/focus boundary cannot manufacture another toggle edge.

The portable automation phases are Off, Armed, Starting, Active, and Stopping.
A focused B press in an eligible replay changes Off to Armed. B alone does not
capture or select a player. After B is released, the same assigned controller
must supply a neutral mapped battle-input sample before a later movement or
attack can start takeover. A direction held before arming, a held B mapped to an
attack, missing input, or changing controller assignment resets that neutral
requirement. Start/Select flags are excluded before battle mapping and cannot
start takeover; a menu-only or unavailable sample requires fresh neutral input.

GameCommon's main quadrant identifies the active controller, not its side. The
native adapter reads both explicit P1/P2 assignment records using the admitted
executable's layout. Assigned flags must be readable 0/1 values and assigned pad
numbers must be 0..3. An unassigned record's pad value is ignored. Exactly one
side must name the main controller. Both records must be readable: an unknown
peer cannot conceal duplicate assignment. There is no pad-0-to-P1 fallback.
The device pointer, pad, and side are sampled twice and must agree under the
same fresh replay permit.

The first nonzero mapped movement/attack after neutral enters Starting. The
native adapter rechecks replay authority and controller ownership, captures the
bookmark, selects that controller's explicit side, and resumes any pause before
committing Active. Each active frame caches mapped input bound to the replay
revision and that exact device/pad/side. The input hook accepts it only after
fresh focus, assignment, revision, and permit checks. P1 uses analyzer slot 0;
P2 uses slot 3. Other analyzers follow the original path. No F7/F8 manual side
selection remains. Correct opponent playback and normal game bindings still
require native game validation.

B off or F10 requests Stopping during active takeover. Cached live input is
discarded immediately; Stopping cannot inject more input or silently select a
new side. Release is deferred to the safe replay-update boundary so simulation
and all reader heads restore together. Completion then clears the automation
and session to Off. Turning off while only Armed clears pause and any optional
bookmark without engine restoration. During Active, focus loss, missing device
or mapped input, disconnect, and assignment changes use the same stop path. A
restore is attempted only while the original replay permit remains valid;
context loss cancels it instead of restoring old state.

F3/F4/F6/F9 are accepted only while automation is enabled and focused in replay.
Pause suppresses a battle update; a step permits one update and remains paused.
Multiple step requests coalesce. Retry is deferred to the replay-update boundary
and retains the active side and automatic state for the next input attempt. A
pending retry or stop permits a battle call even while paused so it can reach
that boundary. F9 preserves pause; a completed B-off/F10 stop clears it. Actual
frame cadence and the first visible post-restore frame remain game tests.

## Installation and lifetime

Installation validates the supplied package, x64 loader, game location, and
stopped process before copying. Existing unmanaged files are not overwritten.
An installation manifest records only the files installed by this tool and
their hashes. Uninstallation removes unchanged owned files and preserves an
existing loader, other mods, changed files, and logs.

The INI and log live beside the ASI. `Enable=0` disables initialization on the next
launch; configuration cannot approve a build or unlock hooks. The plugin remains
loaded until process exit, including when it rejects an executable. Hot unloading
is unsupported. Close GGST before installation, replacement, disabling, or removal.
