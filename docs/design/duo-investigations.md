# Duo investigations and recordings

Historical notes from the original harness. Follow the [Duo Scenario Authoring Guide](duo-tests.md) for new work.

Three scenarios use the existing runner and record both views. A [ride](#watched-ride)
checks motion, [shopping](#a-purchase-with-both-shops-open) checks two live menus, and
[a paired animation](#one-paired-animation-through-the-next-inputs) checks events in order.
See [testing](testing.md) for the commands. The results below include failures and gaps.

## Latest watched runs on Steam 1.7.104

Each run folder under `build/coop-test/runs/` contains a half-speed
`comparison.mp4` with the host on the left, an input timeline in
`comparison.txt` and separate visual notes. The road, bank and shop runs
share one DLL (SHA-256 prefix `90f04bc22442ea9`). The pair used the earlier
`9d554ce68` build. These individual checks do not qualify a scenario for
the shuffled gate.

| Scenario | Passing recording | What to watch |
| --- | --- | --- |
| `native-mounts` | `20261214-060231-review` | Both driver changes. Start at 57.6 s for the guest getting off with the host aboard. |
| `native-mounts-bank` | `20261214-055606-review` | The rock and the descent. Branches hide the rock, so compare the two tracks in W1. |
| `native-barter` | `20261214-055756-review` | Four purchases from 22.46 s. Compare the two prices and both tills. |
| `native-pairs` | `20261214-041209-review` | The guest finishes the pair, walks away and sheathes on the host's screen. |

The local road archive also contains `duo-review.mp4`. Its ten chapters
start with four before-and-after shots, then show excerpts from both
screens of each run. `duo-review.txt` identifies the sources and cuts.

## What a scenario should answer

Keep the existing runner, Skyrim probes and recorded scenarios. Rewrite the hand-written tests one
feature at a time. Start with one question a player can answer by watching the other screen.

**When the guest gets off, does the host see the whole dismount?**

A test needs to show which action happened, what each player saw during it and how the two games
ended up. Use an ordinary before/after check for a purchase. Record the intervening frames for
a dismount. Keep ordering, conflicts and exhaustive variations in [GameTests](testing.md#in-process-game-flows).
Spend live time on behavior Skyrim alone can establish.

## Watched ride

The Riverwood run `20261213-164040-duo` on `6e1dd1290` **failed**. Both drivers had
`HorseExit` in the clip list on both games. Watch the driver’s body as well as the clip.

| Exit | What the recordings show |
| --- | --- |
| M3 · Guest leaves first | The host kept steering. Neither view crossed the jump limit. The passenger had no named exit clip. |
| M4 · Host leaves alone | Inconclusive on the guest. A tree obscured the camera and Skyrim stopped drawing the driver at +1.035 s. The later steps came from a hidden skeleton. |
| M7 · Guest leaves with the host aboard | On the host, both riders rose 76 units together and dropped back. The guest then stayed above the saddle on the host while stepping down on the guest. At 2.2 seconds the driver’s pelvis was 197 units above the horse’s starting position on the host and 61 on the guest. |

At the M7 deadline both riders stood. The host horse was still paired, the guest had no
horse playback record, and the host rider’s positions differed by 11.3 units against a
limit of 10. These are separate from the earlier jumps. A clip name alone cannot explain
the body motion. The passenger and driver have different exit paths.

The live summary kept the worst step per track. Replaying the same frames at `0eca27d9f`
kept each step over the limit, exposing the initial lift as well as the larger correction.
The subsequent visibility check uses the same frame's `flags_3d` and reports hidden steps
separately. In M7 the copy was above the owner's peak for 2.266 seconds, with a median
excess of 61 units. On one frame its 3D was 1,003 units from its reference.

The full recording `20261214-003743-review` on `9416626e2` also **failed**. The driver's
game showed `HorseEnter` in M1 and M5. Both watching games missed the clip and their
drivers dropped 71 units into the saddle. M4 and M7 showed the driver above the owner
for 2.21 and 2.27 seconds. See the [frame measurements](../re/systems/player-mount.md#the-local-players-camera-during-a-ride-17104-2026-12-14)
for the camera change and the horse's separate lift. The sign in M5 obscured the rider
in the movie.

In `20261214-015843-review` both games played both driver climbs and the first
driver exit. The guest saw the host climb and step down. Trees still hid much of
the passenger exit and the guest's climb. The second drive never settled on the
riverbank, so the last exit went untested. A [disconnected control](../re/systems/player-mount.md#stopping-on-the-bank-outside-riverwood-17104-2026-12-14)
reproduced the bounce. The ride now spawns the horse facing along the road (80°).
Keep both W holds, the travel distance, the stop window and the limits unchanged.

On the road, `20261214-022211-review` on `b84daa89d` reached all seven transitions.
Both driver climbs and both driver exits played. M3 **failed**. The [passenger's
copy](../re/systems/player-mount.md#a-passenger-landing-inside-the-horse-17104-2026-12-14)
landed against the horse, which moved 87.8 units. M7 was **inconclusive**. The cameras
lost sight of the other rider after standing. The recording ended just 0.14 seconds
after the last capsule recovered. It predates the per-frame camera record. Replaying
M7 also found a smaller shove. On the guest's game the horse moved 7.8 units sideways
one frame after the host copy resumed collision. That fails the sideways check below.

The next road ride, `20261214-030655-review` on `b38096d0c`, recorded a **live
failure**. The collision check passed when replayed with both capsule filters
from the same frame. At +2.657 s in M7 the guest saw the host copy's collision
come on while the horse's was off. At +2.673 s the copy's went off again, before
the horse's returned at +2.711 s. The earlier check read the copy alone. The
original result and history stay as recorded. Replay of `20261214-011322-review`
still catches two solid capsules over the saddle and the 44.4-unit drop.

Both driver climbs and exits played in the road recording. The guest's copy slid
down beside the horse in M3. From behind, the two characters overlap and the
horse obscures part of the slide. The host's horse moved less than 0.1 units
sideways. The guest copy's gap from the horse went from 24.3 to 239.5 with D,
crossing the combined 49.8-unit radius. The pass-through flag changed from true
to false. In M7 the horse moved about 0.1 units on each game. The rear view lost
the other rider as each camera returned to first person after standing.

Watching the half-speed recording at 63.3 s exposed a separate M7 **failure**.
The passenger stood up on the saddle before dropping. The pelvis rose 60.1 units
on the host at +2.846 s and 58.4 on the guest at +3.019 s. Both rose gradually
along the same path, so the step and owner comparisons passed. The seat check
below catches both, and the same rise in `20261214-022211-review`. Neither M3
shows a rise above 0.2 units. The cameras hid part of the landing.

In `20261214-050228-review` on `da2c5a0db` the host stayed in the riding pose
until the fall. M7 **still failed**. The entire passenger rose 17.4 units on
both screens, including 4.7 while seated. The guest's camera lost sight of the
host at +3.169 s and the horse obscured the landing even after the guest
turned. The [release frame](../re/systems/player-mount.md#the-first-step-after-the-driver-gets-off-17104-2026-12-14)
shows a kick on the host before the driver's exit ended there. Keep the horse
filter, controller flag and first two vertical speeds together in the notes.
M1 through M6 passed. The sign crossed the view of M4 and M5 and the host
camera was still descending when aimed for M5.

After waiting for the horse's collision, `20261214-055344-review` on
`c634ea537` was **inconclusive**. The passenger rose 5.0 units while seated,
then fell. The guest lost sight of the passenger after a 36.9-unit drop. The
next sample reached 42.6, already hidden. Walking clear of the horse's
collision radius still left the host behind its tail in the movie.

On the same DLL with the camera change in `ce4881bf3`, `20261214-060231-review`
**passed M1 through M7**. Both drivers climbed and stepped down. Both
passenger entries were instant. M3 and M7 were slides without a passenger
exit clip. In M7 the passenger's highest point was 4.9 units above the seat
on each game, before release. The drawn pelvis dropped at least 40 units at
+2.985 s on the host and +3.146 s on the guest. The horse moved at most 0.1
units at the recorded precision. The guest saw the host's distance from the
horse grow from 26.0 to 223.8 units, with normal collision restored.

The horse obscures part of the slide even when Skyrim draws the passenger.
At 69.5 s in the movie the host is visible beyond the tail. Compare the
earlier recordings with this run in `ride-before-after.mp4`. Both sides use
the frame nearest each E press. The first three shots use different horse headings.
The final shot starts at 19.27 s and compares the passenger on the same road.

## Record a whole ride

Linux off-screen launches use `xdpyinfo` (in `x11-utils` on Debian and Ubuntu) to check that
the X server responds before starting Steam. Recording also needs FFmpeg with X11 capture.
On a freshly loaded Riverwood duo, run `scripts/coop_test.py scenario native-mounts --review`.
The runner prints the review directory. Keep the duo only for the live test. Inspect the
files after shutdown. Each movie is limited to 1 GiB. An incomplete recording fails review.

- `host.mp4` and `guest.mp4` cover the scenario from setup through the last wait.
  `review.json` gives the first video frames in wall-clock seconds, the input requests
  and checkpoints in microseconds, control counts and any failure. Subtract each movie's
  start from the event time in seconds to find that moment on the two screens.
- Each transition has its own folder. Check `trace.json` for graph events, `entry.json`
  or `exit.json` for identities and body samples, and `findings.json` for the
  [motion checks](../../scripts/coop_harness/checks/riders.py). Times in findings are
  relative to the request to press E. A 30 fps movie can miss a single game frame.
- W1 and W2 keep both riders' body samples in `riders.json`. On the riverbank they keep
  the horse's in `drive.json` and the ground under each horse in the two terrain files.
- M1 and M5 are normal driver climbs. M2 and M6 are instant passenger seats under
  [mounts R2](../requirements/features/mounts.md). Check the copy on the other screen.
  M3, M4 and M7 exercise the three exits above. The last observations on a wait failure
  go to `last.json`. A timeout can occur after an earlier motion failure.

## The riverbank

Run `native-mounts-bank` by name on a fresh Riverwood pair. Face 58.73° and
keep the same two W holds, passenger exit, sidestep and driver swap. End at
the second stop. Use the road case for the paired exit. Both drives keep
`drive.json` and `findings.json` even without video.

- A horse can climb a rock in one frame. A large height step on the other
  screen needs a corresponding step on the driver within 0.15 seconds. Use
  the same 40-unit tolerance as the rider check. Count consecutive large steps
  in the same direction as one climb. Match each climb once in order.
- Compare the entire drive. At each frame, take the driver's height range
  from 0.15 seconds before to 0.15 seconds after. Allow the usual 10 units
  outside it for the reference and 12 for the drawn root. Wait for the normal
  horizontal distances and 0.3 seconds at rest in X and Y. The two games can
  bob out of phase on the slope.

On replay of `20261214-015843-review`, W1 caught an extra 106.0-unit drop and
111.5-unit climb on the guest while the host climbed once. The copy then
floated 44.2 units above the driver's range. In W2 the guest driver varied
by 21.9 units vertically at fixed X and Y. The copy stayed within 7.3 units
of the range over the drive. Both drives in the road recordings
`20261214-022211-review` and `20261214-030655-review` stayed within one unit.

The first live run of the separate case, `20261214-031321-review` on
`40732d315`, **failed W1**. At +3.607 s the guest's horse was 10.6 units
outside the driver's range. That exceeds the reference limit of 10 and is
inside the drawn limit of 12. The extra bounce from the previous recording
did not recur. W2 stayed within 8.7 units. The M3 passenger copy landed
17.9 units from the horse and walked clear to 160.6 units. The horse moved
1.2 units sideways on the host and 1.9 on the guest. Branches hide part of
the ride and the driver swap in the movies.

In `20261214-050732-review` on `da2c5a0db`, W1 **failed** on an extra
97.8-unit drop and 94.3-unit climb. The two games stayed within 5.1 units
of each other's height range in W1 and 3.0 in W2. The trace shows the
[first climb on the guest](../re/systems/player-mount.md#climbing-the-rock-twice-17104-2026-12-14)
63 ms before the host climbed. Branches conceal that part of the ride.

`20261214-055606-review` on `c634ea537` **passed**. Each horse climbed once.
The largest differences outside the driver's range were 4.8 units in W1
and 3.3 in W2. After the climb the guest's drawn root dipped 39.2 units
below its reference at +3.061 s and 26.6 at +3.281 s. Both recovered on
the next frame. Branches hide the first dip. The movie cannot resolve
every game frame. Neither log shows a capsule reset for an early climb,
so this run leaves that path open.

## Fresh-world results

`duo --load-only --keep-running` records the launch options, both processes, revision,
installed DLL hashes, and pre-existing crash logs in `boot.json`. The revision identifies
the checkout. Use the hashes to compare actual deployments. The
[fresh-world runner](../../scripts/coop_harness/loaded.py) checks the launch mode, cell,
processes and deployed DLLs before the action. A wrong cell or a recorder that cannot
start leaves the pair available. Once a scenario starts, use a new pair for the next
one. Only a placed pickup can follow another placed pickup on the same games, using
a fresh reference in the chosen cell.

Open the path printed as `Evidence`. Start with `result.json` and its [verdict](#which-tests-actually-run).
The control totals separate keyboard and mouse requests from RPC inputs and staging.
The final socket readings are in `final.json`. The copied status files can lag those
readings. On failure, check `at-failure.json` for the first problem before later checks
or cleanup. Its `machine` block is the computer's memory at that moment (`/proc/pressure/memory`,
available memory, swap in use): read it beside a game that stopped answering. No verdict
uses it. The folder also holds the launch record when available, game logs, crash
reports, available traces and optional [recordings](#record-a-whole-ride). The original
launch folder is named in `boot.json`. A manual launch without that file cannot establish
which revision ran or which crashes predated startup.

Fresh runs append the same row to history. Use `commit` to find the revision.
They have no baseline to restore and never advance the shuffled gate streak.
The final status must come from a live request. If the game is busy the harness
waits for an answer without repeating the action. After an intentional quit it checks
the surviving game and collects the logs of both games, including shutdown.

## Before the pilot

In `20261213-160728-duo`, each player drove the other at least 300 units in Riverwood. The guest
pressed E to end the second ride with the host aboard. The final check timed out. A viewer also
reported a remote rider appearing above the horse. We do not know which exit showed the pop.

Here is the report we should have received, reconstructed from the last saved observations.

```text
FAIL   native-mounts / guest drives / driver gets off with a passenger
23.4s  Guest pressed E
38.6s  Timed out after 15 seconds
       Horse still paired on host. Expected false on both. Host true, guest false
       Guest horse playback unavailable. Expected graph and a positive tick. Graph absent, tick 0
       Both players standing. Owner to copy distance in game units, host 0.39, guest 0.18
       Playback advancing after release    not reached
       Rider exit clip and visible jump    not measured
```

The check at `5613e0b84` stopped at the first false condition. Replaying the last sample
offline and clearing only the host's `paired` flag makes
`agree` pass. `free_horse` still fails on guest playback. These are observations at the deadline.
They do not establish why the horse was paired or what the rider looked like. A playback tick of
zero can mean there was no matching [playback record](../../Code/harness/TestHarness/Play/MountStatus.cpp).

## One way to write a scenario

Keep `run(ctx)` as the entry point for the [registry](../../scripts/coop_harness/registry.py), CLI
and [MCP recordings](repro-mcp.md). Give the story a small feature-specific set of operations.
Keep the order and the expected outcomes visible. The
[road ride](../../scripts/coop_harness/scenarios/mounts/native_mounts.py) reads like this.

```python
def run(ctx):
    with checked_ride(ctx, spawn(ctx, ROAD_HEADING)) as ride:
        stopped = both_drives(ride)
        driver_gets_off(ride, "guest", stopped)
        clear = walk_clear(ride, "host")
        look_at_host(ctx, clear["guest"])
        ride.landed("both players standing clear with normal collision", ("host", "guest"),
                    lambda rows: release_problems(rows, clear) + contact_problems(rows, "host", clear=True))


def both_drives(ride):
    ride.until("both games see a free horse", seat_problems)
    host = board_driver(ride, "host")
    stopped = ride_together(ride, "host", "guest", host)
    passenger_gets_off(ride, stopped)
    alone = ride.last
    clear = walk_clear(ride, "guest")
    ride.check_link(alone, clear, "1")
    driver_gets_off(ride, "host", stopped)

    guest = board_driver(ride, "guest")
    return ride_together(ride, "guest", "host", guest)
```

`board` stages the approach, checks the actual Ride prompt on the intended horse, then presses E
once. A missing prompt with the right horse targeted is a gameplay finding. A blocked placement
preventing the approach is a fixture problem. Keep the press and its observed outcome separate.
The passenger-only exit uses the same recording around E and checks the original driver's
identity, slot and steering. Keep the adopted solo seat in `native-mounted-join` as a distinct setup.

### Where the code goes

| Home under [coop_harness](../../scripts/coop_harness/) | Owns |
| --- | --- |
| `scenarios/mounts/native_mounts.py` | Story first. Local setup, action and read functions below it. A small `Ride` binds the horse and the needed controls. |
| [mount_trace.py](../../scripts/coop_harness/actions/mount_trace.py) | Start and drain both games' traces, then save the evidence even if the action failed. |
| [riders.py](../../scripts/coop_harness/checks/riders.py) | Compare motion, clip, camera and contact observations across a transition. |
| `checks/mounts.py` | Plain values and pure functions over them. No game, session, RPC, waits, logging or time reads. |
| [test_native_mounts.py](../../scripts/coop_harness/test_native_mounts.py) | Offline cases and small samples of captured evidence. Keep the existing tests discoverable. |
| Existing runner, controls and trace code | Deadlines, evidence, input cleanup, reporting and ownership of the two games. |

Leave short recordings alone. Share a function when a second feature needs it. For example,
carry and mounts now share [key](../../scripts/coop_harness/actions/input.py).
Keep new verbs off `Session` and out of the generic `expect` switch.
If moving the Python tests later, move them together to a `tests/` package and verify discovery.

Keep `ctx` at the edge. The feature reads each command once per sample, validates the fields it
needs, and returns small named values. Test those values directly. No scenario gets to set a
gameplay answer through its fixture. Keep native recording behind the existing
[harness boundary](testing.md#harness-observers).

## State checks

**A state check returns the differences.** Use the same function while waiting and when explaining
the failure. For example, one part of `released` follows. Both horse observations come from the
same polling round. The two games can be a few frames apart.

```python
def horse_release_problems(pair):
    host, guest = pair.host.horse, pair.guest.horse
    problems = []
    if host.paired or guest.paired:
        problems.append(f"Expected an unpaired horse. Host {host.paired}, guest {guest.paired}")
    if not guest.graph or guest.played <= 0:
        problems.append(f"Expected guest playback. Graph {guest.graph}, tick {guest.played}")
    return problems


def released(pair):
    return (standing_problems(pair) + seat_cleanup_problems(pair)
            + horse_release_problems(pair) + position_problems(pair))
```

- `until` reads once per poll, evaluates all applicable checks and returns the observation when
  the list is empty. Reuse [wait_for](../../scripts/coop_harness/runtime.py) with one monotonic
  deadline. Save the final differences alongside the exact rows that produced them. Wait for
  evidence of the effect. Never reissue the action, sleep to assume success or read again just
  for the error message.
- Allow a change to settle. Keep violations that cannot be undone, such as losing the driver
  while moving, even if a later frame looks good. Stop if an unexpected world or actor replacement
  invalidates the test. For an intentional reload, require the new world and resolve its actors anew.
- Reject malformed or missing required fields before comparing. An absent optional graph
  with `played=0` is a valid negative reading. Preserve the camera, slot, controller and reader
  checks. Report native cleanup separately from visible motion.

### A purchase with both shops open

Run [native-barter](../../scripts/coop_harness/scenarios/items/native_barter.py) on a fresh
`WhiterunBelethorsGeneralGoods` pair. Place the players, add spending money and four
sweet rolls, raise the host's Speech and open both shops by script. Keep the shops
open for four purchases in order, guest, guest, host, guest. The scenario selects
the named card in Food, reads the offered price and presses Buy once. An optional
quantity prompt gets one confirmation. A missing observation can repeat only the read.

The [checks](../../scripts/coop_harness/checks/barter.py) compare both open menus with
the actual purses, the host's record of the guest, Belethor and his vendor chest.
The harness reads the active faction without recalculating it, restocking the chest
or borrowing the menu list. Check one roll moved at the customer's price, the other
player unchanged and both tills current after every press. [The chest receives payment](../re/systems/rewrite-commerce.md)
when present. Require a lower price on the higher-Speech player.

Inspect `purchases.json` for each before and after reading, differences, price,
quantity prompt and gold paid. Keep partial receipts on failure. An unexpectedly
closed menu fails. A deadline with no complete reading is inconclusive. Report
cleanup errors separately even when the purchase already failed.

On `3e9f98203` the fresh run `20261214-033326-review` **passed**. The guest paid
6 twice, the host paid 4, then the guest paid 6. Both recordings show Belethor's
till advancing from 762 to 768, 774, 778 and 784. The last roll disappears and
both cards switch to tomatoes before the menus close. The two players finish
with 636 and 622 gold respectively (host, guest). The receipts show all 22 gold
in the vendor chest, with the original 12 still on Belethor. No quantity prompt
appeared. The scripted opening leaves the route through dialogue untested.

The four checks spanned 0.11 to 0.20 seconds each from the start of
post-confirmation observation to the next checkpoint. Allow two seconds
for that refresh. Setup keeps its separate deadline. Each reading now records
elapsed `seconds`. The receipt also records `press_to_agreement_s` starting at
the Buy tap, including the frame and any prompt. A late answer cannot overwrite
an earlier reading. If the deadline ends in a gap, report an inconclusive result
and keep both the gap and the earlier differences.

In `20261214-055756-review` on `c634ea537` all four presses **passed**.
Both shops and purses agreed 0.251–0.264 seconds after the presses.
Post-confirmation reads took 0.114–0.138 seconds. Both tills went from
755 to 761, 767, 771 and 777. On the second press the host's till updated
slightly ahead of the guest's. The chest went from 750 to 772 while Belethor kept
5. Both menus closed. Neither recording exercised a quantity prompt.

### One paired animation through the next inputs

On a fresh `QASmoke` pair, [native-pairs](../../scripts/coop_harness/scenarios/combat/native_pairs.py)
checks the actors are eligible, arms both listeners and makes one mouse press.
Look at `pair.json`. The `steps` are the last readings at arming, entry, contact,
death, recovery, walking and the final action. Use `differences` for the same step.
An unanswered read leaves the last complete pair intact. Check `gaps` for the
last incomplete round. Only reads repeat. An explicit actor change fails at once.
Each read waits up to 0.5 seconds for its reply. A timeout ending on a missing
reply is inconclusive, even when an earlier poll showed a step still in progress.
The gait reading belongs to the copy on the host. The walk needs both local
displacement and new playback on the same model and graph.

A refused arm or a press with no observable response is inconclusive. Check
`response` for the first independent sign of the input. A death without the
paired animation or a start seen by just one game fails. If a listener loses
an actor, preserve the native reason. Once both games have recovered, require
the controls, camera, body and pair state to stay recovered on every subsequent
reading, even while waiting for the next action to finish. The native listeners
and gait counters keep running through the 0.6-second walk. Python reads controls
again after key-up. A brief control change inside the hold could go unseen.

The [native listeners](../../Code/harness/TestHarness/Play/PairStatus.cpp) save
the first event times and cumulative counts on the two games' common clock.
Compare the actors' lives, action and idle across games. Compare the local form,
registration, model, graph and native pair instance only within their own game.
Check job and award totals against the armed reading. The guest's `KillActor`
must fall inside its clip and precede both dying events. The host can finish
playback without a local `KillActor`. Each game must record one dying and one
final death. A second event fails even during the next inputs.

Allow final death after the animation exits. In `20261213-041935-duo` the host
recorded it 2.06 seconds after exit. The older log preserves the counts and
times but lacks the final actor readings needed to repeat all the
[checks](../../scripts/coop_harness/checks/pairs.py). In `20261212-210141-duo`
the guest's final count was zero. Replaying the checks still catches it.

In `20261214-041024-review` a bad population lookup stopped setup before the swing.
The run was **inconclusive**. An offline test now goes through that lookup.
In `20261214-041209-review` on `9d554ce68` the scenario **passed**. Host playback
started 120 ms after the guest. The host clip reached `KillActor` 64 ms before
the guest's. Both dying events waited until the guest's blow.
Each game recorded one death, the host's 2.03 s
after its exit. The guest received one reward. Both games ended with the body
in the same position. The host saw the guest walk back and sheathe. The guest's
first-person camera was against the wolf during the swing and hid part of it.

## Transition checks

A wait bounds a recording. It cannot reconstruct a missed frame. For a dismount, `watch_exit`
has three jobs.

1. **Before input**, verify the same ride on both games and a clear target. Map each player
   and the horse to that game's forms and lifetimes. Capture a seated sample on both sides before
   sending E. Record the driver, exit type, current world and per-game handles.
2. **Through the exit**, keep recording in Skyrim while Python waits for the landing and resumed
   playback. Mark the press, then the first unseated frame for each rider on each game.
   Keep local frame order. Allow the host and guest to finish at different times.
3. **Even on timeout**, drain and close the recordings on both games, retain the raw samples and run the
   transition checks over the captured portion. Keep the original failure, any observed jump,
   and any gaps. Unwind partial starts and release held inputs on exceptions. A failed cleanup
   must never replace the first failure.

Reuse [film_riders](../../scripts/coop_harness/actions/native_mounts.py) from the
[earlier ride](../../scripts/coop_harness/scenarios/mounts/native_mounts.py). Extract their
measurements into pure functions. Route animation reads through the shared
[AnimTrace](../../scripts/coop_harness/objects.py) so an MCP recording still gets its entries.
[Body trace](../../Code/harness/TestHarness/Play/BodyTrace.cpp) drains on read too. Give it one
owner per game. For a short exit collect once at the end. Check overflow and dropped samples.
Longer captures may need to drain during the wait because tracked bodies share a 32,768-part limit.

### What the ride checks measure

**Jump.** Follow the rider's pelvis. The root can snap while the visible pose stays smooth.
Keep the existing dismount check for a 3D step above `max(40, 1500 × seconds)` game units on
either game. Report rider, screen, elapsed time, distance, vertical change and limit. Never
apply the instant passenger boarding exception to an exit.

**Passenger height.** On each screen separately, compare the highest visible
pelvis after E with the last visible seat before E. Require less than 10 units
of rise, the same allowance as a stopped horse's total movement. A half rise
of 35 would pass the step check. The latest voluntary exits on the road and
bank rose at most 0.3. Missing the seat or losing sight of the passenger before
a 40-unit drop leaves the measurement incomplete. A driver swings a leg over
the saddle and has a different path.

In M7, turn the guest toward the horse once the driver is standing,
grounded, out of the pair and clear of the mount camera and interaction.
Use the driver's position for yaw. The camera is still returning from
behind the horse. After both land, aim at the former passenger without
moving either player. Require a drawn final pose, with the pelvis at least 40
units above the root. The road passengers measured 0 while seated and 68–74
standing. A hidden final pose is inconclusive even if the actor and graph
checks pass. The passenger approaches in first person. Require that view again
within one second of sit state 0 and through the end. M3 and M7 took
0.52–0.55 s on the road.

**Landing.** A passenger can fall for half a second after the graph shows standing.
Keep the exit open until each departing owner is on the ground and the seat, collision
and release checks hold for 0.3 seconds, the same window used for stopping. The road
shove began on the first physics step and peaked within 0.2 seconds. Check every
sample of the stationary horse, even if it moves back. Allow less than 5 units
sideways and less than 10 in 3D. Measure M3 from E and M7 from the passenger's
first standing sample, after the driver's exit clip begins. The horse can bob
vertically at the start of that clip. On landing, only the passenger's copy
may pass through the horse, and only while their footprints overlap. In M3 the
guest then walks clear with D. Check that the horse stays put and normal collision
returns. Keep the observations on both games in `walk-clear.json`.
In M7, after the landing and look back, the host holds S for 1.5 s. Require
both the host and its copy to clear the horse and regain ordinary collision.
The free horse can wander, so check that the host also left the landing spot.
Save `walk-clear-both.json` and turn the guest to watch the host on foot.
Both walk files keep the horse positions on both games. For the 3D distances
see `20261214-060215-duo/native-mounts.log`. All four rounded to 0.0 units.

In the two road recordings the passenger copy's collision returned for
one update over the saddle, sometimes still marked seated and sometimes
already standing. Compare both filters in the same frame regardless of sit
state. Report one solid sample and fail on two consecutive solid samples.
Check every displacement, including that first frame.

At the road sign, request a view 25 degrees behind the usual left flank.
Skyrim can choose the next clear bearing. In the last ride it chose 345°
instead of 325° on both games. Aim once the camera settles after placement.
This changes only the observer. M3 and M4 each have a spectator. In M7 both
players get off. Each copy must be drawn through standing.
Only after standing, if the camera is returning to the player
or in first person and finishes in first person, measure each hidden step by
actor position and require the copy to end within 10 units of its owner.
Flag the camera change in the notes.
A hidden pelvis cannot establish how the character looked. Verify the passenger's
visible drop in M3. A missing camera reading leaves the hidden transition inconclusive.

**Boarding.** In M1 and M5 Skyrim moved the driver to the climbing mark by 193.5 and
74.8 units. Only recognize a horizontal move on the owner's game through the first
50 ms of sit state 2, using the existing 220-unit boarding bound. Each game may make
that move once. Both roots must match the owner's start and end within the 12-unit
approach tolerance. Check the pelvis for any extra vertical jump above the terrain
change. The 71-unit drop at the end still fails. A driver needs a climb on each game.

**Wrong height or distance.** Several small steps can carry the copy above the saddle. For this
stationary horse, use its position at the start of the exit on each game as the origin. Measure
pelvis height and horizontal distance from that origin separately. Compare the copy with the
range the owner actually covered, allowing each game to play the exit at its own time.

Validate continuity and rider identity before comparing. Apply the visibility rules above.
A hidden frame breaks a continuous rise. Exclude impossible upward steps from the owner's reference
until the rider returns to a plausible height. In M7 the owner's spike lasted two frames.

Fail an exit if the copy stays above that peak for at least 0.2 seconds and the median
excess exceeds the 40-unit step floor. The two driver floats exceeded 61 units. The M3
passenger briefly rose 20 units above the owner, with a separate 41.5-unit downward step
that still fails. Keep boarding range and horizontal drift diagnostic. A shared defect can
fool the owner comparison, so keep the independent jump check.

**Playback.** A driver needs a seat, a horse exit and a standing pose
on owner and copy. Accept `HorseExit` or `pa_HorseExit`. A clip for getting
out of furniture also contains “exit” and cannot prove a dismount.
[Graph trace](../../Code/harness/TestHarness/Play/GraphTrace.cpp) records clip changes.
An accepted event cannot prove that a player saw the full clip. Keep visibly truncated exits
on the human checklist until we can measure them. Separately require the horse's slot clear
on each game, no lingering pair or readers, control and camera restored, the horse at its stop
and two increasing playback ticks on the same guest graph. The return ride also proves remounting.

Separate voluntary passenger exit, driver exit alone and driver exit with a passenger. The last
scenario expects today's passenger to get off too. [Mounts R3](../requirements/features/mounts.md)
requires no takeover and a free horse, and allows a passenger to stay seated. Keep that distinction
in the report. Instant boarding, adoption on join and forced cleanup have different animation rules.

An overflow or a gap across the exit leaves that measurement unverified. An obscured camera
prevents a visual judgment. Never infer a skipped animation from an empty trace.

## Watching together

`scenario NAME --review` keeps the live view and records both games. The
ride prints short cues before each action and marks the section in the trace.

```text
M3  Guest gets off first     Watch the host screen. The host should keep steering.
M4  Host gets off alone      Watch the guest screen. Follow the host down to the ground.
M7  Guest ends both seats    Watch both screens. Do both riders come down smoothly?
```

Use the same keys, timing and checks in both modes. Never pause a transition.
[Release the duo](testing.md#the-duo-lock) before reviewing the saved clip.

Run the [offline viewer](../../scripts/coop_review.py) on the directory printed
as `Review`. It works without a running Skyrim or a reserved pair.

```sh
python3 scripts/coop_review.py "$run" --movie
python3 scripts/coop_review.py "$run" --timeline
python3 scripts/coop_review.py "$run" --note "M4 / guest view / sign obscures the host's landing"
```

`comparison.mp4` plays the common part at half speed, host left and guest right.
The viewer aligns the nearest frames at the later start. For the road's 3.75 ms
start difference, a time seek dropped an entire 33 ms frame from the guest.
Both first frames now stay in the film. Use the native traces for one-frame
questions. An absent or incomplete recording prevents a comparison.

`comparison.txt` gives the revision when available, automatic verdict, review
notes and film times. A `[wait]` mark is the start of a wait. Input times mark
the request. The index distinguishes display keys, mouse buttons and plugin
taps by scan code. Older recordings omit plugin taps and timestamp mouse events
on return. Look for the effect in the movie and measurements.

Use `--flag` instead of `--note` for a suspected problem. Include the section and
screen. Both append to `visual.txt`. Running the command with just the directory
shows the notes alongside the automatic result. No notes means unreviewed.
A later note cannot clear a flag or change a verdict. When a movie contradicts
a pass, identify the observation that missed it and add a check.

## Which tests actually run?

With the riverbank case the registry lists 365 scenarios after expanding host
and guest cases. Of those, 298 require the baseline, 35 freshly loaded games,
27 a scene and five a saved story. All 42 gate entries require the baseline.
`scenario --dry-run --tag mounts` lists six separate launches, three fresh
worlds and three scenes. It reports an empty batch. Name each case explicitly.
`affected --files Code/sync/mounts/Seating.cpp` also shows the separate launches.

- Keep one [registry](../../scripts/coop_harness/registrations.py). Add the starting cell or save
  and any required arguments to the entry as each test migrates. Show **selected**, **requires
  separate launch** and **excluded with reason** in dry runs and affected-file reports. Include
  the exact invocation for a separate launch. An empty selection cannot count as a successful run.
- Keep one fresh-world test per launch. Put the existing `loaded` path through the same result
  reporting, evidence capture and history as other tests. Retain its copy and caller checks.
  Only restore a baseline that exists. Keep lock reports and crash evidence from both games,
  including startup. Preserve the existing rules for fatal live overlap and reviewed lock orders.
- Give every run one directory with revision and DLL hashes, launch options, section marks,
  [control evidence](testing-controls.md), last readings, applicable traces, log excerpts and a
  short result. Link large captures. Count external keyboard and mouse actions separately from
  RPC input. The last ride used real display keys and the RPC summary printed `input=0`.
  Label setup shortcuts explicitly. An attempted key is never proof of its effect.

| Result | Meaning |
| --- | --- |
| Pass | Reached the action and satisfied every required check with adequate evidence. |
| Fail | Observed a violation, a game crash or a required result missing at the deadline with valid observations. |
| Inconclusive | Could not reach the test or could not measure a required property. Name the failed preparation or missing observation. |

Only pass is green. A known failure wins over missing evidence. Keep harness exceptions,
gameplay findings and cleanup problems distinct. Identify the action under test before setup.
For example, inability to connect blocks a shopping test, but a refused valid join fails a join test.
A harness error always produces a nonzero exit. Never retry to turn a failed run green.

## Implementation order

Keep the first ride's offline checks as other scenarios move to this pattern.

- The archived final readings produce both findings. Fixing either reading leaves the other.
- With the same landing, catch a one-frame jump and a gradual rise outside the owner's path.
  Accept a clean copy playing later. Flag missing data and reject a replacement rider.
- An interrupted capture closes on both games. A failed cleanup keeps the original problem.
  A small import check keeps pure checks independent of the live harness.

During review, match any observed pop to its screen, actor and sample. If it escapes the check,
improve the measurement. If it never occurs, leave that question open. Keep the animation
finding separate from any gameplay fix.

The three pilots share reporting and recording. Each keeps its own checks. Convert
other cases as they change. Keep names, tags, [record_export](repro-mcp.md) and origin
checks. Map each unique assertion and input path before removing superseded code.
Keep the older horse case until its prompt, passenger boarding and smoothness checks
have a home.

**Gate promotion is separate.** Require good and failing offline examples. Retain the
[five shuffled passes](testing.md#discover-and-select) on one revision. Fresh launches can
qualify once the runner records their shuffled order. A failure or inconclusive breaks the
streak. Collect results during planned integration. Never run a loop to chase five greens.
Record the measurement behind any tolerance or timeout change.
