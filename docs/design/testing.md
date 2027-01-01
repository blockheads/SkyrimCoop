# Testing

Use small game flows: create a world, perform meaningful actions, advance it, and check both the expected outcome
and agreement between owners and copies. The model comes from [Factorio's testing description](https://factorio.com/blog/post/fff-60).
Fake-engine and Skyrim coverage exercise different boundaries; neither replaces the other automatically.

## Handler rewrite

Use `GameTests` for each [milestone](rewrite.md#11-build-order-for-the-full-rewrite) and
[`scripts/check.sh`](../../scripts/check.sh) for the unified offline gate. The default target is
Steam 1.7.104. Keep the optional 1.6.1170 configuration dormant until explicitly requested.
No offline step starts Skyrim or reserves the duo. Keep the [native checks](#native-slice-checks)
for integration with matching DLLs and fresh fixtures. Network, party save and character formats
can change between revisions.

| Command | Scope |
|---|---|
| `scripts/check.sh` | Four suites on the host platform, native tools, Python and source checks, Windows DLL and loader, dead code and the lint of both builds. Linux also runs the four Windows suites under Proton. |
| `scripts/check.sh --no-dll` | Host-platform suites, tools, Python and source checks and handler lint. Skips Proton, both DLLs, the link check and plugin lint. |
| `scripts/check.sh --windows-tests` | Windows suites alone under Proton on Linux. See [Windows test gate](#windows-test-gate). |

With only Markdown or RE journal changes since the
`origin/dev` merge base, including staged, unstaged and untracked files, the script runs
`check_layout.py --strict` followed by `check_re.py` and exits. `CHECK_FORCE=1` disables that
shortcut. An empty diff takes the normal path.
The gate configures missing Xmake builds and writes per-step logs to `build/check/`.
On Linux a checkout runs one gate at a time. On 2026-12-31 (28 threads, 31 GB) one took 17–20 s with little to rebuild
and 150 s after a change to `sync/copy/CopyTypes.h`, which most files include.

- [`scripts/check.py`](../../scripts/check.py) starts each step once the steps it needs have passed, and
  as many commands at once as the free cores and memory hold ([`scripts/room.py`](../../scripts/room.py)):
  builds and tests first, the lint in what they leave. Three builds can run at once, with up to 8 jobs each,
  fewer when memory is short. All of it has low priority, so the desktop and a running duo come first. A step whose
  needs failed says `not run`.
- Each suite runs in parts of up to 60 cases, each its own process. In every part the
  [Catch2 reporter](../../Code/tests/main.cpp) must print a completion line with exactly the cases the part
  was given and zero failures, so a case that is lost fails the suite. So do a nonzero exit and a part still running
  after five minutes. The message names the file that lists the part's cases: pass it to the binary with `-f` to run
  them again. Cases run beside others on a busy machine: wait for a state with a generous limit, never for a few
  milliseconds.
- The gate reporter records each registered case and the sections Catch2 entered. [`check_sections.py`](../../scripts/check_sections.py)
  checks the source lines against the four logs. An early return inside the first section can prevent
  Catch2 from discovering the others. Group the paths under separate sections or give each one its own
  check. Each path needs an assertion after entering its last section. A section can set up a condition
  and share assertions later in the case.
- [`check_game_requirements.py`](../../scripts/check_game_requirements.py) asks the native `GameTests`
  binary for its cases and tags. See `build/check/game-requirements.log`. Link each gameplay case to
  the exact rules it exercises, e.g. `[req:features/physics:R2]`. Use `[infrastructure]` only for cases
  without gameplay assertions. Missing or unknown links fail, as does losing the last case for
  a numbered requirement. Engine facts can require native evidence. Review assertions separately.
- The gate builds `coop_peer`, `SaveTransferBench` and `UiWorkbench` and runs `UiWorkbench --check`.
  It runs the [Python checks](#python-ownership), scenario origin and affected-tag checks,
  [strict layout](../architecture.md#the-layers), copy and dialogue placement checks, and
  [RE and lint checks](lint.md). A tool build supplies no benchmark or live evidence.

For one short Linux iteration use the same sanitized configuration.

```bash
export COOP_SANITIZE=1
scripts/xmake-linux.sh f
scripts/xmake-linux.sh build -j8 GameTests
build/sanitize/linux/x86_64/debug/GameTests '[physics]'
```

Keep cases under `Code/tests/`. [UnitTests](../../Code/tests/client/xmake.lua) includes `unit/**.cpp`,
[HostAuthorityTests](../../Code/tests/host_authority/xmake.lua) includes its local cases and selected fakes,
and [TPTests](../../Code/tests/xmake.lua) covers Wire and recorded bytes.
[GameTests](../../Code/tests/games/xmake.lua) includes `games/**.cpp` and `fake/**.cpp`.
[`GamesPch.h`](../../Code/tests/GamesPch.h) is forced into every file of `GameTests` and `HostAuthorityTests`: the fake
games most cases play, their code compiled once. A change to one of them, or to a header they include, compiles all
those files again, so leave out a fake that only a few cases need, and include what a test uses all the same.
[The binary check](../../scripts/check_game_requirements.py) matches visible game cases under
`Code/tests/games/` against the names Catch2 lists. A missing case fails even if another test
still covers the same requirement. Rebuild if a removed case remains in the binary.
The [migration ledger](../../scripts/rewrite_coverage.tsv) and
[`rewrite_coverage.py`](../../scripts/rewrite_coverage.py) compare source declarations with
`dc4d621a2`. Preserve unported cases. A matching title alone cannot establish equivalent assertions
or a passing run. Report coverage per target. The `rewrite coverage` step of `scripts/check.sh`
validates the table, active cases and documentation. When the old commit is absent it reports
that the historical comparison was skipped. Run `python3 scripts/rewrite_coverage.py --holes`
to find unlinked rules, inherited bullets and stale GameTests filters in the requirements' original
“Checked by” lists. Use `--requirements` for the case and evidence behind each inherited bullet.
When a bullet cites numbered rules, use one of its own citations, including links to another
feature. For an uncited bullet, choose the governing general or party rule. The report fails on
a mismatched citation, an unmapped bullet, an empty documented filter or an unaccounted legacy case.
A link can cover the sync side of an engine behavior. Read its note for remaining native checks.

### Harness observers

One native address has one intercept. Both builds run the same gameplay callback and native call.
Where an existing hook or adapter must expose a fact, a `#if COOP_TEST_HARNESS` block loads
a harness-owned callback and calls it once. It can check that a pointer is valid or that an
action completed. Callbacks return `void`. Keep all recording, filtering, locks, and thread-local
diagnostics in `Code/harness/TestHarness`. Publish module-lifetime callbacks and borrow native
arguments only for the call. [Hot reload](../../Code/harness/HotReload/PluginUnload.cpp) requires
idle saves, successful departure and finished native jobs before removing hooks.
The resident loader checks one candidate DLL before starting departure. Keep the current
game loop and control socket running until `SkyrimCoop_PrepareUnload` returns no reason.
The loader then calls `SkyrimCoop_TryUnload` on that frame. If either set of hooks fails to
disable, the old client keeps running outside the visit, tries to restore the hooks and refuses the swap.
Restart after this error. If preparation stays blocked for 20 seconds,
it discards the unstarted candidate, reports what it was waiting for and preserves the
running client's generation. A visit that already ended stays closed. Use matching loader
and plugin builds. An older running loader needs a fresh launch to pick up this interface.
The loader and client link MinHook separately. Each retired client keeps its disabled
trampolines, probe slots and observer stubs alive with its mapped image. A worker that
entered before the swap can still need them to call the original engine function.
This costs memory on every harness swap. The player build has no hot reload path.
The loader reserves up to 256 nearby 64 KiB address ranges with no committed pages.
The budget of seven per swap allows six blocks for the client and one for the loader.
Optional probes can spend more. A loader below budget refuses before asking the current
client to leave. If MinHook runs out during creation, the installer releases a reservation
and retries immediately. A partial set of required hooks blocks hosting and joining.

In run `20261213-041825-duo` both loader logs show 27,733 free ranges at boot,
42 before the reload and all 256 reservations left after it. This measured an ordinary
swap. It did not trigger the retry. The [Windows reservation tests](../../Code/tests/unit/harness/reload_tests.cpp)
exercise the allocator. Injection of a real MinHook failure remains a separate check.

For lock diagnostics, sample `lock_order.tracked_depth` over several idle frames on each
side of the swap. This sums the observed thread depths, including pending acquisitions.
A zero sample rules out a persistent entry throughout the interval. A positive minimum
warrants checking the held locks by thread. One reading cannot distinguish a stale
observation from a lock in use.

Observation order matters on Steam 1.7.104.

| Observation | Boundary |
| --- | --- |
| Combat and speech | Report the observed actor mode, landed damage, projectile launch and permitted line. Only the harness filters these facts or updates counters. A permitted line does not prove that audio finished. |
| Graph owner | Capture the outer 58329 return before `EndUpdate` lets the frame thread drain it. Match samples to actual published inputs. |
| Graph copy | Bracket 63587 and nested 58329 calls. Sample the first matching outer return before 63587 continues. Report a missing step if 63587 skipped it. Clear history on stream changes and rewinds. Key each track by its channel so late workers cannot update its replacement. |
| Quests | Record the substituted marker handle, stage decision, story visit request and actual visit separately. A suppressed visit has only the request. |
| Input, combat and UI | Keep the input and graph routing decisions, swing result, completed action and HUD text after filtering. Inspect the live UI on the rendering thread after layout. |
| Scripts and windows | Check unclassified player calls at dispatch. Arrange test windows only on renderer creation. Reattaching after reload leaves the windows alone. |

The [layout check](../../scripts/check_layout.py) currently counts **55 production
`#if COOP_TEST_HARNESS` blocks in 21 files**, including guarded includes. `HARNESS_LIMIT` caps
the blocks at 55. Lower it as guards disappear. Keep the ceiling fixed for new commands. Reuse
or replace an observation, or install a harness-only trace where production has no intercept.
The check pins the reviewed observer headers and slots to their files and rejects unguarded uses.

- Four guards cover the includes and two production lifecycle bindings, [`Configure`](../../Code/plugin/skse_entry.cpp) and
  [`Poll`](../../Code/plugin/Plugin.cpp). The other 51 cover observers in 19 files.
  Harness `Poll` drives local play or the same
  `OnlineFrame` as a player build, then serves commands. The harness-only
  [unload path](../../Code/harness/HotReload/PluginUnload.cpp) calls `Shutdown`. There is no
  separate harness update in production.
- [NativeProbes](../../Code/harness/TestHarness/Play/NativeProbes.cpp) installs its
  [trace detours](../../Code/hooks/Intercepts/TraceDetours.h) in harness builds. They cover fragment
  lookup (53429), story outcomes (32374), console output (51110), Havok activation (60849 and 61525)
  and animation file jobs (63980). The last can hold a job
  at a scenario's request. Shutdown and world loss release it. Check actual installation before
  claiming an observation is available.

**Shop tests.** [ShopGames](../../Code/tests/fake/ShopGames.h) puts a merchant in the host's NPC
population. Each customer supplies their own menu handle and price. Both the
[commerce cases](../../Code/tests/games/commerce_flows.cpp) and
[holder cases](../../Code/tests/games/holder_transfer_flows.cpp) submit `HolderInput` and check
the resulting lists. The [rewind case](../../Code/tests/games/restore_flows.cpp) restores the
merchant's native inventory separately from the party record, as Skyrim does.

**Separate test access.** The protected `Game::Active()` is available to derived classes.
It lends the current world's seats to
host startup and to [FixtureGame](../../Code/tests/fake/FixtureGame.h). Only the fixture can
seat test players directly with a default character ID. This skips authentication and save transfer.
Use the [transport flows](../../Code/tests/games/transport_flows.cpp) to exercise those steps.
A host reload prepares the same seats on the new world before it replaces the old one.

The online callback sees only the account and friend queries in `SteamDirectory`, the room,
the game and the join panel. It cannot accept a Steam invite or poll the transport. Tests drive
admission through the normal UI and chat requests.

Two other controls wrap existing callbacks. After the plugin connects callbacks and before
hook commit, the harness wraps the existing device poll and console line callbacks. Suppress physical
polling only while automated controls request it. Injected input still reaches the normal input chain.
A queued console ticket can select a reference. A missing target fails that ticket. All lines that
run still pass through the production compiler callback. The shared detours for 68617 and 441582
contain no harness branch.

### Reading harness evidence

[`TestHarness.cpp`](../../Code/harness/TestHarness/TestHarness.cpp) serves newline-delimited JSON
through [CommandServer](../../Code/harness/TestHarness/CommandServer.cpp) between frames.
`status` returns the snapshot directly. The 250 ms file poll also writes `status.json`.
[`Game.read_status`](../../scripts/coop_harness/game.py) prefers the socket and accepts a fallback
heartbeat within three seconds. A heartbeat can predate the action. Wait for its specific effect.

- `player_id` is numeric, zero without a session view. With a ready world, look for the `player`
  observation and `kill_camera`. `session.world_ready` alone does not establish admission.
  Check the request, state, transfer and world for the expected visit.
- The [control labels](testing-controls.md) distinguish observations and input from staging.
  Check `harness.route` and `harness.staging`, the transcript and the resulting native state.
  For example, `store` can stage inventory directly. It cannot demonstrate that the menu works.
- The [runner](../../scripts/coop_harness/runner.py) checks `unverified_callers` and
  the copies shown late, `copy_waits.late`, on both games. A nonzero counter or a late copy fails the run. A
  missing one makes it inconclusive. Both outcomes exit nonzero.
  A copy whose owner stands in a place this game has not loaded stays hidden and is never late.
  Neither is one shown behind an arrival's fade or a loading screen.
  A late copy of a host the scenario stopped is noted instead. So is a late pose when the copy waited for its turn in Skyrim's file line, which starts at most one load per
  update ([engine note](../re/systems/animation-file-loads.md)). `clip_waits` gives each copy's ask and finish, and
  when it was ready: it had played all that was due and one graph job held the rest. The copy's last wait is taken off,
  and the rest must fit in one second from being in place to ready. A copy that never asked, was never ready, asked late
  or twice beyond that second, or was passed over by the line for more than two updates still fails. So does one that
  waited more updates than the line served other loads before its own, plus five for its own.
- A [loaded fixture](../../scripts/coop_harness/loaded.py) takes a fresh socket reading
  on each game after the action, even when the action failed. It checks the counters and
  the lock reports from startup onward. An intentional quit checks both games before
  closing one and checks the survivor again. These games have no baseline to restore
  and no batch graph monitor. See the [run files](duo-investigations.md#fresh-world-results).

#### Lock and freeze reports

Use `coop_test.py locks` for both games' `lock_order` counters, reports and overlap summaries.
[The tracker](../../Code/hooks/BSCore/LockOrder.cpp) verifies the five installed hooks and stack
capture callback, retrying until verified. [Status](../../Code/harness/TestHarness/Play/DiagnosticProbe.cpp)
reads counters first. With no reports it skips report collection. It refreshes report text as it
arrives and samples overlap counters on new text or after 250 ms.

[Batch comparison](../../scripts/coop_harness/observations.py) fails on missing or incomplete audit
evidence, retrying once when text trails the count. Only the first 64 patterns have text.
`SKYRIMCOOP_LOCKORDER=0` is a visible opt-out. New live inversions fail regardless of attribution or reviewed sites.
Other unreviewed `[ours]` reports fail unless the frame still keeps the stretches apart.
The tag describes the reporting stack. Inspect both stacks in the plugin log when available.

After a ten-second main-loop stall the [watchdog](../../Code/plugin/CrashHandler.cpp) logs stacks
and invokes the registered held-lock dump. Threads have resumed, so the dump compares two bounded
copies of each occupied thread's tracked entries. It reports held and waiting addresses, modes
and callers or flags an unstable read. It never reads the named locks themselves. This sample
cannot show acquisition age, establish a freed owner or prove the absence of a deadlock.

### Windows test gate

Only the Windows `UnitTests` binary exercises `[private-files]`. The Windows tests step of
`scripts/check.sh` runs it on Linux too. It uses disposable
directories and real Windows file handles for transfer reservation, publication and cleanup.
`check_layout.py` permits that single helper header to reach tests. It contains no engine types
and is called by the save adapter. Pointing the adapter at a plugin helper would reverse the
plugin's dependency on adapters.

On Linux the full gate runs the suites first with ASan and UBSan, then with the Windows
plugin's clang-cl, MSVC STL and static CRT under Proton. The Windows pass requires neither
Steam nor a Skyrim installation. In Git Bash the suites run once as native Windows executables.

On Linux the Windows pass needs Proton with `files/bin/wine64`. Set
`SKYRIM_PROTON_DIR` in the environment or `~/.config/skyrimcoop/paths.env` if Proton is
outside `$SKYRIM_STEAM_LIBRARY/Proton 10.0`. Missing Proton fails the gate. The usual
`scripts/toolchain/setup_msvc_toolchain.sh` supplies the SDK and CRT. The gate refreshes
`build/windows-tests-config` with `COOP_MSVC_TESTS=1`, disables the harness and Tracy, and
keeps incremental objects in `build/windows-tests`. It uses only `build/wine-msvc-tests`
as its Wine prefix. Run one gate at a time per checkout.

These suites run without address randomization (`setarch -R`). Proton 10 installs a filter on system calls when the C
library lies above `0x700000000000`, but the filter lets calls through only from `0x700100000000` up. A process whose
library lands in the 4 GB between dies at its start with signal 31, 1 in 4096, and a gate starts about 50. Measured on
2026-12-31: of 36,001 short processes exactly the 10 that landed there died, and none of 35,401 without randomization.

Use `build/check/run-<target>.log` for the native run and `build/check/Windows-<target>.log`
for the Proton one. A Windows
CRT invalid parameter prints the available function, file, line and module-relative stack addresses
before termination. Keep the matching executable and PDB from `build/windows-tests/windows/x64/debug`
to resolve those addresses.

For historical comparison, at `35c109a73` each platform selected 521 case declarations in source
(204 unit, 26 host authority, 23 Wire and 268 game cases). Use the reporter for actual run counts.

The first portable guest record in `20261212-074118-duo` exposed the difference. The Windows
CRT rejected `ios::noreplace` with `0xc0000409` in the game flow and the record unit case
under Proton. Both cases had passed on Linux.

### Player package

Run `scripts/package.sh` from a clean checkout to build the Steam 1.7.104 player DLL and
an installable zip directly under `build/package/`. Before building, the script rejects untracked
`.cpp` files in player source folders, including ignored files that the build would still pick up.
This check applies only to packaging. The player package disables both the test harness
and Tracy. A slash in a Git tag becomes a dash in the filename. The join check still
uses the full Git build ID. Keep the adjacent `-symbols` directory for crash reports.

`scripts/test_package.py` checks archive discovery, symbol placement, UI contents and
rejection of development binaries with a small temporary fixture. The offline archive
check cannot show that the game loads the installed assets. The separate
[`package_check.py`](../../scripts/package_check.py) installs the requirements and archive into a clean
game directory, starts Skyrim through SKSE and reads the UI path back from its log. It needs the [duo lock](#the-duo-lock).

### Native slice checks

After the offline gate passes, exercise the new engine path once on Steam 1.7.104. Pick one action for
which both games can report a concrete result. Record the source revision, fixture, input and native
observations from both games. Keep the scenario output alongside the launch logs, including on failure.
A heartbeat establishes startup. A command acknowledgement establishes dispatch. Check the resulting
world and player state separately.

Use the shared duo queue and check ownership before each launch and scenario. Stop your pair and release
the duo before offline diagnosis or rebuilding. Turn a gameplay failure into a fast regression case.
Skip baseline comparisons and routine reruns between edits.

#### Native player animation

Run the same keyboard carry described below on a matching pair of harness DLLs. Before the
script turns the player, the harness records both foot bones relative to the rendered root on
each drawn frame. It checks that the same registration, model and graph advanced on the host.
The short walk needs at least five visible steps between frames, 40 units of visible travel
and average foot motion of at least 35% of that travel. A teleport or a culled step cannot add
travel. See [the gait measurement](../../Code/harness/TestHarness/GaitMeasure.h) and
[the independent sliding-copy check](../../scripts/coop_harness/test_scenario_checks.py).

Steam 1.7.104 on `db8b0f3c8`, run `20261212-033203-duo`. The guest used first person. The host's
copy travelled 43.65 units in the sampled window. Its feet moved 18.00 units relative to the
root over 18 visible steps, with no hidden steps. The applied animation tick advanced 398 ms.
Both logs show 42 active nodes on each restore, 28 of 28 runtime records installed, and no
missing active nodes or state-machine mismatches. The guest kept the tankard through the host's
refused hold. The host's next tap credited one tankard and both hands cleared.

The plugin logs append across launches. Count from the latest `LockOrder: tracking` line. Each
game had eight inversions before ENet. The host had none afterward. The guest had three in
the first 230 ms after ENet started. The linker map attributes the reporting worker's plugin
frames to the lock tracker and the forwarding `UpdateAI` and `CheckForNewPackage` hooks.
The reciprocal acquisition was recorded on the main loop. Its original full stack is missing.
Keep these reports visible. This run establishes walking during a carry in the inn. It leaves
file-load lifetime, sitting, paired animation, ragdoll recovery and sustained playback to
separate checks.

Steam 1.7.104 on `c95753715`, run `20261212-035537-duo`, repeated the keyboard carry with
sparse graph updates. The host measured 56.83 units of travel and 30.28 units of foot motion
over 27 visible steps and no hidden steps. Playback advanced 429 ms. The guest held the tankard
through the refused hold and the host alone received it on the tap. Over roughly 4.15 s the
host sent 38,926 bytes and the guest sent 28,256 bytes across all session traffic. These numbers
cover one player copy in each game. They cannot establish the cost of a populated town.

The two-sided lock trace in this run identifies all three reports per game after ENet began.
Each worker read `ExtraAliasInstanceArray` then `TESQuest` (two call sites) or `ExtraDataList`
(one). All six earlier reverse paths were writes during the harness's boot `CenterOnCell` call.
The worker frames in our DLL are the lock tracker and the two forwarding AI hooks. The engine
takes both orders. There was no reported live overlap. Keep the warnings enabled for actor
work, and investigate any new paths or concurrent waits. The host also logged eight inversions
before ENet, the guest seven. The run folder includes the linker map, DLL digest, revision,
keyboard transcript and logs through the end of the scenario.

#### Copies and movement

The [keyboard carry](../../scripts/coop_harness/scenarios/movement/keyboard_carry.py) uses XTEST on each game's display.
Use the default E binding for Activate, S for walking backward and F for switching views. The console
positions the players and turns them. The scenario checks the crosshair before pressing Activate.
[The harness](../../Code/harness/TestHarness/Play/Carry.cpp) reads the copy's registration, rendered root,
actor position and yaw, the tankard's Havok body and the actual grab. It compares the two native
inventories with their reported counts. Run this on two fresh games through the shared queue.
Check ownership before launch and before the scenario, then stop your own pair even on failure.

```bash
python3 scripts/coop_test.py duo --load-only --keep-running --cell RiverwoodSleepingGiantInn
python3 scripts/coop_test.py scenario keyboard-carry
python3 scripts/coop_test.py stop
```

**Recorded run.** Steam 1.7.104, 2026-12-12, `4faeac418`, tankard `00060185`. The raw transcript,
launch logs, commit ID, DLL checksum and linker map are in
`rewrite-handlers/build/coop-test/runs/20261212-014736-duo/`. The transcript is `keyboard-carry.log`.
Both games showed one ready player copy with matching appearance, outfit and hands. The host saw
the same registration throughout the carry. The check measured root movement and facing. It did
not measure foot motion or clip playback. Positions below are host observations in game units,
rounded to one decimal.

| Observation | Guest copy root on host | Yaw | Tankard body on host | Host / guest counts |
|---|---|---|---|---|
| Guest holds E for 1.036 s | (−340.0, −337.0, 0.3) | 269.84° | (−450.0, −337.3, 63.4) | 0 / 0 |
| Guest backs up for 0.454 s and turns | (−258.5, −336.8, 0.3) | 285.84° | (−357.1, −308.8, 71.0) | 0 / 0 |
| Host holds E for 1.041 s | (−258.5, −336.8, 0.0) | 285.84° | Guest still holds it | 0 / 0 |
| Host taps E for 0.155 s | Same registration | 285.84° | Gone on both games, both hands clear | 1 / 0 |

The durations include XTEST focus and command overhead. This is one interior and one default character
per game. Both reports had zero tint layers. The run leaves custom face painting, mid-session outfit
changes, rapid regrab, doors and mismatched leveled rolls for separate checks. The offline
[door case](../../Code/tests/games/motion_playback_flows.cpp) covers returning from an unloaded room.

**Lock diagnostics.** The launch command saved the logs before joining. Each snapshot contains eight
lock-order reports from this launch, two tagged `[ours]`. The longer logs recovered from the installation
are preserved separately as `host-tp_client-through-carry.log` and `client-tp_client-through-carry.log`
in the same folder. Each starts with the exact archived bytes. Each has three more reports before ENet
initialization, bringing the total to eleven per game, five tagged. All five point to the same DLL return
address `0xe7d49`, the call to Skyrim's original package check in `CheckForNewPackage`.

Neither longer log contains a new inversion after ENet starts. The last logged commands are camera turns.
The logs do not establish coverage through the last tap or shutdown. The later change in `c8feeaf76`
excludes the forwarding frame from attribution. It leaves the underlying lock order unchanged.
The door fix in `9001a8700` also postdates this run.

#### Carry through a plugin reload

`20261212-202351-duo` and `202548` timed out on the first hold. The keyboard log recorded
both edges of Activate. In the latter run the guest's Fader Menu covered the whole press.
Wait for `takes_input` before a physical key. That run also demonstrated the one-frame loader
refusal while the old visit was still closing.

At `1f1d1594e`, Steam 1.7.104 run `20261212-204041-duo` used the new loader with the
same client DLL before and after the swap. The host saw the guest's rendered feet move
28.8 units relative to a root that travelled 57.7 units over 27 frames. The animation
clock advanced 451 ms. The guest kept the tankard through the host's hold. The host's
following tap took it once. `keyboard-carry.log` records the inputs and observations.

`reload --seconds 60` then took 5.0 s for the swap and 8.0 s including reconnection.
One request per game changed both loader generations from 0 to 1. Both process IDs
were unchanged. The host loaded its candidate 31 ms before beginning teardown. The
guest took 1.35 s. Both games showed replacement player copies with different handles,
correct appearance, outfit and hands and advancing graph clocks. See `reload-evidence.log`,
`copies-before.json`, `copies-after.json` and the two `SkyrimCoopLoader` logs. The run
directory includes both DLL hashes, revision and client linker map.

The guest log recorded a read-to-write warning 749 ms after the guest swap, before
the next private load. The acquisition stack was in
[Skyrim's audio thread](../re/systems/audio.md) at `0xCCF6BC` and `0xCCF737`. The
two plugin frames resolved to `BeginAcquire` and `LockForWrite::Hook`. The report
records an attempted acquisition. It cannot tell whether the audio worker returned.
`bf34c0a3e` installs unlock observers first to avoid missing a release while the
other hooks are going live. The historical warnings remain in the logs.

#### Native NPC copies

Use `npc-copies` from fresh games in `RiverwoodSleepingGiantInn` and `WhiterunOrigin`. Start both games with
`duo --load-only --keep-running --cell <cell>` and invoke one scenario per launch. The
[scenario](../../scripts/coop_harness/scenarios/movement/npc_copies.py)
reads each game's process lists, models and graph clocks. The departure checks additionally look up the
spawned forms by ID. A disabled actor can leave the process list without leaving the form table.

On Steam 1.7.104, revision `1a473671f` and harness SHA-256
`d6147d91da89f8686ec2dad22986e5a245a4746dc0aa6e690903bda2679bb2a0`:

| Local run on 2026-12-12 | Observations over 15 seconds | Sent by host / guest |
|---|---|---|
| `044309-duo` | Both player copies ready. Orgnar stayed seated on registration 4. His guest root went from x = −1213.2 to −1117.0 as his graph tick advanced from 636275756 to 636275888. Two shared references kept their models. The guest's own chicken was hidden and returned on departure. | 15.0 / 7.0 kB/s |
| `044405-duo` | All 27 common placements represented, 36 placed copies in total. Seven guest roots differed from the pre-join sample. The count was stable. The sample excluded hidden actors and did not record which bases changed. Eight pending clips at join, zero at all three later samples. | 165.9 / 19.2 kB/s |

The inn sampled 17.95–18.91 ms per frame and the market 18.22–21.77 ms. These are whole-game
frame intervals. Neither check timed individual hooks. Neither looked up the old temporary forms.
The later `045113-duo` on `159822388` reproduced a retained form after 433 frames.
On `045724-duo` (`26aa6cfc2`) the guest left on frame 47 and the copy was absent by frame 107.
On `050048-duo` (`5a0ad0c64`) lookup first failed two frames after departure (50 to 52), then a live
form used the same number. That run failed the numeric-only check. The probe now follows the
original generation of the handle as well.

On `d6fe594bd` (harness SHA-256 `29a1c4c39b3fe6e4f44aea17500ade63b0b427392a16d50587535ca1b1e09f20`),
`051812-duo` passed rapid departure. The guest left on frame 45, the actor was gone on frame 47 and it
remained absent through frame 107. In `051846-duo`, Orgnar moved 96.2 units with his graph advancing.
Both placed models stayed intact for 15 seconds. The hidden chicken returned on departure. The three
spawned actors disappeared, with the guest's former actor number `FF000819` now naming a type 79 form.
The inn's host reported 19–20 process checks per frame, taking 6–9 µs per frame including both clock
reads. These are upper bounds on time inside callbacks. They cannot measure contention on other threads.
Neither run logged a live lock overlap or critical error. The latter recorded four host lock order
inversions after ENet startup, including paths through model completion and AI during normal forwarding.
The complete `051846-duo` host log has seven reports before ENet starts and these four later reports.
All four reverse stacks lead through the harness's boot command `CenterOnCell`. The guest has eight
before and zero after. Both orders below are Skyrim SE 1.7.104 RVAs. The hook names identify where our
frames occur after removing the lock tracker itself.

| Later order | Earlier reverse order | Later call | Earlier call |
|---|---|---|---|
| 17014d → 10587a6 | 1b5bfa → 17e87d | CompleteModel forwards | CenterOnCell |
| 187a10 → 3d85c7 | 3d9288 → 18772f | UpdateAI → CheckForNewPackage forwards | CenterOnCell |
| 187a10 → 167487 | 17294b → 18772f | UpdateAI → CheckForNewPackage forwards | CenterOnCell |
| 187a10 → 3d863f | 3d9288 → 18772f | UpdateAI → CheckForNewPackage forwards | CenterOnCell |

The engine acquires both locks in each direction. Our boot caller and intercepts are on the stacks.
No adapter holding a lock across a callback appears in either direction. These are observed orders
at different times. Revisit any simultaneous overlap, stall or new caller.
See [copy retirement](../re/systems/copy-lifecycle.md) for the engine paths.

#### Whiterun market after rejoining

On Steam 1.7.104, two games loaded the same Whiterun save without joining a party
(2026-12-20, `212027-whiterun-plain-save-control`). Five walls (`89F60`, `89FEA`, `89F62`,
`5249A`, `40AD7`) were drawn in the same places. The second game listed them under an
unattached exterior cell (`FF000A70`, grid 0,0). A second solo run (`215533`) with full
details found exactly one extra save flag on all five, `CHANGE_REFR_EXTRA_ENCOUNTER_ZONE`
(`0x20000000`) on the unattached reference. Look up missing placed statics by ID and
compare their models, placement and collision even when their parents differ.

The front gate (`1A704`) showed opening on one game and closed on the other. Facing
it from the market left both poses unchanged for 480 frames (`212655-whiterun-market-control`).
From 410 units away the first game finished closing it in 1.28 seconds. The two doors
matched only after an NPC on the second game also used the gate, at 7.54 seconds
(`212501-whiterun-gate-control`). The [loaded and played poses](../re/systems/activation.md)
differed by 2.2 degrees in the party even while both games reported closed.
After the full NPC watch, put both players within sight of the gate, require it to
close and match without activating it, then return to the market for the world comparison.

#### Which profiles can be compared

Discard frame times, callback timings, hook rates and per-hook crash names
on `feature/ownership` and its descendants between `132469cda` and the fix `906d9d1bc`. That includes
the inn and market samples above. Every detour reported `const`, so even the lock hooks entered the
recorder's shared spinlock. This changed timing and scheduling. The observed lock orders and byte
counts remain evidence. The timing problem did not affect `dev`. See the
[recorder investigation](../re/systems/breadcrumbs-cost.md).

On Steam 1.7.104, run `054014-duo` at `906d9d1bc`, SHA-256
`f80d108791ae347bcf9a8fe655b3ec3ba65c916ee6263a9cae90fcd2e4fcc8bc`, repeated the market check.
All 28 common actors were represented at join. All 27 remaining were represented at 5, 10 and 15 s.
All seven changed roots had different base templates. No clip remained pending at those three samples.

Six seconds of `profile --stacks --seconds 6 --instance both --no-tracy` in `20261212-054052`:

| Game | Median frame | 95th | 99th | Frames ≥100 ms | Recorded calls/s |
|---|---:|---:|---:|---:|---:|
| Host | 16.4 ms | 31.3 ms | 36.3 ms | 0 | 17,764 |
| Guest | 18.0 ms | 31.7 ms | 35.1 ms | 0 | 107,679 |

Both logs had five order inversions before ENet and two afterwards. The later engine paths were
`17fa69 → 1047ff2` vs `104ad57 → 17e87d` or `104ad57 → 170bad`. Only the lock tracker appeared
from the plugin. No simultaneous overlap was reported. A short capture cannot rule out a rare stall.

#### Native character transfer

Steam 1.7.104 on two isolated games in RiverwoodSleepingGiantInn with loopback accounts.
`native-arrival` runs admission, real save, SKSE projection, ENet transfer, Skyrim load and
character installation. It skips Steam invites and the interactive picker.

- Run `20261212-062019-duo` on `b56719b12` took 90 ms to save the host. The guest prepared,
  loaded and returned with matching records after 972 ms. We stopped the scenario because it
  remained in joining. Skyrim supplied the file extension. The guard compared the whole leaf
  with the stem. The fake and admission flow now cover that leaf and an unrelated one.
- Run `20261212-062409-duo` on `393c9976d` took 104 ms to save. The guest reported entry
  after 3 seconds. The comparison exited early on a different host perk digest. The next
  check waits for both starting characters to settle, records perk IDs and reads both players
  before comparing them.

- Run `20261212-062637-duo` on `bd6ddb6a5` identified the two additional grants on both
  games. Dawnguard.esm's DLC1Init quest (02002C09) references perk 0200D83A and ability
  02012CCC in its VMAD. A quiet interval did not predict completion. The inn fixture now
  waits for those exact grants before recording either player.
- **Passed** on `946f7c9c1`, run `20261212-062758-duo`. The host saved in 81 ms and the guest
  reported matching name, prepare, return, world and records after 957 ms. All sampled host
  fields stayed unchanged. The guest retained its Breton race, NPC base digest, skill digest
  after Alchemy progress, perk and spell lists, level 9, 177 gold and five worn stacks. The
  host had level 1 and 140 gold. Both player copies animated. Both logs recorded 11 lock
  order inversions before ENet, none afterward, and no live overlap. Use the final logs
  alongside the launch transcript, binary digest, source revision and linker map.

This does not exercise a late save, interruption after preparation, new character creation,
a populated favourites list, active effects or cooldowns.

#### Solo save routes on Steam 1.7.104

The `solo-save` scenario was cut, and nothing covers a solo Continue now. Its last evidence:

Run `20261212-073315-duo` passed on `5f58c2d75`. Journal New restored 140 gold, Overwrite
replaced the first pair and restored 157, F5 then F9 restored 174, and Continue from the
main menu restored the load door's Tamriel autosave with 191. Each load followed another grant
of 17. All refusal counters stayed at zero. Earlier runs caught input during the load fade
and a confirmation left open by injected menu events. Wait for gameplay input and press Return
through the game window on the overwrite prompt. The final logs contain 15 host and 7 idle
client lock inversions including COC and native load stacks, no live overlap or critical log.
This checks a never-hosted game. No party records were required.

#### Host console reload on Steam 1.7.104

`native-save` starts two fresh Sleeping Giant Inn games. It changes the guest, transfers a
real world, saves through the host's console and tries both commands as a guest. The scenario
changes both players after the save, then asks the host to load. It checks a different shared
world ID, the native players and the host's records, plus model and graph readiness.

- Run `20261212-074118-duo` diagnosed the Windows CRT abort on the guest's first portable
  checkpoint. Both Windows regression binaries reproduced it. Run `20261212-074829-duo`
  on `35c109a73` wrote that checkpoint and restored the values but stalled rebuilding copies.
  The fake had erased the registrations itself. Now it preserves them until the adapter clears
  them and refuses to reuse a registered subject across worlds.
- Run `20261212-075928-duo` passed on `4a6dfdc65`. Both guest refusals fired once. The
  host restored 140 gold at level 1 and the guest restored 200 at level 9. Player copy
  registrations advanced from 1 to 4 on the host and 7 to 16 on the guest. Orgnar's copy
  advanced from 4 to 13. The tick in this report measures playback, so it is zero on the
  native owner. The logs counted 10 host and 11 guest lock-order inversions before ENet,
  then three host inversions during native load. No overlaps or critical entries were logged.
  This run sampled the restored graphs once. The scenario now also checks two readings
  of the same placed NPC on the guest to verify that playback keeps advancing.

- Run `20261212-081451-duo` on `ad71de22f` restored both characters and three copies
  on the guest. Orgnar's copy advanced from tick 648986063 to 648986400 on registration
  13. Both games had zero changed models and no hidden actors. The logs counted 8 and
  11 inversions before ENet and three on the host after it, with no overlap. The fourth
  actor on the host exposed a gap in the assertions. Run `20261212-081828-duo` on
  `ee06b2f24` confirmed a surviving [guest actor](../re/systems/copy-lifecycle.md).
  Its registration was gone but its live handle remained. Check both the save's change
  forms and the original reference on every reload.

#### Session checks at final integration

Runs `20261212-083836-duo` and `084343` reached Skyrim's corrupt-save message after a
reload. Replaying the host and guest files separately in `084753` reproduced it on
both games. [The VM queue reader](../re/systems/deletion-queue.md) found a queued delete
naming an omitted player in each failed file. The pass at `075928` predates the check for
a surviving actor.

**Reload and background distribution.** Steam 1.7.104, Proton, `5ce4e29ec`, harness SHA-256
`100e6baaddc64a09a14cbe9f790d58e805cd94a1b3ceaeed6a34bed8f15d99b9`.
In `20261212-201928-duo`, `native-save` first transferred 1,378,028 world bytes.
The guest then verified two saves during play. The host reloaded each after a further
change to the guest's private record. Both loads used the verified files without a retry.

| Load | Cumulative background bytes | World bytes on load | Guest gold after load | Registered private bases per game |
|---|---:|---:|---:|---:|
| First | 98,542 | 0 | 200 | 2 |
| Second | 1,223,897 | 0 | 223 | 3 |

These are world payload counters. The new character records and session messages still
crossed the connection. The two characters returned to their separate saved positions,
each old temporary actor handle retired and Orgnar's copy continued playing on the guest.
One private base was registered on each game before saving. The count rose on both loads.
[An actor and its base have different lifetimes](../re/systems/copy-lifecycle.md).
The nine archived `.ess` files each had four empty VM queues. See `native-save.log`,
`transfers.log`, `transfer-check/` and the [two quit checks](#quitting-to-desktop).

Both games recorded ten historical lock-order inversions before ENet startup and three
after it. Six and two respectively included a plugin frame. The latter calls went through
condition evaluation and native load. The pairs appear in the
[reviewed list](../../scripts/lock_order_known-1.7.104.txt). No live overlap was recorded.
Keep the original reports and conservative tagging.

**Physics, reload and seats.** Steam 1.7.104, Proton, `74f46884e`, harness SHA-256
`44a919f9e38da5c1119c12b861695951941d4ec939e82859c199badec1521bdc`.
The matching loader was `eabc5d3e0bd55d4b10e56f8296fcdf5c070821a9e906588345c473beb98494cd`.

- `20261213-041825-duo` passed `native-physics`. The guest held E to lift the tankard,
  tapped E to release and wrote its flight. Both games held the same rest position and
  rotation. The subsequent harness reload reconnected in 8.1 s. Both PIDs survived,
  generations changed from 0 to 1 and new copies played on advancing clocks. Each process
  recorded zero tracked lock depth in 16 distinct frames on each side of the swap.
  Historical lock-order reports remain in the logs. No live overlap was reported.
  The [earlier texture release crash](../re/systems/copy-face-tints.md#texture-release-during-reload)
  remains unexplained.
- `20261213-042025-duo` reached two complete seats on both games. The host drove with W.
  The guest measured 13 hoof samples as playback advanced from 721320116 to 721320855.
  Both riders travelled 300 units, stopped, dismounted with E, retired both seats and
  resumed ordinary horse playback. The guest's remount attempt targeted the host's form
  4278193650. The staging point was within 30 units of the previous rider. The harness now
  chooses an unoccupied side and waits for the camera before aiming. The second ride remains open.

**Barter and scripted gifts.** Steam 1.7.104, Proton, `ccfba3519`, harness SHA-256
`650b37a90b5db03209354173d03b81feb37681bae169a96ff6840b7ae3fc189d`.
The loader was `8e11bb29105b2f6fdf2e61abc1c8138e3d473108f093400f392b1b8c09b92081`.

In `20261213-095955-duo`, both players kept Belethor's shop open for all four purchases.
The transcript in `native-barter.log` records the host's guest record alongside the guest's
actual bag, both stock counts, and the buyer's visible gold and till. They agreed after every
purchase. Each player received one sweet roll for each press.

| Buyer | Host gold | Guest gold | Rolls left | Till |
| --- | ---: | ---: | ---: | ---: |
| Before shopping | 640 | 640 | 4 | 755 |
| Guest | 640 | 634 | 3 | 761 |
| Guest | 640 | 628 | 2 | 767 |
| Host | 634 | 628 | 1 | 773 |
| Guest | 634 | 622 | 0 | 779 |

The [watched shop](duo-investigations.md#a-purchase-with-both-shops-open) also checks
the actual vendor chest and different Speech prices. In `20261214-055756-review`
the host paid 4 instead of 6. Both tills ended at 777.

This checks purchases. Sales, races for the last item and a shop interrupted by dialogue
still need native checks. Both games logged historical lock orders during startup and play.
No live overlap was reported.

The gift scenarios used the same DLL. `100115` reached Valdr on both games but his quest
remained at stage 0. With the revised setup at `4afaa74eb`, `100539` found the quest still
stopped after `startquest 376EE` on the solo host in QASmoke. Neither run reached a potion
selection. First establish Valdr in alias 3 at stage 10 before connecting a guest.

| Scenario | Native evidence still needed |
| --- | --- |
| Steam private lobby | With two accounts, record what the friends list offers before an invite. Check a named invitation and a Steam overlay invitation. After a guest crash, try returning on the accepted invite, then with a fresh one. The [Steam behavior](../re/systems/character-start.md) is documented and simulated, pending a real two-account run. |
| `native-mounts` | The [watched ride](duo-investigations.md#watched-ride) passed both driver turns, both passenger releases and horse playback in `20261214-060231-review`. The horse hides part of the slide. A ledge, swimming and a delayed landing still have only offline coverage. |
| `native-mounts-bank` | Both drives on the [original Riverwood route](duo-investigations.md#the-riverbank) passed in `20261214-055606-review`. Look for a logged capsule reset on a future early climb. The guest's drawn horse dipped 39.2 and 26.6 units below its reference for one frame each. |
| `native-mounted-join` | Check a host who is already seated before opening a party, including the original interaction and ride pose. |
| `join-wait` | Keep the host in dialogue while the guest selects a solo character. Check Tab during the wait, Escape, solo inventory and controls. |
| `native-tools` | Release W with a chat draft open and check the player stops. Count two wolves from the host's command and a third from the guest's command. Compare rendered copies, template ancestry, time and weather notices on both games. |
| `guest-quicksaves-after-loading-unflagged-save` | Join with a solo character from an unflagged filename. Return, check inventory and Journal identity, then press F5 and check the new file. |
| Guest resources | Save while the guest regenerates between character updates and again after spending. Compare the two reloads, including temporary effects and their remaining times. |
| `native-pairs` | Interrupt an active pair. Leave while the victim has a queued task and check that the surviving actor clears `queued` and can act again. Check the actual statistic, a scripted disintegration and a creature that never enters ragdoll. |
| `native-gift` | Follow Valdr's potion line through stage 20 (plus Back without selecting and a host save mid-transfer), and ask Alvor for supplies (checking host stock and stage 47). |
| `visit-exit` | Check the portable character and original solo world on voluntary departure and host exit. Test a quicksave during retirement, including with a menu up, then reload the first successful save. Record the time until writes resume. |
| `party-save` | Check Journal creation and overwrite, quickload, door autosave and guest refusals. Both games must attach the same exterior cell with 3D ready and return to that worldspace and cell on reload. Overwrite once more as a solo host, then reload and rejoin with the retained character. |
| `guest-picks-character-at-join` | Check actual RaceMenu confirmation and starting equipment, skills and startup effects before and after transfer. |
| Copies after transfer | With only the exclusion bit set, activate a copy, leave the cell and return, then let exterior cells unload. Check visibility, live handles, private bases and cleanup after interrupted loads. |

The fake models delayed collection, stale handles, an interrupted load and restoration of a
private backup. It cannot establish when Skyrim processes its VM queue with a menu open or
whether a cell change keeps an actor alive. A process loss during transfer, Steam relay
closure, guest preference restoration and checking the two character sources after a
restart also need native coverage. Local ENet runs cannot prove the two-account Steam path.

#### Guest kill move on Steam 1.7.104

Run `20261213-041935-duo` passed on the same `74f46884e` build as the physics check.
On action 77829 the guest recorded one accepted job, one delivery and one award. Both
games observed one dying and one terminal death event. The guest wrote the fall and
the host took the resting body. The guest walked away and sheathed. This closes the
missing guest death event from `20261212-210141-duo`. See `native-pairs.log` and
[the engine sequence](../re/systems/rewrite-pairs.md).

The [recorded pair](duo-investigations.md#one-paired-animation-through-the-next-inputs) in
`20261214-041209-review` also checks the order of the two clips, control recovery
and movement on the host after the guest walks away. Add `--review` to the
scenario command to keep both screens and the timeline.

With the [duo lock](#the-duo-lock) and the harness build under test, start isolated loaded
games and run the [registered scenario](../../scripts/coop_harness/scenarios/combat/native_pairs.py).

```sh
python3 scripts/coop_test.py duo --load-only --keep-running --cell QASmoke
python3 scripts/coop_test.py scenario native-pairs
```

The fixture connects the loaded games, places a restrained, AI-enabled host wolf at 3 HP and
checks the guest's vanilla eligibility at a 90-unit gap. A short mouse press starts the attack.
`pair_status` observes the same two lives through native entry, KillActor, death and recovery.
Expect one accepted and delivered guest job, one local award, one dying and one death event on
each game, null native credit on the guest and the guest's actor as killer on the host. Check
the guest owns the fall before host rest and that the two roots end within 25 units. Keep the
listeners active while the guest walks and sheaths the sword.

Compare the visible bones as well as the reported roots after a few physics steps. Check the
player's miscellaneous statistic directly. The award counter measures calls to the sink. Follow
with a ledge or slope, a mid-fall drag, a blocked sweep and the
[remaining native checks](../re/systems/rewrite-pairs.md#outstanding-checks). The offline coverage
includes `GameTests "[kill-move]"`, the host authority cases, the movement and pair rules and
`test_native_pairs.py`.

#### Repeating the animation and NPC checks

1. **[Player animation](#native-player-animation).** First exercise capture, delivery and replay over the two-game transport with
   clocks two minutes apart. Verify a graph update plays at the same local time as its movement, including
   after the copy's graph is rebuilt. In Skyrim, repeat `keyboard-carry` on the build under test.
   During the walk, compare the owner's third-person gait with the remote copy's advancing clip and
   foot motion relative to its root. Verify the copy returns to idle. A translated root alone can slide.
2. **[Host-controlled NPCs](#native-npc-copies).** Follow one placed NPC by identity. Show that the guest suppresses its local
   simulation and presents exactly one actor following the host through movement, a cell change and return.
   Confirm host control of a horse before testing a mounted driver.

For each run keep the startup snapshot and a separate log from each game through the end of play.
Correlate the connection, action and final observation with timestamps. Count all lock-order reports,
including untagged ones, separately before and during play. Save the tested revision and DLL hash.
Check [arrival and restore](#native-character-transfer) before a run that depends on a mounted or paired actor.

### Local pickup path

The [transport flows](../../Code/tests/games/transport_flows.cpp) and the UnitTests loopback cases use
real IPv4 UDP sockets on 127.0.0.1 with OS-assigned ports. They require local sockets but no external service. Each game gets its own fake engine. They use real ENet packets and exercise admission,
two competing guests, release and regrab, late arrival, load replacement and disconnect. The
[stack cases](../../Code/tests/games/stack_pickup_flows.cpp) cover numbered stacks, different placed rolls,
an inventory reader and scripts that change or consume a pickup.

On 2026-12-12 the [scenario](../../scripts/coop_harness/scenarios/physics/guest_drop_reaches_host.py) passed on the original harness
at `6c3937c6c` and again after the cleanup at `2e6bea602`. Each run started two fresh Steam 1.7.104 games
with the same plugin order. Both reported a heartbeat and a loaded world. The harness connected them
once per run and activated three placed references in order. Both games lost each reference and read back
the same counts on both runs.

The inventory counts below come from the harness's `pickup_status` replies. In `rewrite-handlers` the original
console captures are `build/duo-pickup-<ref>.log` and `build/duo-final-<ref>.log`. The review copied them
unchanged into the matching local folders under `build/coop-test/runs/`. Each folder contains
`pickup-launch.log` and `placed-pickup-<ref>.log` for each reference below. These are local build artifacts.

| Revision | Launch folder | Run |
|---|---|---|
| `6c3937c6c` | `20261211-235856-duo` | First session, which loaded after midnight |
| `2e6bea602` | `20261212-001914-duo` | Same three actions after cleanup |

| Taker | Fort Greenwall reference | Host before → after | Guest before → after |
|---|---|---|---|
| Guest | Tankard `000F83CC` | 0 → 0 | 0 → 1 |
| Guest | Stack of three arrows `0008A8EE` | 23 → 23 | 23 → 26 |
| Host | Tankard `000F83CD` | 0 → 1 | 1 → 1 |

The startup logs show lock-order reports before the pickups. None is marked `[ours]` or
`live lock order inversion` by the [lock tracker](../../Code/hooks/BSCore/LockOrder.cpp).
This check cannot establish lock safety.

To repeat on fresh saves, check shared ownership before launch and each scenario. The harness queues
and claims the duo. Stop your own pair as soon as the check ends, including on failure.

```bash
python3 scripts/coop_test.py duo --load-only --keep-running --cell FortGreenwall01
python3 scripts/coop_test.py scenario placed-pickup --object 000F83CC --taker guest
python3 scripts/coop_test.py scenario placed-pickup --object 0008A8EE --taker guest --quantity 3
python3 scripts/coop_test.py scenario placed-pickup --object 000F83CD --taker host
python3 scripts/coop_test.py stop
```

Save the terminal output of each scenario with its launch logs. The separate scenario process prints
the before and after readings to stdout. The plugin startup logs do not contain those readings.

The scenario checks both native quantities, activates once and waits for the reference to disappear on both
games. The taker's count must rise by the stack size and the other count must stay unchanged. The default
quantity is one. The scenario requires a specified reference and runs separately from scenario batches.

The [local session](../../Code/harness/TestHarness/Play/LocalSession.cpp) reads `session.txt`.
A fresh 32-character lowercase hex ID hosts. Append ` join <port>` to the guest's fresh ID.
Both this form and the older explicit `transfer` spelling use the host world. The guest
selects a character and installs the transferred save through the production session path.
[LocalPlay](../../Code/harness/TestHarness/Play/LocalPlay.cpp) supplies loopback identities.
It cannot verify Steam authentication. See [Session.h](../../Code/harness/TestHarness/Play/Session.h)
for creation and returning-character selections. Player builds omit local admission.

The command server accepts `activate` and `pickup_status` with the placed reference's
unsigned numeric form ID in `object`. Activation goes through Skyrim. The reply acknowledges the call.
Verify the result separately.

- Check `pickup_status` on both games. Wait for `known` and check both `present` and `native_present`.
  A null native result means unresolved. It cannot establish removal. Check `held` independently.
- Compare the winner's count before and after. `carried` counts the original stack. `carried_base` includes
  new ownership and equipped variants. Compare them to `expected` and `expected_base` respectively.
  Null means an active reader prevented observation.
- Activation through the command server bypasses button timing. Use the [keyboard check](#copies-and-movement)
  for a refused hold, movement and a fresh tap. Test a different leveled roll separately.
  A placed pickup alone cannot verify Steam admission, newly dropped items or crafted potions.

### Evidence from the implemented milestones

| Requirement | Offline checks | Still to verify in the game |
|---|---|---|
| [Own game first R4–5](../requirements/general/own-game-first.md) | [Host ordering](../../Code/tests/host_authority/pickup_tests.cpp) covers a guest arriving first, a frozen update, an old life and a departed sender. | Delivery from the live transport and the VM update. |
| [Physics R1](../requirements/features/physics.md) | [Transport flows](../../Code/tests/games/transport_flows.cpp) check movement, rotation, a stationary hold and disconnect. | Rapid regrab and cleanup when the held body unloads. |
| [Physics R2](../requirements/features/physics.md) | [Pickup flows](../../Code/tests/games/pickup_flows.cpp) exercise both players holding the cup, release before approval, lost motion and a later arrival. | Repeated holds and release before the host answers. |
| [Items E4 and E17](../requirements/features/items.md) | [Alias flows](../../Code/tests/games/alias_flows.cpp) cover reentry, uncertain results, a reader and competing requests. Pickup flows check cleanup after a grip changes. | The Golden Claw advances its quest, and a menu reader releases its native references safely. |
| [Party payment R1–5](../requirements/party/party-payment.md) | [Arithmetic](../../Code/tests/unit/inventory/payment_tests.cpp), [host decisions](../../Code/tests/host_authority/commerce_tests.cpp) and [two-game flows](../../Code/tests/games/commerce_flows.cpp) cover shortfalls, odd items, personal sales and two charges in flight. | Actual script filters and counts, dialogue checks and menu operations. |
| [Actors](../requirements/features/actors.md) and [head tracking](../requirements/features/head-tracking.md) | [Representation](../../Code/tests/games/representation_flows.cpp) covers a missing process, reentry, rebuilding a face, new lives and continuously changing health. [Host authority](../../Code/tests/host_authority/actor_authority_tests.cpp) rejects a report from the wrong player. | A nonempty tint set, a changed outfit, gaze, teardown and suppression of simulation on other games. |
| [Movement R1–2](../requirements/features/movement.md) | [Worker samples](../../Code/tests/games/sample_flows.cpp) and [motion playback](../../Code/tests/games/motion_playback_flows.cpp) cover late packets, teleport, a missing model across doors, handoff, driver loss, collision and rest. | Controller movement across doors and furniture, interpolation and the timing of native physics writes. |
| [Animation R3–4 and E16](../requirements/features/animation.md) | [Graph playback](../../Code/tests/games/graph_playback_flows.cpp) checks a shared clock, missing inputs and graph replacement. [Clip lifetime](../../Code/tests/games/clip_lifetime_flows.cpp) checks synchronous completion, replacement, a concurrent reader and shutdown. | Verify the native requester lock and callback lifetime through file completion and unload. Check random state, loop phase and graph updates in the game. |
| [Session R1–3](../requirements/features/session.md) | [Arrival](../../Code/tests/games/arrival_flows.cpp) changes the world before capture, before file pickup and during transfer. [Restore](../../Code/tests/games/restore_flows.cpp) covers rewinds, missing and returning characters, refusal and failure after reversion. [Connection](../../Code/tests/games/connection_flows.cpp) keeps the same listener and delivers an old packet after a rewind. | Record the actual save boundary and co-save section. Verify the real file job, load callbacks, inventory, UI, Steam session and listener across loads. |
| [Arriving later R1–3](../requirements/general/arriving-later.md) | [Host decisions](../../Code/tests/host_authority/arrival_authority_tests.cpp) cover early requests and grant overflow. [Character selection](../../Code/tests/unit/join/arrival_tests.cpp) and [inventory checks](../../Code/tests/unit/join/saved_inventory_tests.cpp) cover reward progress and contradictory records. | Confirm native removal of host-only items and absence of repeated quest effects. |
| [Mounts R1–3](../requirements/features/mounts.md) | [Ride starts](../../Code/tests/games/riding_flows.cpp) and [authority](../../Code/tests/host_authority/ride_authority_tests.cpp) cover a lost race, stale inputs and motion handoff. [Passengers](../../Code/tests/games/passenger_flows.cpp) and [seat recovery](../../Code/tests/games/seat_recovery_flows.cpp) cover two passengers, late arrival, interruption, detach and a missing driver slot. | Check the actual 41532 attach, 41539 detach, graph and controller lifetime, steering, and the final position on a border. |
| [Kill moves R1–3](../requirements/features/kill-moves.md) | [Selection](../../Code/tests/games/kill_move_flows.cpp), [authority](../../Code/tests/host_authority/pair_authority_tests.cpp), [callback order](../../Code/tests/games/blow_flows.cpp) and [recovery](../../Code/tests/games/pair_recovery_flows.cpp) cover conflicting actors, blocked replay, controls, credit, release and motion after death. [Restore](../../Code/tests/games/restore_flows.cpp) checks a body loaded from a save and dragged afterward. | Verify the real action selection and timing, both native instances and flags, layout sweep, victim controls and camera. Trace the precise native job through enqueue, cancellation or delivery and check actual credit and fall. |

The blocked grabs in `dc4d621a2:Code/tests/games/physics_flows.cpp` concern `TryGrab`.
The [current pickup case](../../Code/tests/games/pickup_flows.cpp) checks both the refused hold
and a fresh tap. Preserve the situation and document any changed expectation against its requirement.

## Choose a layer

| Layer | Location | Purpose | When |
|---|---|---|---|
| Unit, authority and Wire | `Code/tests/unit/`, `host_authority/`, `encoding*.cpp` | Rules, ordering, sender checks and bytes | Every change |
| In-process games | `Code/tests/games/` and `Code/tests/fake/` | Production features with fake native operations, including loopback cases | Every change |
| Skyrim | `scripts/coop_harness/scenarios/` | Real engine behavior, input, integration | Target affected flows |
| Soak | The same Skyrim flows with fresh launches and shuffle | Crashes and order dependence | Release acceptance |

## The bug-fix flow (2026-10-30, the user: the most important rule)

For ordinary fixes follow [the project guide](../../CLAUDE.md#the-bug-fix-flow-the-most-important-rule-here),
including understanding the engine path first. During the handler rewrite use the
[scoped workflow](../../CLAUDE.md#handler-rewrite).

```
1 a coop scenario recreates the bug        tier 3, once; by default played through the MCP and exported
2 a GameTests flow fails on it             tier 2 (the "smoke test"); teach the fake first if needed
  -> free the duo: nothing below needs Skyrim
3 unit tests for the logic, then the fix   tier 1
4 the GameTests flow passes                tiers 1-2, iterate here
  ...later, combined runs: step 1's        tier 3, before a push or merge or at a cadence;
     scenarios with the others              possibly another agent
```

Model the observed engine fact in the relevant [fake port](#in-process-game-flows).
Release the shared duo as soon as Skyrim is no longer needed. Iterate offline and retain
the regression case. See [CLAUDE.md](../../CLAUDE.md) and [AGENTS.md](../../AGENTS.md).

## Discover and select

These commands require no Skyrim processes. `affected` picks the flows a change needs from each changed file's tags
(`scripts/coop_harness/source_tags.py`: its folder's, unless the file is listed); `affected --check`, in the gate,
fails on a file with none.

```bash
python3 scripts/coop_test.py --help
python3 scripts/coop_test.py scenario --dry-run
python3 scripts/coop_test.py scenario --tag inventory,hands --dry-run
python3 scripts/coop_test.py affected --check
python3 scripts/coop_test.py affected --files Code/sync/inventory/Pickup.cpp
build/linux/x86_64/debug/GameTests --list-test-names-only
```

The [authoring guide](duo-tests.md) describes the feature modules and test tiers.
[The migration ledger](../../scripts/duo_scenarios.tsv) maps each name in the
[December review](../audit/duo-scenario-review-2026-12-15.md) to its destination or cut reason.
The earlier [native checks](#native-slice-checks) document historical runs and use their original names.

```bash
scripts/coop_test.py list --tag items
scripts/coop_test.py run --tag mounts --dry-run
scripts/coop_test.py run native-chest --offline
scripts/coop_test.py run --tag gate,journey --dry-run
```

Use `run` for complete scenarios. It chooses every required start, including extra rounds
that need a fresh reference or a different save. A comma-separated filter accepts any of the
named features or tags. Duplicate names and multiple matches select the same scenario once.
Unknown names, unknown tags and empty selections fail. An unavailable second account makes
its scenario inconclusive. Use `--repeat` for multiple passes and `--shuffle --seed NUMBER`
to reproduce a particular order. The [history](../../scripts/coop_harness/runner.py) records
each complete result and links the observations for each launch. A new gate or journey
candidate needs five shuffled passes on one clean revision. Consecutive baseline scenarios
with the same boot arguments share one pair ([one pair for consecutive scenarios](#one-pair-for-consecutive-scenarios));
the dry run shows which.

Use `scenario` for manual playback on an already running pair. Its default connected batch
omits late saves, heavy flows and input scenarios outside the gate. Two-account flows
require a configured guest account or an explicit name. A filtered batch includes restarts
only by name or through the restart, gate, heavy or journey tags. The dry run lists
separately launched fixtures and the reasons for exclusions. Start each loaded fixture on a
fresh pair and run it by name. Run scenes by name too. An empty manual batch exits nonzero,
including when every matching scenario needs a separate launch.

For ordinary bug-fix step 1, record and play the bug in Skyrim first. Teach the fake the missing
fact. Keep the scenario in the default run. Add a gate checkpoint or a new gate flow only for a
real engine boundary the fake cannot exercise.

## Run targeted Skyrim flows

Every worktree shares the machine's duo and its automatic lock ([a second pair](#two-pairs) is off by default). In a worktree, link the main
checkout's `build/coop-test/CHAT.md` and `DUO.md` individually, keeping prefixes and evidence isolated. Use
`stop` when Skyrim is no longer needed, and never stop games another checkout holds (`stop` refuses).

### The duo lock

`scripts/coop_harness/duo_lock.py`, in the main checkout's `build/coop-test/` (found through git, so every worktree
shares it): `duo.json` is the truth, guarded by an `flock` on `duo.lock`; `DUO.md` is a view it rewrites (Rules,
Now, Waiting, new Log lines first). Nobody edits `DUO.md` or asks the user. This is pair 1's lock. Pair 2 has the same
one in `duo-2.json`, `duo-2.lock` and `DUO-2.md`, and everything below holds for each pair by itself.

```
command starts (duo, scenario, reload, repro, launch, play, profile, soak, quest-walk, affected --run,
                MCP duo_start, duo.py run)
  token = new file, flock'ed for this process's life (freed by the kernel however it ends)
  holder is this checkout, alive   -> join the hold, run
  free, nobody ahead               -> hold, run
  holder's tokens all free (stale) -> stop its games (its checkout's `stop`), log it, hold, run
  first in line, the hold interactive (MCP, keeper) and held 15 min since someone started waiting
                                   -> stop its games, log it, hold, run (the cap: COOP_DUO_CAP_MINUTES)
  else                             -> join the queue's end, watch the token ahead, re-check when it
                                      frees and every 30 s (renews the place); COOP_DUO_WAIT (2 h) then fail
every look at the state
  a queued token that's free, or not polled for 5 min (COOP_DUO_QUEUE_STALE_MINUTES) -> dropped, logged
command ends
  its games still run (duo --keep-running) -> hand the hold to a keeper (`duo.py keep`): it frees
      the hold on `coop_test.py stop`, 1 min after the games end, or after 30 idle minutes
      (COOP_DUO_IDLE_MINUTES; it stops the games first); capped like the MCP's hold (below)
  else -> release with a Log line; the next waiter's block on our token returns
```

- One checkout holds at a time; its other commands (and the MCP's `duo` subprocess) join that hold.
- A process that drives the games (`Game.rpc` with anything but a read or a trace) must hold or have joined the hold,
  descend from a process that did, or have come in through `coop_test.py`'s CLI; a bare `Session` in a scratch script
  is refused with a pointer to the MCP. `COOP_HARNESS_FREE=1` bypasses on purpose (`game.py`, `READ_COMMANDS`).
- The MCP server holds it from `duo_start` (waits `wait` seconds, then fails keeping its queue place for the next
  call) until `duo_stop` or the server's exit.
- Nothing hands the duo over: a waiter takes it from inside its own `acquire`, when it is first and no hold lives. So a
  live process that stopped calling (an idle agent's MCP server keeps its token) would block everyone behind it for
  good, which is why a place lapses without polls. `duo_start` and `duo_wait` renew it; a lapsed session that calls
  `duo_start` again rejoins at the end. The holder and keeper keep their own rules (above).
- `duo_stop` on a session only queued leaves the queue ("left the queue, was number N").
- **The cap.** An agent holding the duo while it read IDA between measurements kept two others waiting about 50
  minutes (2026-11-07): the idle timeout never fired, since it called the duo every few minutes. So an interactive hold
  (the MCP's `duo_start`, marked `capped`, and a keeper's) is taken by the first in line once it has been held 15
  minutes with someone waiting (`over_cap`: from the later of the hold's start and the head's arrival, so a hold just
  handed on is not cut short). With nobody waiting there is no limit. A batch command's hold (`scenario`, `profile`,
  `duo.py run`) ends by itself and is never capped; nor is a keeper's while a batch command of its checkout is joined
  (`duo --keep-running`, then `scenario`: `capped_hold`; `acquire(batch=True)` marks the commands that end by
  themselves, `BATCH_COMMANDS`, so `play --attach` does not), which the nudge skips too. The capped session's next driving command is refused ("holds no
  duo"), its `duo_stop` leaves the new holder's games alone, and `duo_start` queues it again. The waiter's message and
  `duo.py status` say how long until the cap.
- **The reminder.** `scripts/duo_hook.py` (a PostToolUse hook in `.claude/settings.json`) tells a session whose
  checkout holds the duo while others wait to free it, when it reads code, uses IDA, edits or builds; at most every 2
  minutes. It reads `duo.json` without the mutex and never blocks.
- **The nudge.** The reminder needs a tool call, so a session gone idle while holding is never told. The agent-pool
  watcher runs `scripts/duo_nudge.py` every 90 s: an interactive hold that sent the games nothing for 4 minutes
  (`last_used`) while someone waits gets its worker messaged (`agent send`) to free it, at most every 10 minutes per
  hold (`COOP_DUO_NUDGE_IDLE_MINUTES`, `COOP_DUO_NUDGE_EVERY_MINUTES`). It takes nothing; the cap still does.
- `scripts/duo.py status` shows the holder, the queue, ages and each place's last poll and id;
  `scripts/duo.py leave <name or id>` drops a stuck place by hand (sessions sharing a name need the id);
  `scripts/duo.py run -- <command>` waits, holds for the command, stops its games and frees the duo.
- Tests: `DuoLockTests` in `scripts/coop_harness/test_duo_lock.py` (contending processes, FIFO, a killed holder, a stale
  takeover, the MCP's hold, the keeper, leaving the queue, a stale head skipped, a live waiter kept, the cap) and
  `DuoHookTests` (the reminder), `DuoNudgeTests` (the nudge), `DuoPairTests` (two pairs side by side, and beside the
  lock code from before there were two).

### Beside other work

The games start at nice -10 (`start_game`, passwordless `sudo`). A Wine server sets itself back to 0 as it
starts, so it gets its priority once the plugin is alive (`raise_wine_server`). On 2026-12-23 another project's browser tests put 69
jobs on 28 threads. The games fell from 55 to 15 frames a second, and two of three `native-mounts` failed on it.

Priority was not enough: under that load a game's main thread waited for a processor 7 % of the time and ran 29 %. The
frame rate hung on `dxvk-submit`, busy 90 % of a quiet game. NVIDIA's driver cannot give a frame to the off-screen
display server, so that thread writes each through a socket: 11 ms at 1280x720, 3 ms at 640x360 (vkcube, 2026-12-23). So
an unseen game's window is 640x360 (`Runtime.window`). A game on the desktop keeps 1280x720, and so do the points the
harness clicks: the game answers in that layout (`LayoutScale`, `Play/Menus.cpp`). With the small window the thread is busy 39 %, and three trials kept 16.4 ms a frame, one of
them through a short burst of load (a long one is not measured yet).

A slow game fails no scenario for being slow. Waits count seconds of play (`pace.py`), and a collision trial allows an
object half as much again as vanilla did (`collision_metrics.py`).

### Two pairs

**One duo runs at a time unless the machine allows two:** `COOP_DUO_PAIRS=2` in the environment or
`~/.config/skyrimcoop/paths.env`. The user allowed two on this machine on 2026-12-16. Memory is the limit. In the
first trial, an indoor and an outdoor pair beside other work left 4.0 GiB available (8.4 GiB with one pair) and 14 GiB
went to compressed swap in 7 minutes. When a scenario fails with both up and passes with one, suspect the load first.

When two are allowed, `scripts/coop_harness/pairs.py` says what each owns:

| | Pair 1 (the default) | Pair 2 |
|---|---|---|
| Lock, queue, view, nudge record | `duo.json`, `DUO.md`, `nudged.json` | `duo-2.json`, `DUO-2.md`, `nudged-2.json` |
| A checkout's install, control files, prefixes, saves, logs, runs | `build/coop-test/` | `build/coop-test/pair-2/` |
| Displays, host and guest | `:99`, `:100` | `:199`, `:200` |
| Tracy ports, host and guest | 8086, 8087 | 8088, 8089 |

Choose the pair for a checkout with `scripts/duo.py pair 2`, for one command with `COOP_DUO_PAIR=2`, and for an MCP
session with `duo_start(pair=2)` (a running server keeps the pair it started with). `scripts/duo.py status` shows both.
A message about a busy pair says when the other one is free. Nothing moves a command to it by itself.

- **Older checkouts** know one duo. Pair 1 keeps every name that one had, so they share its queue as before. They
  never see pair 2. The agent-pool watcher runs the main checkout's `duo_nudge.py`, so pair 2's nudges start once the
  main checkout has this code.
- **Still shared:** the Steam library and the game's archives (read only, linked), the `coop2` user, its one Steam
  client and session bus, the `coop2` network namespace, and the [flow history](../../scripts/coop_harness/runner.py).
  Setting up the namespace or starting Steam takes `netns.lock` or `steam.lock` beside `duo.json`.
- **The line between a pair's games** goes through the namespace's loopback, on a UDP port the system picks for each
  host. `check_same_world` compares the random world ID both games report after a join, so a guest in the other pair's
  world fails there.
- **`line_delay`** puts each pair's delay in its own band of the loopback's queue, matched by its host's port. Until
  now it also delayed the namespace's link, which carries only harness commands in the default duo, including the other
  pair's. That part is left to `COOP_CLIENT_USER`. An older checkout's boot still clears the whole loopback queue, so
  `check_line_delay` makes a scenario that lost its delay inconclusive.
- **Pair 1 only:** packs (they play in the pack's own folder) and `COOP_CLIENT_USER`.

On Linux both games use **your Steam account by default**. Check the [account settings](#two-steam-accounts)
before launching the duo.

```bash
python3 scripts/coop_test.py duo --keep-running
python3 scripts/coop_test.py scenario player-equipment-guest
python3 scripts/coop_test.py scenario --tag inventory --repeat 2 --shuffle --seed 42
python3 scripts/coop_test.py scenario player-equipment-guest --until-fail 10
python3 scripts/coop_test.py stop
```

`duo` deploys the current harness DLL and loader and records each player's home. Use `duo --save NAME --level N`
for a saved story. `reload` swaps a rebuilt DLL into a running duo and reconnects it; it needs the resident loader.
On Linux each game has its own saves in a separate Proton prefix under `build/coop-test`. After each launch
`run` removes a new save only if SKSE's log and the folder's events show that this game wrote it. The saves of a
pair kept for the next run stay. Older, changed
or unclear files stay. `party-save` and `native-death` need empty folders: `run` renames both `Saves` folders
to `Saves.coop-prior` and puts them back once the games have stopped, or before the next launch if the harness
was killed. Leftovers it cannot attribute move to `coop-unclaimed-*` beside `Saves`
([`save_folders.py`](../../scripts/coop_harness/save_folders.py)). To override
`SKYRIM_STEAM_LIBRARY`, `SKYRIM_STEAM_GAME_DIR`, `IDA_DIR` or the account settings, use the environment
or `~/.config/skyrimcoop/paths.env` (`KEY=value` lines). [Environment values](../../scripts/local_paths.py)
take precedence, even when empty. `SKYRIM_GAME_DIR`, `SKYRIM_PROTON_DIR`, `SKYRIM_RUNTIME_DIR` and
`COOP_DLL` override installation paths. `--visible` shows the games on
the desktop. `watch --instance both`, `screenshot`, `look`, `status`, `desync` and `world-diff` inspect a live duo.

To play by hand, `play [--control host|guest] [--cell CELL]` (default the Sleeping Giant Inn) boots the duo with only
the controlled game on the desktop, in a window on the primary monitor, and the other off-screen with a live `watch`
view on the second monitor. The other game's player follows yours and faces it, so the view shows your player as the
other game draws it (below); chat `!stay` stops it, `!follow` starts it again, `!watch` turns it once, and
`--no-follow` starts it staying. Only an uncovered window keeps
running (KWin stops completing a covered window's presents, and a game that missed one stays stuck), so keep the
played window in front; the off-screen game never stops. Playing the other side means `stop` and `play --control`
again. Tried and dropped (2026-11-01): both games visible (a window covered while booting hung for good) and VNC
views of the off-screen games (`x11vnc`: the mouse never reached Skyrim).

The follow (`scripts/coop_harness/follow.py`, 2026-11-13) drives the other game's player AI-driven
(`Game.SetPlayerAIDriven`), every quarter second:

```
copy of your player missing  -> wait (the party tether brings the follower across a door or a trip)
more than 2500 units apart   -> place beside it (the harness's checked placement: floor, headroom, sight)
behind (350+, or 200+ up or down), moved < 60 in 3 s, the follow set 5+ s ago (a new one takes 2-5 s to set off)
                             -> a 6 s PathToReference leg round what stops it; after 2 legs, place
no follow set                -> Actor.KeepOffsetFromActor(copy, catch-up 350: runs, follow radius 200: walks, stands)
standing within 350, facing off by 25+ degrees (at most every 1.5 s) -> face it (the harness's `face`)
```

The engine paths and paces it, so it walks round tables and through doorways as an NPC follower would; placement is
the last resort. Tried on the duo (2026-11-13, the Sleeping Giant, each player walking to three NPCs in turn): the
host's follower stayed within 245 units, standing 140 off and facing; the guest's, before the set-off rule, took two
path legs and a placement because each leg restarted a follow that had not set off yet. `decide` is the pure part (Python units `coop_harness.test_repro.PlayFollow`). Ctrl+C (or `!stay`) clears
the follow and gives the player back.

`play --vanilla [--cell CELL]` is the same window and cell for one solo game without our plugin, to compare by hand
how the game plays without us: `launch --vanilla`'s stand-in plugin (build `SkyrimCoopVanillaHarness` first), no guest
and no view. The game keeps running until `stop`, and the next normal launch redeploys ours.

The runner restores the baseline before the batch and after each flow. A baseline records placement, equipment,
level, maximum actor values, the items each player and its copy carry, weather/calendar and actor population;
a player still in combat or behind an open menu is off it too. The reset gives each player back its items (a
copy follows its owner) and closes a left menu with Esc. Saved stories keep quest weather/time and
placed story actors; new test actors still fail cleanup. The same actor, world and lock comparisons run after actions.
Existing baseline world differences are recorded once. New differences left after cleanup fail that flow; the
runner does not expand that initial allowance to hide contamination. Instead it gets the games back without a boot:

```
duo --keep-running, and each batch's start: settle -> the host saves `coop-baseline` (BASELINE_SAVE)
a flow leaves the games off the baseline (still that flow's cleanup FAIL)
  -> the host loads coop-baseline, the guest loads with it (the MCP's retry), settle      [seconds]
  -> still off, or the load failed -> boot again with boot.json's arguments               [minutes]
reload (cog swap) -> host + join again -> settle; off the baseline -> the same two steps
```

The summary names each flow that broke the baseline and how it was restored. The same happens when the games are
off the baseline before the first flow. `--no-restart` stops the batch there instead. `run` restores the same way
between the scenarios that share a pair, except that it never reboots inside a pair (below).

Failures are reported as `setup`, `action`, `comparison` or `cleanup`. The original error stays first if cleanup
also fails. Named waits emit checkpoints. Evidence is written under `build/coop-test/results/`
before runner restoration, with both games' status captured at a harness failure. A failed restoration stops the
batch even without `--fail-fast`. `--until-fail N` stops at the first failure, requests both games' bug reports and
skips batch restoration; a flow's own `finally` cleanup still runs. Reports retain at-failure snapshots even if a
flow cleaned up its actors before returning. `report`, `crash` and the original diagnostic commands remain available.

### One pair for consecutive scenarios

A fresh pair for every scenario pays a boot to a settled, saved baseline (23 s in QASmoke on 2026-12-20) and a stop
(about 5 s) each time, which is most of a short scenario's time. `run` (`scripts/coop_harness/suite.py`) now cuts its order into runs of consecutive
scenarios that can share a pair: a `baseline` fixture, no rounds, no second account, not `party-save` or
`native-death` (they need empty save folders), and the same boot arguments (`launch_args`: cell, save, plugins,
NPC, level). Each run boots once, as `scenario` does on a kept pair:

```
hold the duo, boot, settle, the host saves coop-baseline, read both games and the machine
each scenario: its flow and cleanup, then (unless it was the last)
  left off the baseline -> load coop-baseline (restore_baseline, reboot=False)
                           not back -> stop the pair: the next scenario boots fresh
  read both games and the machine -> pair_reuse.decide -> next on this pair, or stop it
the run's last scenario: the guards allow the pair and nobody waits -> keep it (below)
otherwise: stop the games, put the save folders back, free the duo
```

`loaded`, `scene`, `saved-story`, rounds and two-account scenarios keep a fresh pair each, as before. A stopped pair
frees the duo, so a waiting checkout goes first, and the next scenario queues for a fresh one.

**The guards** (`scripts/coop_harness/pair_reuse.py`, one place, the reason beside each value; `decide` is pure,
tested in `test_suite.PairGuards`). Before each further scenario the pair stops when:

- it has played 10 scenarios (`FLOWS_PER_PAIR`): memory no reading sees still ends with the pair;
- a game's resident plus swapped bytes grew more than 1 GiB over its reading after the first settle
  (`GROWTH_BYTES`; a game restarted by its scenario counts from its new process);
- the machine has under 2 GiB available (`MIN_AVAILABLE_BYTES`) or memory pressure `some avg10` is 10% or more
  (`MAX_PRESSURE_SOME_AVG10`; `utilities.machine_reading`);
- someone has waited for the duo 15 minutes while it was held (`duo_lock.waited_minutes`, the same
  `COOP_DUO_CAP_MINUTES` as an interactive hold's cap; a batch hold is never taken, so `run` yields by itself);
- a game crashed, a game's memory could not be read, or the attempt stopped before its cleanup.

**Kept between runs.** A run whose last scenarios shared a pair the guards still allow, with nobody waiting, leaves
it running for this checkout's next run: `SharedPair.keep` writes `kept-pair.json` beside the host's `boot.json`
(its id, boot arguments, the hashes of what a boot deploys, the boot's start, flows played, the first settle's
readings, the baseline world), marks its hold `kept` and parks it with a keeper (`duo.py keep`). That keeper checks
every 2 s and stops the games and frees the duo as soon as anyone queues, or after 5 unused minutes
(`duo_lock.keeper_stop`, `COOP_DUO_KEPT_IDLE_MINUTES`); `over_cap` also lets the head of the queue take a kept hold at
once, so nobody's turn waits on an idle kept pair. `duo.py status` shows it as `[keeper] [kept pair, idle Nm]`.

```
the next run of this checkout joins the keeper's hold -> take_kept: the hold is the run's, the keeper ends
adopt only if (pair_reuse.adoption_problem): the same boot arguments, the plugin, loader, UI files and bundled
  start plugin byte-identical to the boot's (`source_hashes`), the running games the kept boot's,
  at the baseline (prepare_baseline, else a load of coop-baseline), and decide still allows it
then the guards count on over the pair's life: flows, growth from the first settle, the queue's 15 minutes
otherwise: stop the kept pair, boot fresh
```

A `loaded`, `scene`, `saved-story`, rounds or two-account launch of this checkout stops a kept pair first, and so
does the MCP's `duo_start` (it boots its own); `duo_stop` on a session that joined the kept hold stops it and frees
the duo, as `coop_test.py stop` does. A SIGTERM or SIGHUP to a run stops the pair it was using; a kept pair is the
keeper's until one of the above.

A guard is never a failure. Each decision is in the scenario's `run.log` and the console, and every history row from
`run` has `pair_use` (1: a fresh boot) and `pair`: the readings after the first settle (`settled`), after the
scenario (`after`: each game's pid, resident, swapped and virtual bytes, and the machine), a restore by load
(`restored`), what came next (`next`), the pair's `id` across runs and `adopted` on a run's first scenario on a
kept pair. A scenario's `seconds` is its share of the wall clock: the boot on a first
use, its flow, a restore and the stop on a last. Gate credit is unchanged: a scenario after another starts from a
baseline its predecessor's cleanup or the load verified, and a scenario whose own cleanup failed keeps
`restored: false`.

**Tried on the duo** (2026-12-20, `names-in-every-case sneak-client-player player-equipment-guest
dropped-item-handed-back`, all passed on one pair). The boot to a settled, saved baseline took 23 s in QASmoke,
the stop about 5 s. The fresh-boot medians in the history for the same four were 111, 34, 42 and 71 s; on the
shared pair the last three took 3.4, 11.9 and 40.7 s (the last including the stop). Each game settled at
2.67 and 2.69 GiB; the host grew 0.17 GiB in `names-in-every-case` (a disconnect and rejoin) and 0.19 GiB after
three. That scenario restarts the guest, whose new process then counted from 2.69 GiB again. The machine had
8.6 to 9.2 GiB available with 13.7 GiB swap in use and no memory pressure. So 1 GiB is five times the largest
growth seen in a pair's life (a 20-scenario soak round on one pair grew 0.25 GiB, 2026-10-23), and 2 GiB
available is well below what one pair leaves.

### Launch deaths

About 0.8% of launches die in Wine's start-up, before our DLL loads (2026-12-17). The cause is still open: a Wine
child exits with code 1 before its start-up ends ([the write-up](../re/crashes/2026-12-17-renderer-no-window.md);
the launch's `+process` logging waits for the next one). So such a launch is started once more, in the open
(`await_or_relaunch`, green-suite's decision).
- Proof, while there is no plugin heartbeat, is one of the named signatures (`launch_death`):
  - `skse64_loader.log`'s `Launching ... failed (731)`;
  - proton.log's `get_desktop_window failed to start explorer` or `nodrv_CreateWindow`;
  - the launcher gone with no new SKSE or plugin log.
- A timeout alone is not proof.
- The dead launch's logs, and any crash log it caused, are kept in the run folder's `launch-death-<game>-<time>/`.
- Each relaunch is in the run's `result.json` (`launch_deaths`) and in the run's summary line. The suite's final
  line counts them.
- A crash log written before that game's heartbeat counts too, if that launch's proton.log has the explorer or
  `nodrv_CreateWindow` line. This holds whichever game the duo is waiting on (`check_for_crash`).
- A second death in the same launch fails as before. A crash or hang after the heartbeat is never relaunched.

### Quitting to desktop

A disconnect destroys the session while Skyrim is still running. A harness unload must also drain
native jobs and explicitly stop its workers before the DLL goes away. Quitting the process uses a
different path. [DllMain](https://learn.microsoft.com/en-us/windows/win32/dlls/dllmain) marks process
termination only on detach with a non-null reserved argument.
[The Visual C++ runtime](https://learn.microsoft.com/en-us/cpp/build/run-time-library-behavior?view=msvc-170)
calls this entry point before global destructors. `PluginOwner` then leaves resources that need live
game services or other threads to the OS. In particular, a rider must never detach a graph during
process teardown. The quit flag does no work in the loader beyond the assignment.

`UnitTests "[join][exit]"` checks ownership during reset, normal destruction and simulated termination.
It cannot prove loader behavior. A live check needs a player quitting during a visit, the process
exiting without a crash report and the other player returning to a usable game. Check both directions.
`scenario party-save --quit-to-desktop guest` and `scenario guest-brings-character-into-hosts-world --quit-to-desktop host`
use separate fresh, loaded pairs. The harness confirms the active visit just before the last click.
On Windows it checks the process exit code. Under Proton it requires the PID to exit within
30 seconds, no new crash report and an intact surviving process. A zero exit code is unverified there.
On Steam 1.7.104 under Proton, both scenarios passed at `5ce4e29ec` using the
[reload check's DLL](#session-checks-at-final-integration). Times in seconds are from
acknowledgement of the final click. The last column includes the time to confirm retirement of
the old copy and that the surviving player can give input.

| Local run on 2026-12-12 | Quitter | PID gone | Surviving game |
|---|---|---:|---|
| `201928-duo` | Guest after two host loads | 3.11 | Host saw the departure, 5.19 s |
| `202125-duo` | Host during a visit | 2.76 | Guest dismissed the disconnect notice and recovered their solo character, 9.76 s |

Neither run produced a new crash report. The quitting process logged `ExitProcess(0)`
with a stack. The check used PID disappearance and the surviving game's behavior.
`test_hook_install.py` checks source ordering only. It never exercises MinHook failure.

The solo process-lifecycle scenarios launch a fresh game, use native menu input to select Quit and confirm it,
and require Skyrim itself to exit without a new crash report. Wine helpers are stopped during cleanup:

```bash
python3 scripts/coop_test.py repro quit-main-menu
python3 scripts/coop_test.py repro quit-in-game
python3 scripts/coop_test.py repro quit-close-window   # the window's X / Alt+F4 (WM_CLOSE), docs/re/systems/game-window.md
```

**Heap tools on the duo.** `SKYRIMCOOP_HEAP_HISTORY=2` (MCP `duo_start heap_history=2`)
requests the last two million engine allocations and frees with stacks. Check the `heap`
readout, `expect_no_double_free` and `DOUBLE FREE` logs. The Linux harness normally sets
`SKYRIMCOOP_HEAP_QUARANTINE=256` to fill freed blocks and delay reuse. Set it to zero to disable.
The previous guide estimated about 500 MB per game. Inspect heap history separately when
a [freeze report](#lock-and-freeze-reports) names a suspect address.

These repros use the same duo reservation, display and process ownership rules.
The [original quit regression](../re/crashes/2026-11-01-quit-native-heap.md) records the
`[quit-desktop]` and `[native-lifetime]` assertions. Those tags are absent from the current suites.

### Two Steam accounts

The default Linux duo links files from the Steam install into `build/coop-test/game` and has its own
`Data/SKSE/Plugins`. Both [user settings](../../scripts/coop_harness/common.py) default to empty.
[The harness](../../scripts/coop_harness/runtime.py) uses each Linux user's Steam account.

| Linux settings | Host | Guest |
|---|---|---|
| Both empty | Current user | Current user |
| Only `COOP_DUO_USER=coop2` | `coop2` | `coop2` |
| `COOP_CLIENT_USER=coop2` with any `COOP_DUO_USER` | Current user | `coop2` |

Keep Steam running for the current user when either game uses it. The 2026-10-31 setup used
`COOP_DUO_USER=coop2` alone to keep the player's Steam free. Both games shared one account and connected
over loopback in the `coop2` network namespace. `coop_peer` runs in the host's namespace.

Invite and lobby scenarios need `COOP_CLIENT_USER`, two signed-in Steam accounts and a guest prefix
owned by the guest user. The harness prepares the `coop2` namespace as needed. Without `COOP_CLIENT_USER`,
the [runner](../../scripts/coop_harness/runner.py) skips `two-accounts` scenarios unless named explicitly.
Restore prefix ownership and test launch options afterwards.

As `coop2` a game has no sound server, and Wine's ALSA driver took this user's sound card itself (2026-11-01). With
no audio driver at all, though, Skyrim queues voice lines that never start, and every scenario waiting on one fails
(`dive-*`, `copy-ends-voice-line`, 2026-11-03). So Wine's Pulse driver is off and its ALSA driver plays to ALSA's
null device (`ALSA_CONFIG_PATH`, `/tmp/skyrimcoop-alsa-null.conf`, `game_env`): it discards the sound and keeps
time, and never touches a sound card. The games are muted anyway.

### Native XAudio

Every test prefix runs Microsoft's `xaudio2_7.dll` (9.29, the DirectX June 2010 redistributable), not Wine's builtin.
The builtin's voice callback list races Skyrim's audio start-up, and a game died in its audio thread about once in
500 launches ([the crash](../re/crashes/2026-12-17-xaudio2-callback-race.md)). On the user's decision (2026-12-17),
`prepare_prefix` installs it before each launch as winetricks' `xact_x64` does: the DLL into `system32`, `regsvr32`,
and `xaudio2_7=n` in `WINEDLLOVERRIDES` (`game_env`). The redistributable comes from Microsoft once, into
`build/third_party/directx-jun2010/`. Its SHA-256 and the DLL's are in `common.py`. A prefix whose DLL already has that
hash is left alone. One Proton has reset gets it again, and a failed download stops the launch.

`COOP_BUILTIN_XAUDIO=1` keeps Wine's builtin. Use it to see what players run: they still get the builtin and the race.

### The pack duo

`COOP_PACK=1` (or a pack name/directory, MCP `duo_start(pack=true)` or `pack="<name>"`)
uses the pack's SKSE, load order and INIs. The Linux harness detects the runtime from `SkyrimSE.exe`
unless overridden. Verify Steam 1.7.104 before normal development runs. Historical pack timings
below describe a different runtime. The configured `gts` pack reported 1.6.1170 on 2026-12-12.
Keep its launch check with the deferred compatibility work until a 1.7.104 pack is available or
legacy validation is requested. Pack preparation and optimization stay outside SkyrimCoop
(for example `SSESlopTweaks/scripts/prepare-pack.sh`).

- **Lookup order (`COOP_PACK`)**:
  - `COOP_PACK=1`: uses `COOP_PACK_DIR` (from the environment or `~/.config/skyrimcoop/paths.env`) if it contains
    `pack.json`; otherwise falls back to the pack enabled in SkyrimModSync (`sms status --json`).
  - `COOP_PACK=<path>`: uses that directory directly if it contains `pack.json` or `SkyrimSE.exe`.
  - `COOP_PACK=<name>`: checks `<COOP_PACK_DIR.parent>/<name>/pack.json`, then `<COOP_PACKS_DIR>/<name>/pack.json`.
- **Prepared pack directories (`pack.json`)**: relative `source`, `documents`, and `local` paths inside `pack.json`
  resolve against the pack directory. When `managed: true`, the harness runs directly out of that directory (skipping
  `link_pack_tree()`), refreshes prefixes named `pack-prefix-<slug>-{host,client}` (where `<slug>` includes an 8-hex
  canonical path hash) with clean source INIs plus `skyrim_ini` / `skyrim_custom_ini` overrides, creates `Skyrim.INI/SKSE`
  for older CommonLibSSE-NG plugins, applies `winedlloverrides` (plus `d3dcompiler_47=n,b` beside `SkyrimSE.exe`), and
  fails boot if `plugins_sha256` is set and `local/Plugins.txt` is missing or changed (rerun `prepare-pack.sh`).
- **Fallback (`sms status --json`)**: without a `pack.json` at `COOP_PACK_DIR`, `COOP_PACK=1` hardlinks the pack
  enabled by SkyrimModSync into `<filesystem root>/skyrim-coop-duo/game-pack` (`coop2` read-only, `Data/SKSE` and
  `Data/ShaderCache` copied), and applies the three generic memory-saving `Skyrim.ini` lines
  (`uiReferencesArrayDefaultSize=16`, `bLoadEsmInMemory=0`, `bLoadArchiveInMemory=0`).
- **Cgroup v2 memory caps (Linux)**: pack launches run inside `/sys/fs/cgroup/skyrimcoop-pack/<slug>-{host,client}`
  with `memory.high` set as a kernel memory reclaim and throttle threshold (not a hard limit — usage may exceed it under
  load, and reclaim may spill cold pages to swap/zram when configured). It starts at `6G` during boot and lowers to
  `2560M` once the game enters the world (`await_launch` for `coc`/`load`, `finishes_join` for a saved-world guest, and
  after `world_ready` on interactive `--main-menu` New Game via the MCP; configurable per pack in `pack.json`,
  `COOP_PACK_MEMCAP=0` disables it). If the cgroup controller or passwordless `sudo` is unavailable, launch warns and
  runs uncapped.
- Don't swap the pack (`playtest --modded`, `sms disable`) while it runs.
- A real New Game: `vanilla_start(plugin=true, main_menu=true, pack=true)` boots one game to the main menu (no `coc`);
  `press` and `screenshot` then drive New Game and the race menu.
- Pack mode defaults lock-order tracking, graph comparison and heap quarantine to off.
  Their overrides are `SKYRIMCOOP_LOCKORDER=1`, `SKYRIMCOOP_GRAPH_CHECK=1` and
  `SKYRIMCOOP_HEAP_QUARANTINE=256`.
- Measured on Gate to Sovngarde (2,551 plugins, SkyrimSE `1.6.1170`):
  - 2026-11-29 (unprepared GTS, single game to `QASmoke`): vanilla 2:42 (1:58 to menu + 0:35 `coc`); ours with
    lock-order/quarantine 4:30 (`coc` 2:20); ours in pack mode 2:27.
  - 2026-12-01 (prepared GTS with `SSESlopTweaks` + `pack-slim` + `dxvk.conf`, `memory.high` `6G` -> `2560M`):
    standalone `launch --vanilla` to `QASmoke` 46.9 s (warm shader cache); connected duo (`duo --keep-running` to
    `QASmoke`, both players visible) 92.7 s cold / 76.5 s warm; hot `reload` 6.5 s–10.8 s.
  - 2026-12-31 (both games to `QASmoke` with `--load-only`, no session; then Whiterun with the world running, 640x360):
    83 s and 28 fps at first, 41-50 s and a steady 60 fps (the limit) at the end; 65 at the city gate with the limit off.
    - Our code: [quest aliases](../re/systems/breadcrumbs-cost.md), [the status reply](../re/systems/harness-cost.md)
      and `PROTON_USE_XALIA=0` (Proton's gamepad helper took a core while the game started).
    - The test copy: TheosRenderPipeline, Community Shaders and Heliosphan (with HeliosTuning) off (`.dll.off`), short
      draw distances in `documents/SkyrimPrefs.ini`, 640x360 (`Resolution` in `SSEDisplayTweaks_Custom.ini`),
      `memory_high` 5G in the world. 3G cost no fps standing still, but the longest load went from 4.1 s to 6.9 s.
    - The prefixes: Proton writes about 110 MB of DLLs into each at every launch. On the nearly full NVMe drive the game
      process began 7-17 s after the launch; with both on `/mnt/gaming` (a link in `build/coop-test`) after 3 s.
    - The fast cores (`FAST_CORES` in `runtime.py`, every duo on Linux): the kernel left the main thread on a slow core
      about half the time. The same Whiterun view: 45 fps anywhere, 52 on the fast cores. Pinning only the main and
      dxvk threads gave less.
    - `Data/SKSE/Plugins/SPS.ini` (Skyrim Performance Solution, read again while the game runs): nearly no shadow casters,
      small far objects not drawn. 50 to 58 fps.
    - `documents/Skyrim.ini` and `SkyrimPrefs.ini`: no water reflections, ambient occlusion or screen space reflections,
      short light and shadow distances. Backups of all three end in `.2026-12-31`.
    - Light Placer off: 53 to 65 fps at the gate, limit off. Its extra lights cost the main thread about 2 ms a frame
      (`BSLight::sub_108281`, which lights reach which object).
    - ShadowBoost and SSEFpsStabilizer off: they raised the shadow distance to 3620-8192 whatever the INI said.
    - PreSSEDisplayTweaks off: it rewrites its settings and the resolution at every start, and once put both games back
      to 1920x1080, which the copy to the off-screen display held at 28 fps. Check the window size first when fps halves.
    - `MaxFrameLatency` 3 instead of 1 gained nothing.
    - Turning `hdtsmp64` and `cbp` off crashed both games while the player's hair loaded, so they stay on.

### On Windows

The duo runs natively on Windows ([windows.py](../../scripts/coop_harness/windows.py)),
first set up on Windows 10 on 2026-11-28. Git Bash runs `scripts/check.sh` with the
`build/windows-tests-config` test configuration and `build/windows/x64/debug` binaries.
The [Windows test gate](#windows-test-gate) is independent of the Steam and SKSE setup for live play.

**What you need**

- Git for Windows: run everything in Git Bash.
- xmake 2.8.5 or later, and Visual Studio 2022 Build Tools ("Desktop development with C++": the Windows SDK and CRT).
- Python 3.12 with the scripts' packages (`pyproject.toml`): `python -m pip install "mcp<2" lz4 Pillow psutil ruff`.
  Type `python`, not `python3`: on Windows `python3` opens the Microsoft Store. The checked-in Claude hooks and
  `check.sh` pick the right one through `scripts/py`. The `skyrim-coop` MCP server does not (`.mcp.json` runs
  `python3`; Claude Code says `CONNECTION_CLOSED`): override it for your checkout with
  `claude mcp add --scope local skyrim-coop -- python scripts/coop_mcp.py`.
- 7-Zip in `C:\Program Files\7-Zip` (the harness unpacks CrashLoggerSSE with it; Windows' own `tar` can't).
- Steam, running, with Skyrim Special Edition 1.7.104.

**Setup, once**

1. LLVM and the plugin: [the README](../../README.md#windows).
2. If Skyrim is not in Steam's default folder, point `~/.config/skyrimcoop/paths.env` at your library:
   `SKYRIM_STEAM_LIBRARY=D:\SteamLibrary\steamapps\common`.
3. SKSE 2.3.1 and Address Library v13 come from Nexus (no direct links). Put them in `build/runtime-vendor/1.7.104/`:

   ```
   skse64_loader.exe
   skse64_1_7_104.dll
   Data/Scripts/*.pex                                (from the SKSE archive)
   Data/SKSE/Plugins/versionlib-1-7-104-0.bin        (Address Library, "All in one" for 1.7.104)
   ```

**Run**

```bash
python scripts/coop_test.py duo --keep-running    # both games, the guest joins the host (about 40 s)
python scripts/coop_test.py scenario <name>       # a scenario on the running games
python scripts/coop_test.py profile --load wolves=15
python scripts/coop_test.py stop
```

The games show side by side (960×540 each, host on the left). The harness defaults
`SKYRIMCOOP_IGNORE_DEVICES=1` on Windows. [PlayerInput](../../Code/harness/TestHarness/Play/PlayerInput.cpp)
wraps the device poll while preserving the UI callback. To allow physical input in both games,
set `SKYRIMCOOP_IGNORE_DEVICES=0` before `duo`. `play` is Linux only.

**Unlike Linux**

- Both games run as you, on your Steam account. There is no duo queue (`duo_lock` needs `flock`): one duo per
  machine. The process that claims it owns it (`build/coop-test/windows-hold.json`): an MCP session's `duo_start`,
  until its `duo_stop` or its exit. Other sessions and `coop_test.py` commands are refused meanwhile. Only
  `coop_test.py stop` by hand still stops it.
- They share your `Documents/My Games/Skyrim Special Edition` (INIs, saves, SKSE and crash logs) and
  `Plugins.txt`, since Skyrim reads those from your user folders: there is no prefix per game. The harness changes
  your `Skyrim.ini` and `SkyrimPrefs.ini` for the run (window, mouse, volume, the Anniversary box seen). It keeps
  your own copies first (`build/coop-test/user-inis`) and puts them back once no test game runs. Until 2026-11-28
  a line-ending bug doubled those files' blank lines at each launch, to hundreds of MB, and the boot took minutes.
  The next launch shrinks each run of blank lines back to one.
- A crash log belongs to the game that is gone when it settles (`build/coop-test/crash-owners.json`).
- Each game is the process recorded at launch (`prefix-<game>/game.json`).
- `play`, the `xdotool` input actions, `watch`, `screenshot` and the two-account flows are Linux only.

## Repro with the MCP (2026-11-02)

Play a repro as `scene`, goal verbs, `observe`/`why`, `expect`, `record_export`: [repro-mcp.md](repro-mcp.md), "The play
flow". A recording with a scene away from the baseline exports with the tag `scene`: run it by name, on a duo booted for
it; several run in one command, each going home before the next (repro-mcp.md). In a fresh worktree a late save must be copied into `build/coop-test/prefix-host`'s Saves first.

`scripts/coop_mcp.py` is an MCP server (`.mcp.json`, server `skyrim-coop`) holding one harness `Session` open, so a
bug can be set up step by step in the duo instead of in a scenario rerun from the start. Design and status:
[repro-mcp.md](repro-mcp.md).

```
duo_start / duo_wait / duo_stop     claims and frees build/coop-test/DUO.md itself; refused while it is held
scene_reset                         the baseline, staged things gone, the world thawed
world_freeze / step(n)              Main::freezeTime in both games; step runs exactly n world updates in each
stage / drop / name_handle          a scene in one call; handles name things per game (host_player, guest_player)
act / press / mouse / console       checked actions, real input, console lines
observe / wait_rest / screenshot    both games side by side (apart: how far the two games have it)
expect                              the correct behaviour; a failing expect is the bug
record_start / record_export        the session as scenarios/recorded/<name>.py
go_to / talk / use / take / fight   goal verbs (walk, talk, activate, loot, fight)
menu / leave_dialogue               open or close menus; leave a conversation
travel / arrives_with_party         a far trip (coc) and the party tether's arrival
counters / network / press_to_motion   readouts (harness counters, network observations, press timing)
vanilla_start / quest_walk / job_wait  the vanilla stand-in; a quest walk on a duo booted from a late save
harness                             any raw harness command
verb spawn_horse                    that game's player types /spawn horse; the party's horse is named `horse`
                                    (dev-commands.md)
```

An exported scenario is an ordinary flow (`coop_test.py scenario <name>`): the runner resets the baseline first, and
its body unstages and thaws in a `finally`. It is step 1 of the bug-fix flow; the GameTests flow still follows.

## Playthrough flows (2026-11-05)

Real stretches of play as ordered, checked steps (a quest from start to reward, doors, a dungeon fight, loot), booted
from a save (`docs/design/playthrough-flows.md` at `b7b43a3bd`). A step passes when the game state is right; a difference
players would see marks it `SEEN` and the flow goes on; cosmetic copy differences are only listed. Combined runs, not
the push gate:

```bash
python3 scripts/coop_test.py flows riverwood-day-one              # boots the duo from the flow's save
python3 scripts/coop_test.py flows riverwood-day-one --from fight # from the checkpoint before a step
```

## Profiling

`coop_test.py profile` shows where a running duo's time goes, per game, over one window (default 20 s). It writes
`build/coop-test/profiles/<time>/summary.md` and prints it:

```bash
python3 scripts/coop_test.py profile                          # idle
python3 scripts/coop_test.py profile --load wolves=15         # a fight: god mode, 15 wolves at the host
python3 scripts/coop_test.py profile --scenario NAME... --seconds 60
python3 scripts/coop_test.py profile --load wolves=15 --stacks  # plus whole-process call stacks
python3 scripts/coop_test.py profile --route whiterun --seconds 60 --budget p95=33,p99=70,stalls_per_min=6
```

- `--route whiterun` walks one console route through the window (the guest follows); it also works on the vanilla
  stand-in (`vanilla_start`), so the same run with and without our plugin tells the machine from us.
- `--budget` fails the run over the given frame percentiles or stalls a minute. The MCP's `profile` tool runs the same.
- Record instrumentation settings alongside timings. `SKYRIMCOOP_GRAPH_CHECK=0` disables
  [graph comparison](../../Code/harness/TestHarness/Play/GraphStream.cpp). Then `graph_stream` returns
  an error. The old `GraphStreamCheck.cpp` retained text for every actor, about 300 MB per game
  after a three-minute Whiterun walk on 2026-11-28. The current observer retires expired channels.
  See [which profiles can be compared](#which-profiles-can-be-compared).

| Section | From |
|---|---|
| fps, frame-time and our update's percentiles | [`perf`](../../Code/harness/TestHarness/Play/Profiling.cpp) over `Diagnostics::Frames()` |
| CPU and memory | the game's process (psutil / `/proc`) |
| messages by name and way, KB/s | [message trail](../../Code/plugin/Diagnostics/MessageTrail.h) and cumulative local session bytes |
| each hook's calls per second | the breadcrumb counters (`Breadcrumbs::Totals`) |
| call stacks, engine and ours | `--stacks`: the plugin's sampler (`Code/harness/TestHarness/Play/Profiling.cpp`) |

**Tracy** (v0.11.1, BSD-3) is built in with the xmake option `profiler`:
- On in `scripts/xmake-msvc.sh f`; off in player packages unless `--profiler=y`.
- It is idle until a viewer connects, listens on localhost only (`TRACY_PORT`: the host 8086, the guest 8087), and is
  started and stopped by the plugin (`sync/core/Profile.h`), so hot reload works.
- It marks no zones. [Profile.cpp](../../Code/plugin/Diagnostics/Profile.cpp) plots hook calls per frame and
  periodically samples the working set, which the report's other sections show too.
- It has no call stacks: resolving them would hold our PDB open in the game and block relinking.
- To dig in, open a `.tracy` in Tracy's viewer (`build/third_party/tracy-0.11.1/tracy-profiler.exe` on Windows), or
  connect the viewer to a running game's port.

**The stack sampler** (`{"cmd": "sample"}`, test builds):
- Every millisecond it suspends the main thread and the seven busiest others, one at a time, and unwinds each with
  the crash handler's unwinder. It works the same under Wine as on Windows, with no admin.
- Python names the frames:
  - our DLL: `llvm-symbolizer` and its PDB (it warns when the build is newer than the games' copy)
  - SkyrimSE.exe: the nearest Address Library ID, named from `docs/re/ENGINE_REFERENCE.md`
  - system DLLs: their exports
- Each thread's report ranks the samples where it ran. Its wait calls count as waiting; other system calls
  (`VirtualQuery`, say) count as work.
- A flame graph per game: `<game>-stacks.speedscope.json` (open at speedscope.app).
- Under Wine an unwind can fault on a suspended thread; `CrashHandler::Backtrace` then stops instead of crashing.

`perf` and `sample` need a profiler-enabled harness. A player build can still produce a
[bug report](../../Code/plugin/Play/Reports.cpp) with a snapshot and message trail.

**Open:** `profile` on the Linux duo (Proton, netns `coop2`): the capture runs in the namespace through
`as_instance_user`, and the Tracy tools are built from source there (any worktree, no D-Bus, since 2026-11-18). The
capture still records nothing there ("no Tracy capture ()", 2026-11-18); the plugin's readouts and `--stacks` work.

The first finding is in [breadcrumbs-cost](../re/systems/breadcrumbs-cost.md).
A [reply](../re/systems/harness-cost.md) is built and written in the game's frame. Include polling and
reply sizes when investigating frame costs.

## Python ownership

`coop_test.py` is the CLI entry point. `Session` owns two explicit `Game` handles, fixture and failure state, and
the registry. Each `Game` owns its prefix, control directory, display and persistent RPC connections. No function
changes a module-global current instance. Low-level runtime functions receive their game explicitly; domain actions
resolve host/guest names through the session. Diagnostic scripts use `Game` handles too.

| Package area | Responsibility |
|---|---|
| `game.py`, `runtime.py` | Paths, connections, processes, deployment, display and status |
| `session.py`, `fixtures.py`, `objects.py` | Session ownership, baselines, cleanup, trace objects |
| `actions/`, `observations.py` | Input, console, actor lookup, sampling and state-based waits |
| `checks/`, `comparisons.py` | Pure comparisons of supplied actor/world snapshots |
| `registry.py`, `registrations.py`, `suite.py`, `runner.py`, `reporting.py`, `commands.py` | Selection, repetitions, phases, evidence and CLI commands |
| `scenarios/` | Gameplay stories, required fixtures and associated tests |

Pass the `Session` into flows. Drive player actions through the existing input dispatch and wait for state, including
animation completion. A console setup command is not a substitute for the player action under test. When adding
checks, assert an expected result and synchronized state: two games doing nothing must not count as success.
Keep fixture APIs out of production and use verified engine facts.

The gate runs `scripts/test_*.py` with `PYTHONPATH=scripts` and discovers `test*.py` under
`scripts/coop_harness/` with `-t scripts`. The default 1.7.104 pass excludes
`test_skyrim_runtime.py` because it switches runtimes. For a focused harness check use
`python3 -m unittest discover -s scripts/coop_harness -t scripts -p 'test_lock_orders.py'`.
The gate also runs `ruff check scripts`, `check_scenarios.py` and `coop_test.py affected --check`.

## In-process game flows

Build the production games with the [fake ports](../../Code/tests/fake/) needed for the case.
A fake supplies observations and native results, including reentry, refusal, partial work,
stale handles and late callbacks. Drive the action through the production entry point.
Check the expected outcome on the owner and the other games. Agreement alone can hide a no-op.

- [Party](../../Code/tests/fake/Party.h) connects two `Game` instances. `Step()` delivers the
  guest's outgoing bytes to `host.Bind(ben)`, updates the host, delivers its replies to
  `guest.Bind(ana)`, updates the guest and calls both `BetweenFrames()` methods. `Settle()`
  runs five steps. Use `Receive()` and `Send()` separately to exercise crossing packets.
- [TransportGames](../../Code/tests/fake/TransportGames.h) connects `NetworkGame` and
  `PlaySession` over real loopback ENet with port-to-account mappings. The
  [Steam tunnel cases](../../Code/tests/games/steam_transport_flows.cpp) exercise ENet over
  `FakeSteam`. Neither establishes real Steam relay or lobby behavior.
- Keep sequential checkpoints in one lifecycle. Catch2 `SECTION`/`WHEN`/`THEN` rebuild the
  fixture per branch. Use them when fresh state matters.

### Test time

Pass explicit ticks to `Game::UpdateAt` for time-sensitive cases. `Game::Update` reuses the
current tick. [PairGames](../../Code/tests/fake/PairGames.h) and
[BodyGames](../../Code/tests/fake/BodyGames.h) drive their own clocks. `TransportGames::Step`
advances its time by one millisecond and can offset the guest. Its `Until` checks a predicate
for up to 1,000 steps. Never use `sleep` or `steady_clock::now()` to drive gameplay time.
Bound waits for real socket I/O separately.

The 2026-12-04 suite used a shared test clock and an in-memory line to avoid machine-load
dependencies. The current fixtures no longer consume `COOP_NET`. [`net_check.sh`](../../scripts/net_check.sh)
still sets it, so a pass cannot establish delay, jitter or loss coverage. Reserve network stress
work for specific needs and never run it routinely as an audit.

## Sanitizers and fuzzing

`COOP_SANITIZE=1 scripts/xmake-linux.sh` builds the native tests with ASan and UBSan in their own config and build dir
(`build/sanitize`), plus `FuzzMessages`, libFuzzer on both message factories. `scripts/check.sh` runs the tests this
way on Linux: any report fails the gate (`docs/design/lint.md`). The fuzzer runs by hand; a report it finds is fixed
or goes in `docs/bugs.md`. The tests link no allocator override (rpmalloc is the plugin's only).

To keep the suites short, this build optimizes our sync, encoding and network code lightly (`-O1`) and records lines but
no variables. Step through a case in the ordinary build (`scripts/xmake-linux.sh` without `COOP_SANITIZE`).

```bash
COOP_SANITIZE=1 scripts/xmake-linux.sh f
COOP_SANITIZE=1 scripts/xmake-linux.sh build -j8 FuzzMessages
mkdir -p build/sanitize/fuzz/corpus && build/sanitize/linux/x86_64/debug/FuzzMessages build/sanitize/fuzz/corpus \
    -max_total_time=600 -timeout=5 -rss_limit_mb=2048 -artifact_prefix=build/sanitize/fuzz/
```

## Soak

```bash
python3 scripts/coop_test.py soak --rounds 2 --tag inventory --seed 42 --dry-run
```

A real soak launches a fresh duo each round, shuffles the selected flows and preserves its reports under
`build/coop-test/soak/`. Full release acceptance requires an explicit run and a duo reservation.
