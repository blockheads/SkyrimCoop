# Test suite audit, 2026-12-06

The whole suite was run on `dev` at `2169a32bf` (worktree `agent/test-health-audit`), and the source was read for
masking, dead tests, gaps and stale docs. Results: the native tiers are green and stable. The duo's default run
passed 254 of 269 flows on its first pass. Of the 15 failures, 2 always fail, 12 are flaky and 1 was a setup slip of
this audit.

## What was run

- **`scripts/check.sh`:** passed in 327 s.
- **Native binaries:** each run alone three times with `--order rand` (seeds 1001-1003). Every run passed:
  - `UnitTests`: 564 cases
  - `HostAuthorityTests`: 319
  - `TPTests`: 33
  - `GameTests`: 757, unsharded, so it does not depend on the gate's 8-shard split
- **Hidden cases:** none in any binary (`'[.]'` lists 0).
- **Sanitizers:** ASan+UBSan (`COOP_SANITIZE=1`, not in the gate) over all four binaries. One UBSan report, a test
  bug, fixed here (below).
- **Duo:**
  - The default `scenario` run: 269 flows, 90 minutes.
  - Then every failed flow twice more (`--repeat 2`, 20 minutes).
  - Scene flows, `heavy`, `late-save`, `input` and two-account flows are outside the default run and were not run.

## Always failing

Both are on open `docs/bugs.md` entries; neither is new.

| Flow | Passed | Failing step | Cause |
|---|---|---|---|
| `knockdown-front-and-back` | 0/3 | "the copy's visible skeleton differs from its owner by up to 31.1 / 10.7 / 11.1 units", series turned back 7-8 times a second against the owner's 3-4 | `bugs.md` (the copy's skeleton during the get-up). Not read further; the entry's agent task (trace the get-up with `RagdollTrace`) stands |
| `names-in-every-case` | 0/3 | pass 1: "[host] its load reaches the guest" timed out (30 s). Reruns: the end comparison finds chest `C2CE8` with 1 each of about 15 items on the guest and 0 on the host | `bugs.md`, `names-in-every-case` (the same chest difference). The chest is the test room's, which `guest-container-theft-is-stolen` also stocks |

## Flaky

The pass count is over the three runs (the full pass, then two reruns).

| Flow | Passed | Failures seen | Cause, as far as read |
|---|---|---|---|
| `dialogue-guest-barter-return-accepts-choice` (**gate**) | 2/3 | "the picker opens barter" timed out (15 s) | The guest's menu refilled with the party's list ("no pick for 750 ms") at 8.01 s, and the key pick was pressed at 8.18 s; barter never opened. The press probably landed on the refill. A gate flow should pass 5/5 shuffled (`testing.md`) |
| `guest-swaps-armor-after-join` | 1/3 | door `200CAAC`'s `object07` pose differs; "couldn't join (unreachable)" | Two causes: the stale animated-object pose (below) and the rejoin race (below) |
| `dialogue-guest-leaves-mid-line` | 1/3 | "couldn't join (unreachable)"; cleanup: the host's player 80 units off its baseline | The rejoin race (below); the cleanup miss not read |
| `guest-picks-character-at-join` | 2/3 | "the loaded cell's animated objects end as the host's": door `200CAAC` `object07` turned | `bugs.md` (the host's animated-object world rotation stale from boot, measured on plates). The same class on a door |
| `party-buys-horse-host` | 1/3 | "[client] its player is off its horse" timed out (riding true, sit state 3) | `bugs.md`, same message |
| `two-players-race-for-horse` | 1/3 | cleanup: four `ACTI 1B` created on the guest only; "[host] its player is up on its horse" timed out | `bugs.md` (the race's loser left mid-mount). The leftover activators are not read |
| `guest-drags-dead-host` | 1/3 | a 0.1-unit / 3° bone difference while "the owner's own bones moved since its rest"; "the crosshair finds no trunk bone" | Pass 1: the owner itself moved after its rest, so the check compares against a moving target. Rerun: the aim helper found no trunk bone. Neither is a sync failure as read; `bugs.md` lists its earlier causes |
| `guest_pile_release_falls` | 1/3 | a jump of 25.6 against vanilla's up to 4.8; "grabs FF000E39: holding not reached: holds FF000E38" | `bugs.md` (pile release against vanilla). The second failure is staging: the grab took the neighbouring object |
| `form-state-round-trips` | 2/3 | "the copy's base saves other bytes than the client's own, in change flags 0x10" | 0x10 is `TESNPC` `kSpellList` (CommonLibSSE-NG). The host's copy's base held one spell entry more than the guest's own base (`copy_base_differences` prints the guest's bytes first). It failed only late in the full pass and passed both reruns (run 4th), so an earlier flow changes the lists. Which flow, and which side is stale, is open: it needs a before/after snapshot |
| `dialogue-refused-start` | 2/3 | "desync before removing Lydia: `state.weapon_state` host 0 vs copy 3" | Lydia's copy was left drawn; `bugs.md` lists this flow's chat-line failure, not this one |
| `guest-ivarstead-jail-mouse` | 2/3 | cleanup: both players carry 180 gold against the baseline's 140 | The fine's gold was not taken back. Not read; `bugs.md` lists a different failure (1 of 5) |
| `guest-container-theft-is-stolen` | 2/3 | "[client] the crosshair is on nothing, not chest: 90 units off" after three aims | Staging: three aims each "done" but the crosshair never on the chest |

Not a failure: `join-panel-shows-refusal` (2/2 after) failed once because this audit had not built `coop_peer`. Its
cleanup then left the host off its baseline, which the runner restored.

### The rejoin race ("couldn't join (unreachable)")

Seen in two flows, three times in the guest's log, each the same way. What the log shows, then the code path; the enet part is a
hypothesis, not proven on the duo:

```
guest connects, asks to choose (Choosing)
  host: HostSession sends NotifyCharacterChoices, then Server::Kick (disconnect_later, reason 2)
guest, same Poll loop: OnCharacterChoices -> OfferCharacters
  Transport.Close()      m_leaving = old peer (it waits for the disconnect to finish)
  one option -> Choose(0) -> ConnectAgain -> Connect -> ConnectByIp
    DropLeaving()        enet_peer_reset(old peer)            the client host has 1 peer
    enet_host_connect    the new connection gets that same peer
  "Disconnected (reason: 2)" in the same millisecond, on the new connection
"couldn't join (unreachable)" 20 s later in each log (12:51:22.6 -> 12:51:42.6)
```

Observed: the new connection's disconnect, with the old kick's reason 2 (`Server::EDisconnectReason`), in the
millisecond it was made; the join's failure 20 s later. Which `JoinService` path reports it is not read
(`OnDisconnected` with `m_reached` false would fail at once; the 20 s matches the `kConnectSeconds` timeout).
Hypothesis: enet takes the host's repeated DISCONNECT for the old session on the new peer, since a connecting peer
has no outgoing peer id yet and the session check is skipped. To confirm, read enet6's `enet_protocol_handle_incoming_commands` session check, or trace
both peers. Fix directions:

- reconnect only after the old connection's disconnect event (`m_leaving` cleared)
- or the guest closes and the host does not kick

The fast test is a `join_flows.cpp` case once `MemoryLink` models a peer reused while the other side still sends for
the old session.

### After the code-audit cleanup (PR #227, `dev` at `a48075bf9`)

The 14 failing and flaky flows were rerun twice each on the merged tree. #227 changed no path these flows depend
on: the rejoin path is unchanged by reading (`Connect` still calls `DropLeaving()` and then connects on the one peer;
only libuv's name lookup went), and it touched no world, crime or dialogue sync. Its animation-table removal is the
only change near the mount and ragdoll flows, and both still fail.

- **Passed 2/2:** the barter gate flow, `guest-swaps-armor-after-join`, `dialogue-guest-leaves-mid-line`,
  `guest_pile_release_falls`, `form-state-round-trips`, `guest-ivarstead-jail-mouse`,
  `guest-container-theft-is-stolen`. These were flaky at 1-2 of 3; two passes do not clear them.
- **Still failing:**
  - `knockdown-front-and-back` 0/2 (the same skeleton difference)
  - `names-in-every-case` 1/2 (the same chest `C2CE8`)
  - `party-buys-horse-host` 1/2 (the same "off its horse")
  - `two-players-race-for-horse` 1/2 (the guest's player lying, created objects left behind)
  - `guest-drags-dead-host` 1/2 (new step: "[client] swings" timed out at 2 s)
  - `dialogue-refused-start` 1/2 (new: a lock-order inversion with our code on the host's stack)
- **`guest-picks-character-at-join` 0/2, a new cause: test isolation.** The guest's game keeps every character it
  has joined with (`JoinBridge::WriteCharacter`, `SkyrimCoop/characters/*.rec` beside the saves), and nothing
  clears them between flows or runs. On the shared duo the picker now lists 9 "mine" rows before the "bring" row,
  which falls 10th, past the number keys 1-9 (`joins_picking`). The flow needs a clean character store at its start
  (a harness control). The store should not be emptied by hand on the shared duo.

## Fixed here (trivial)

- **`physics_tests.cpp`, a guest's ragdoll rest:** three branches drove the host's clock backwards, `Frame(1566)` and
  then `Frame(1066)` or `Frame(1016)`. `HostClock::Update` then computed `aTick - m_peersClockTick` as about 1.8e19 ms,
  and UBSan reported the float-to-`uint32` overflow in `DateTime::Update`. The frames now move forward. The test
  session's `Frame` now checks that the host's clock never goes back, so a new case cannot repeat it.
- **`recorded/guest_console_spawns_and_world_sync.py`:** it had only the tag `recorded`, so `affected` and tag runs
  never picked it. It now has `console` and `world` beside `recorded`.
- **`docs/design/testing.md`:** the gate has 42 flows (`GATE_FLOWS`), not 37. The default selection also leaves out
  scene flows (`runner.py`, `scenario_names`).

## Masking and weak checks

There are no xfail, known-bug or skip lists, no hidden Catch2 cases, `#if 0` or `[!mayfail]`. The runner never
reruns a failed flow; a dirty baseline is restored (a load, else a boot) and still counts as that flow's failure.
What a green flow does not rule out:

- Single actions may try again: `actions/play_verbs.py:581` activates a conversation up to three times when the
  target moved out of reach.
- The end checks leave out reviewed engine-only lock-order reports (`scripts/lock_order_known-1.7.104.txt`); one with
  our code on the stack always fails.

- **Fixed sleeps that prove nothing happened:**
  - `scenarios/crime.py:146`: 0.5 s, then "not charged twice".
  - `crime.py:177`: 2 s, then "an unseen theft got no bounty".
  - A slow host passes both without checking. The event-based form is a round trip that proves everything sent
    before has arrived (the deleted spec runner's `marker` step was one; PR #227 removed it).
- **Settle sleeps where a state wait belongs:**
  - `actions/traps.py:43`: `put_player` says "returns once it stands there" but sleeps 0.5 s and reads once.
  - `traps.py:62, 64` (in `trap_rounds`).
  - `scenarios/physics.py:139, 180, 189, 204`, in `bucket_on_npc_head` (a gate flow).
- **`Code/sync/animation/deferred_clips_tests.cpp:60`:** sleeps 50 ms, then `CHECK_FALSE(closed)`. If the unload
  thread has not reached `WorldGate::Close` yet, it passes without checking anything. It cannot flake red, only
  pass vacuously.
- **`Code/tests/host_authority/network_tests.cpp:61-71`:** asserts wall-clock times under 50 ms on fixed ports, which
  risks failing under load.
- **`recorded/instant_clip_load_replaced.py`:** has `own-checks`, so its end desync and world differences are logged,
  not failed. It stages a live town (`ctx.scene`), which is what the tag is for, but it runs in the default run.
- **The `World::Get()` thread check:** the guests logged "World::Get() off the game's thread" 14 times in the full
  pass, from four callers inside our DLL, none in `bugs.md`. `CheckThread` logs an absolute address, so the callers
  cannot be named after the fact. Logging it module-relative (as the lock-order reports do) would let one run name
  them.

## Dead or duplicated

- **Clean:**
  - Every scenario function is registered (five families through `getattr`, `registrations.py`).
  - No two registrations share a body.
  - Recorded flows register themselves.
- **The `"duo": false` specs that repeated GameTests cases** (cutscene, death and copy flows) went in PR #227 with
  the shared specs; `story-animation-event-reaches-guest` and `guest-joins-elsewhere` stay as hand-written scenarios.
- **A GameTests near-duplicate:** `mount_flows.cpp:591` and `:799` share setup and join; the second asserts a subset
  of the first.
- **Still registered after their verdicts in [the full run's audit](audit/full-run-2026-12-02.md):**
  - DELETE: `late-join-gets-quests`. `marriage-is-the-partys` is "DELETE after a gap": it stays until a GameTests
    case asserts that a relationship rank set on a guest's copy is written for the host's player (G-marry).
  - MERGE: `guest-ivarstead-fine-mouse-sweep`, `kill-move-drops-at-blow`, `relief-takes-client-relics`,
    `party-quest-item-host`.

## Scenarios with no fast flow

These were checked against the current GameTests cases. The ones that most need a fast flow are the bug repros
and the flaky flows above:

- **Bug repros:**
  - `faendal-letter`
  - `guest_drops_on_bottles_like_vanilla` and `guest_pile_release_falls`: vanilla Havok, none expected.
  - `guest-lockpick-menu-builds-lock`: an engine seam.
  - `guest-leaves-crafting-mid-craft`: only the NPC case exists, `ai_scene_flows.cpp:110`.
- **Flaky or bug flows:**
  - `dialogue-refused-start`: its refusal and recovery are `dialogue_flows.cpp:1059` and the chat line
    `host_authority/dialogue_tests.cpp:918`. Its failure here (Lydia's copy left drawn) has no fast case
  - `follower-hireling`: its menu pick is `dialogue_flows.cpp:1010`; the hire fee has no fast case
  - `copy-leaves-water-with-owner`
  - `dive-client-player`
  - `guest-rides-across-border`
  - `hands-survive-reload-host-player`
  - `quick-sheathe-client-player`
- **Others:**
  - `dialogue-picker-trains`, `dialogue-said-once-line`, `dialogue-nobody-moves`, `copy-ends-voice-line`
  - `xp-stays-personal`, `chat-reaches-everyone`, `join-panel-shows-refusal`, `race-menu-tab-after-race-change`,
    `released-copy-takes-up-its-ai`
  - `marriage-is-the-partys` (the old audit's G-marry gap)
  - `death-stage-runs-once`, `quest-fill-loads-on-guest`, `stale-alias-reference-loads`, `sword-box-asks-client`,
    `vilkas-counts-client-hits`, `greybeards-scene-casts-party`
  - `form-state-round-trips`, `host-saves-with-guest-menu-open`, `party-item-sold-host`
- **Repros since the old audit all map:** `copy-in-combat-foe-left-behind`, `reanimated-*`,
  `party-item-removed-by-script`, `seated-owner-copy-sits`, `copy_deleted_while_clips_load`,
  `guest-console-teaches-own-word`.

## Coverage gaps

- **No unit tests (`*_tests.cpp`):** `sync/actorstate`, `death`, `mounts`, `time`, `game`. The `DateTime` overflow
  above is in `time`.
- **No HostAuthorityTests file of its own:**
  - combat, `HostMagic`, `HostDeath`, `HostRides`, `HostMovement`, `HostValues`, `HostGraph`,
    `HostArrivals`/`HostMap`, `HostSight`/`HostPlayerNatives`
  - `HostAggro`, `HostTakeBacks`, `HostTraps` and `HostConversation` are left out of that build on purpose, and
    GameTests covers them.
- **GameTests:** every feature folder has at least one flows file.
- **Sanitizers:** not in the gate. One pass over the four binaries takes about 10 minutes and found a real (test) bug
  here.

## Recommendations, ranked

1. **Fix the rejoin race.** Two flows fail on it, and a player who picks a character at join would see "couldn't
   reach the host" at random. Step 0: confirm the enet session check. Then teach `MemoryLink` peer reuse, add a
   failing `join_flows` case, and fix (reconnect after the old disconnect).
2. **Take `dialogue-guest-barter-return-accepts-choice` out of the gate,** or fix it, until it passes 5/5 shuffled
   again. A pick pressed during the party-list refill is the lead; read the refill's input handling.
3. **Find which flow makes `form-state-round-trips`' spell lists differ** (a before/after snapshot per flow), and
   which side is stale, before changing the baseline or the comparison: either could hide a stale copy.
4. **Replace the four fixed "nothing happened" sleeps** (`crime.py` ×2, `traps.py:43`, the `deferred_clips` test) with
   event waits (`marker`, a stand check, a latch).
5. **Log `World::Get()`'s caller module-relative,** then read the four off-thread callers.
6. **Run the sanitizer build at a cadence** (nightly or before merges), not in the gate.
7. **Do the old audit's remaining DELETE/MERGE verdicts (after their gaps)** (least code).
8. **The cleanup misses:** `guest-ivarstead-jail-mouse` (the fine's gold), `two-players-race-for-horse` (the guest's
   `ACTI 1B`), `dialogue-guest-leaves-mid-line` (the host moved). Each should be read and fixed in its flow.
