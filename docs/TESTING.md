# Testing and acceptance

The native game acceptance gate is pending. Version 0.2.0's exact executable
SHA-256 catalog, `approved_builds()`, is empty. The distributed ASI hashes the
executable and refuses all hook installation for unapproved hashes; loading the
ASI does not activate its controls. No INI override exists. Earlier 0.1 artifacts
predate this lock and must not be used for the strict replay-only requirement.

GGST, a Windows game process, a controller, and a real replay are not available
in the Linux development environment. The candidate Ragna / Steam build 27060441
profile combines newer layout facts with older takeover bindings. Portable tests
and Windows compilation cannot establish compatibility or guarantee exclusion
of local and online live matches.

Code revision `490d7500138a713856e8108816a2de040cc65ce1` passed all three
C++ suites on Linux and Windows, the six installer scenarios on Windows, and
native MSVC x64 compilation and ZIP packaging in [GitHub Actions run
52404332545](https://github.com/mikeyboybs/ggst-replay-takeover/actions/runs/52404332545).
The same revision also cross-built with llvm-mingw 20261215; its AMD64 PE export,
runtime imports, archive contents, and packaged installer were checked. These
are build and synthetic-fixture results for the earlier implementation; they
predate the current executable lock and replay-permit hardening. Native game
acceptance remains pending.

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

On Windows x64 with Visual Studio 2022 C++ tools:

```powershell
cmake -S . -B build -A x64 -DTAKEOVER_BUILD_NATIVE=ON -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
powershell -NoProfile -File tests/installer_tests.ps1
```

The six installer fixture scenarios exercise missing/existing/owned loader cases,
idempotence, changed configuration, unmanaged-file collisions, architecture
rejection, and invalid manifests. They do not load a DLL or run GGST.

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
| Command ordering | Before F6, press F7, F8, F9, and F10. Each must be rejected without changing playback, input routing, or game state. Outside replay, all takeover keys must leave normal play unchanged. |
| P1 takeover | At a stable frame press F6, then F7. P1 must follow local input with the player's existing bindings; P2 must continue the recorded inputs. Test movement, normal attacks, diagonals, and a multi-button action. |
| P1 repeatability | Make a different input sequence, press F9, and repeat at least ten times. Both positions, health, resources, round/time state, and opponent input progression must return consistently to the saved point. |
| P2 takeover | Repeat F6/F8/F9 from both sides of the stage, including a side switch. P2 must receive local input and P1 must retain the recording. Repeat at least ten retries. |
| Release | After a divergent attempt press F10. The game must restore the bookmark before returning both players to the recording. Subsequent original playback must match the baseline; another takeover/retry may reuse the bookmark. |
| Save replacement | Attempt F6 while controlling a player. The command must be rejected without changing the active bookmark or takeover. Press F10 to restore and release, then F6 to replace the bookmark. A replacement must never pair divergent simulation with stale replay readers. |
| Pause and step | Test F3 and F4 before saving, after saving, and during each player's takeover. One F4 press must advance exactly one game frame. Holding F4 must not run freely. F9/F10 while paused must restore successfully and remain paused. Record the visible post-restore frame. |
| Input focus | Alt-tab during takeover and press the function keys outside the game. Commands must not trigger in another foreground application. Return without a stuck hotkey or unexpected queued command. |
| Replay lifecycle | Leave replay, reopen the same replay, restart it, load a different replay, change rounds, and use any next/previous sequence controls. Every transition that replaces the replay context must discard the bookmark and input override. F9 must not restore an earlier replay. |
| Controller lifecycle | Test keyboard, the intended controller, Steam Input on/off as applicable, controller disconnect/reconnect, and the selected local control quadrant. Invalid mapping must produce a diagnostic and relinquish takeover without a stuck mapping flag. |
| Live-match exclusion | With all feature states armed in a replay, manually leave for local live play, training, and online play. Exercise F3/F4/F6/F7/F8/F9/F10. Assert no mod pause, step, capture, restore, input substitution, or replay-update suppression; no stale bookmark or queued command may survive. Repeat for each player and while paused. Network menus alone do not establish live-match exclusion. A human controls any online test; this plan does not automate matchmaking or starting a match. |
| Permit loss and callback boundaries | In instrumented validation, change mode, network status, world, battle, replay manager, round, or epoch between paired observations and around game callbacks. Unknown/unreadable fields and active peer operations other than 2/3 must deny every feature, clear transient state, and pass original behavior through. Nested callbacks must start no mod operation. |
| Default lock and failure diagnostics | An ordinary release with the empty catalog must log the executable hash and install zero hooks. Unknown or modified executables must remain inactive even if their filenames and function signatures match. INI values must not bypass rejection. Missing/ambiguous signatures on an admitted test executable must also leave it inactive. |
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
player, replay/round transition, and whether the failure reproduced in a clean
loader setup. Describe visible results separately from hypotheses. A missing
signature, inaccessible pointer, incorrect input mapping, desynchronized replay,
and game crash are different failure classes and should not be reported as a
single generic compatibility failure.
