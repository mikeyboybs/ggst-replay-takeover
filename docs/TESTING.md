# Testing and acceptance

The native game acceptance gate is pending. Version 0.3.0's exact executable
SHA-256 catalog, `approved_builds()`, is empty. The distributed ASI hashes the
executable and refuses all hook installation for unapproved hashes; loading the
ASI does not activate B or any other controls. No INI override exists. Version
0.2.0 also carried this lock; 0.3.0 replaces its manual side-selection workflow
with automatic controller-assigned takeover. Earlier 0.1 artifacts predate the
lock and must not be used for the strict replay-only requirement.

GGST, a Windows game process, a controller, and a real replay are not available
in the Linux development environment. The candidate Ragna / Steam build 27060441
profile combines newer layout facts with older takeover bindings. Portable tests
and Windows compilation cannot establish compatibility or guarantee exclusion
of local and online live matches.

Version 0.2.0 revision `286dbfd9944c77d0268939db87ce87f7b0086c1e` passed
Linux and Windows CI in [GitHub Actions run
52406078607](https://github.com/mikeyboybs/ggst-replay-takeover/actions/runs/52406078607),
including six Windows CTest suites, the native ASI lock-loading test, and six
installer scenarios. The same revision cross-built with llvm-mingw 20261215;
its AMD64 PE export, runtime imports, empty catalog source, archive contents,
and packaged installer were checked. This is evidence for the earlier locked
runtime, not acceptance of 0.3.0's automatic takeover or real game behavior.
The new automatic and controller-assignment paths need their current checks and
the controlled exact-executable tests below. Native game acceptance remains
pending.

## Automated checks

Build and run the portable suites with a C++20 compiler and CMake 3.24 or newer:

```sh
cmake -S . -B build -DTAKEOVER_BUILD_NATIVE=OFF -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The session suite covers command rejection before replay/save, exact context
ownership, restoration of a synthetic simulation and all six reader positions,
P1/P2 selection, retry versus release, capture/restore failure and exceptions,
lifecycle invalidation, pause, and bounded step consumption. The pattern suite
covers parsing, match uniqueness, wildcard behavior, and signed relative
references. The third suite, `profile`, reproduces a save-prologue collision
between the old `0x8740` and candidate `0x8760` record layouts. It checks that the
full stride-bearing signature accepts the candidate fixture and rejects legacy
and changed-stride fixtures. These suites use synthetic data, not real game ABI
or native hook behavior.

The `replay_guard` suite covers denied live/local/training/unknown states,
changing observations, identity and epoch changes, invalidation, and reentrant
backend revocation. The `verified_build` suite covers exact canonical digests,
malformed identities, and the empty production catalog. These two additional
portable suites validate policy logic; they do not demonstrate that real game
fields have those meanings.

The `auto_takeover` suite covers B press/hold edges, startup and mode/focus latch
synchronization, required B release and neutral battle input, arming without
capture, automatic start, active ownership, stop completion, assignment loss,
and context invalidation. The `controller_assignment` suite covers explicit
P1/P2 records, controller 3 assigned to P1 and controller 0 to P2, reassignment,
duplicates, unreadable records, invalid assigned pads, and ignored unassigned
sentinels. These fixtures test portable policy. They cannot establish the native
assignment offsets, keyboard/game binding behavior, or controller lifecycle on
GGST.

On Windows x64 with Visual Studio 2022 C++ tools:

```powershell
cmake -S . -B build -A x64 -DTAKEOVER_BUILD_NATIVE=ON -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
powershell -NoProfile -File tests/installer_tests.ps1
powershell -NoProfile -File tests/pe_import_tests.ps1
powershell -NoProfile -File tests/loader_repair_tests.ps1
```

The installer fixture scenarios exercise missing/existing/owned loader cases,
idempotence, changed configuration, unmanaged-file collisions, architecture
rejection, and invalid manifests. They do not load a DLL or run GGST.

Loader-selection fixtures also reproduce an executable that imports `version.dll`
but not `dinput8.dll`, verify selection from direct imports, and reject unused
explicit names, unsupported imports, and conflicting existing proxies. PE parser
fixtures cover normal and delay tables, bounded RVA mapping and malformed input.
Repair fixtures exercise owned-loader migration, manifest preservation,
idempotence, collisions and modified/unowned file rejection. These are synthetic
installation checks; they do not establish actual GGST loader startup.

The Windows-only `native_lock` fixture loads the actual ASI into a test process
named `GGST-Win64-Shipping.exe`. It checks that a real executable hash is logged
and initialization stops before discovery or hooks, despite `Enable=1` and
override-like INI keys. This exercises native rejection, not GGST or live-match
behavior.

## Exact-executable admission

Admitting a hash requires reviewed evidence from controlled validation of that
exact executable. Record its SHA-256 and Steam build, plugin commit, Windows and
ASI loader versions, controller and bindings, Steam Input setting, installed
mods, logs, and expected versus observed results below. Establish the candidate
`0x8760` layout, ring capacity, replay-manager identity, and active peer operation
values on that executable. A version label or successful signature scan cannot
substitute for the executable hash.

Admission must separately establish the exact executable's controller assignment
layout: both P1/P2 pad-field offsets, the two one-byte assignment-boolean offsets,
and whether the pad fields are bytes or DWORDs. Confirm that the main quadrant
identifies the intended active controller and that its side comes from those
explicit records. Verify readable 0/1 flags, unassigned sentinels, duplicate and
unreadable records, reassignment, and device identity changes. These offsets are
currently unknown. No guessed offset, controller-number convention, or user INI
value can supply the layout; a missing/invalid layout must reject initialization
before discovery or hooks even for an otherwise admitted hash.

The evidence must include real replay-to-local-live, replay-to-online, and
replay-to-training transitions with negative assertions for every feature.
Keep these tests under human control; do not automate joining or starting an
online match. No online-match automation is authorized by this test plan.
An exact hash enters the compiled catalog only after its results are reviewed;
user configuration cannot promote a hash or turn an inactive release into a
validation build.

Start with a local/offline replay and one takeover implementation. Do not
replace a `dinput8.dll` already owned by UE4SS or another mod. Test coexistence
only after the clean installation passes, using an explicitly understood loader
setup and preserving the other installation.

## Required replay scenarios

| Scenario | Procedure and acceptance criterion |
| --- | --- |
| Baseline playback | Play the chosen replay without the plugin, then with the plugin and no commands. The match outcome, timing, and displayed inputs must agree. |
| Off and command ordering | With B off, press F3/F4/F6/F9 and make movement/attack inputs. No feature may activate. F7/F8 must never select a player. After arming with B but before the first battle input, verify no automatic capture or input substitution. An F9 without a bookmark must be rejected. Outside replay, every key must leave normal play unchanged. |
| B edges and held keys | Hold B across startup, entering replay, and returning focus. It must not manufacture a toggle edge. A fresh B press must toggle only once, regardless of hold duration. Hold a direction/attack before B on: no takeover may start until B is released, mapped battle inputs return to neutral, and a later input is made. |
| B mapped to an attack | Bind keyboard B to an attack in the game's normal bindings. Press/hold B to arm. Its own mapped attack must not initiate takeover. Release B, obtain a neutral sample, then make a fresh movement/attack and verify capture occurs at that later input. Repeat for repeated B edges and a held second attack button. |
| Menu-only input | While armed, use raw Start/Select with and without a held direction. These inputs must not initiate takeover. Release them, return mapped battle input to neutral, then make a fresh battle input. Record behavior when a menu interrupts active takeover; no stale cached battle input may be injected. |
| P1 assignment and first input | Confirm the main active controller is explicitly assigned to P1. Arm with B, release and reach neutral, then make a movement/attack. The first mapped battle input must capture the bookmark and control P1 using normal bindings; P2 must retain its recorded inputs. Test diagonals and a multi-button action. |
| Swapped assignment | Establish and verify the actual assignment records with controller 3 assigned to P1 and controller 0 to P2. Test each as the main controller. Automatic takeover must choose its explicitly assigned side, including controller 0 selecting P2. Never infer P1 from pad 0 or stage position. |
| Ambiguous or unknown assignment | Make either assignment record unreadable or invalid in controlled instrumentation, or give both assigned records the same pad. No automatic start may occur. An unassigned peer with an invalid/sentinel pad must not invalidate a separately known valid assignment. Missing layout metadata must prevent hooks altogether. |
| P1/P2 repeatability | For each assigned side and both stage positions, make a different input sequence, press F9, and repeat at least ten times. Both positions, health, resources, round/time state, and opponent input progression must return to the bookmark. Retry must retain the same assigned side and accept the next attempt from that controller without another B toggle. A character side switch must not change P1/P2 ownership. |
| Active B off / F10 | After a divergent attempt, press B off; repeat separately with F10. Live input must stop immediately during Stopping. Restoration must occur once at the safe replay-update boundary while the original permit remains valid, then the tool must become fully Off with pause/bookmark cleared. Original playback must match baseline. New input must not start another attempt without a fresh B-on edge and neutral interval. |
| Armed B off | While armed but before automatic takeover, pause or save an optional F6 bookmark, then press B off or F10. Pause, step, and bookmark must clear without engine restoration. F3/F4/F6/F9 must then be inactive. |
| Save replacement | Optional F6 while armed may save a bookmark, but the first later automatic battle input must capture its own takeover boundary. F6 during active takeover must be rejected without changing the bookmark or side. A replacement must never pair divergent simulation with stale replay readers. |
| Pause and step | Test F3/F4 while armed, after an optional save, and during both assigned sides' takeover. One F4 press must advance one frame; holding it must not run freely. Automatic startup must resume pause. F9 while paused must restore and retain pause; B off/F10 must reach its restoration boundary and finish Off with pause cleared. Record the visible post-restore frame. |
| Focus loss | Alt-tab during active takeover. Live input must cease; restore only while the original replay permit remains valid, then finish Off. B/function keys in another application must not trigger commands. Returning with B held must not rearm. If merely armed, lost focus must invalidate neutral readiness; fresh neutral input is required on return. |
| Replay lifecycle | Leave replay, reopen it, restart it, load a different replay, change rounds, and use next/previous sequence controls from Armed, Starting, Active, and Stopping. Replaced context must cancel automation, bookmark, cached input, and queued restore. No restore may target an old context, and held B may not silently rearm the new replay. |
| Device and assignment loss | Test keyboard, the intended controller, Steam Input settings, disconnect/reconnect, active-quadrant changes, and swapping P1/P2 assignment during takeover. A changed device/pad/side or unreadable mapping must stop live input rather than override the newly assigned or other player. Restore only under the unchanged replay permit. When merely armed, reassignment must require a fresh neutral interval before a later automatic start. |
| Live-match exclusion | With every automatic phase exercised in replay, manually leave for local live play, training, and online play. Exercise B/F3/F4/F6/F9/F10, held keys, and controller battle input. Assert no mod pause, step, capture, restore, input substitution, or replay-update suppression; no automation, stale bookmark, or queued work may survive. Repeat for both assignments and while paused. Network menus alone do not establish live-match exclusion. A human controls any online test; this plan does not automate matchmaking or starting a match. |
| Permit loss and callback boundaries | In instrumented validation, change mode, network status, world, battle, replay manager, round, or epoch between paired observations and around game callbacks. Unknown/unreadable fields and active peer operations other than 2/3 must deny every feature, clear transient state, and pass original behavior through. Nested callbacks must start no mod operation. |
| Default lock and failure diagnostics | An ordinary release with the empty catalog must log the executable hash and install zero hooks; B and all other controls stay inactive even with Enable=1. Unknown or modified executables must remain inactive even if filenames/signatures match. INI values cannot bypass approval or supply assignment offsets. An admitted test hash without valid assignment metadata must remain inactive before discovery; missing/ambiguous signatures must also leave it inactive. |
| Mod coexistence | With each intended existing mod, verify startup, function ownership, loader preservation, replay controls, and uninstall. Never run the upstream replay takeover and this takeover simultaneously. Treat collision or changed-byte detection as a failed compatibility result. |
| Removal | Close the game and uninstall. Only unchanged owned files may be removed. Existing loaders, other mods, logs, modified configuration, game files, and saved replays must remain intact. |

Capture expected versus observed results for every row. A startup log, passing
unit suite, working P1 attempt, or successful repeated F9 is insufficient alone.
Both players, original opponent input, lifecycle transitions, paused restoration,
and mandatory negative live-match assertions must pass before admitting that
executable. Until then, the distributed catalog stays empty and the ASI stays
inactive.

## Reporting a failure

Include the executable hash, plugin commit, log, exact hotkey sequence, selected
player, main controller and explicit P1/P2 assignment records, automatic phase,
neutral/B-held state, replay/round transition, and whether the failure reproduced in a clean
loader setup. Describe visible results separately from hypotheses. A missing
signature, inaccessible pointer, incorrect input mapping, desynchronized replay,
and game crash are different failure classes and should not be reported as a
single generic compatibility failure.
