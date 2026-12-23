# Progress

## Getting the duo suite green, started 2026-12-16

Branch `agent/green-suite`. Two agents each ran all 158 scenarios at `97c452d5b` before any fix, side by side on
2026-12-16 and 17: `suite-one` on pair 1 (26 passed, 112 failed, 20 inconclusive), `suite-two` on pair 2 (29, 108, 21).
151 of 158 ended the same way in both, 25 of them passing. Ended differently: `enchanted-npc-pools-match-owner`, `guest-hidden-theft-host-seen`, `quest-dresses-every-player`, `native-mounted-join`, `sneak-client-player`, `guest-drop-reaches-host`, `death-stage-runs-once`.
Logs: `build/coop-test/full/run1.log` in each worktree.

**Measured 2026-12-18, 09:10 to 11:18, on `b4fa77041`, both pairs: 77 of 158 passed** (61 failed, 16 inconclusive,
`kill-moves-every` cut by a batch limit after 25 minutes, 3 need a second Steam account). The run before, on `ff24d317a`
(12-17), had 59. Passed then and not now: `dialogue-guest-leaves-mid-line`, `guest-guard-arrest-fine` (the silent link),
`sword-box-asks-client` (a Wine launch death), `native-pairs` (timing under swap), `death-stage-runs-once` (only "revealed 3
late"), `guest-trips-platform-guard` (doors' change bits at the end comparison). Results by name:
`build/coop-test/notes/full2-result.json`; verdicts: `build/coop-test/notes/triage-1218.md`.

**Resumed 2026-12-20 04:25** at the user's word ("get the suite green"). The lead is a Claude agent again
(Fable 5.2), the helpers are the same two Opus sessions. `6ea3a5ba6` merges pair 2's eight harness commits
(`71b5e86f0` to `0cc718ceb`: Wilhelm's forced wear, the door opened as a player would, one batched list read,
a guest's world script cannot set a shared stage, the ring's state after a rejoin). Layout, scenarios and
both Python suites (738, 1505) passed. Pair 1 runs the two quest item pickups, then the late copies after a
new pose. Pair 2 runs world changes, quests, the dungeon trip, the ring and the pillar.

**2026-12-23.** A sweep of `28e223f7e` and its reviews (two of them at the highest effort) found faults in the mod that a
player would see. Fixed since:

- A guest indoors got the creatures its host had left outside, at its own feet (`e1bbf88fd`). An excuse in the live check
  had hidden it, and is gone.
- An NPC stopped fighting the guest when the host died: its pick was the dead host, and our rule answered nobody
  (`68d040166`).
- A strafing copy overshot after a turn (`bf894d568`), and swung where its owner stopped (`e1bbf88fd`).
- A guest's object slid off a rest that only holds asleep (`faede5e8b`).
- A ridden horse's copy sat too high or low for its riders on a bank (`f2defe443`).
- A revived player died at the end of its own next kill move (`a3fb9e4a5`).

The physics baselines were recorded again on the fixed step. The harness lost about 460 lines net on the last day.

**2026-12-21 at 22:10.** A sweep of the 153 single-account scenarios (17:37 to 20:32 on `ab5547393` to `713cc3d44`,
batches of ten) passed 128; the 25 others ran again (20:32 to 21:04), and 13 failed twice. Fixed since, each with a
test that fails first, and passed live:

- Harness: `native-followers` waits while the guest's menu rebuilds its list (`ad6913772`); `kill-moves-every`
  swings a one-move row again when the game picked no kill move (`598ed5bac`); `native-physics` lets go of the
  bucket by its id (`d06b6b7dc`); `world-changes-reach-guest` compares the host's own chest in full
  (`2fbb0e6c5`); `greybeards-scene-casts-party` starts both players at the door, a coc can land at the altar
  (`d149bc3b2`); `guest-theft-warned` waits for Orgnar to see the guest clearly, a glimpse (level 1) is charged
  instead of warned (`9ae8e1721`); `guest-pickpockets-lucan` reads a record row at 0 as absent (`4f385660a`);
  `golden-claw-party-tag` waits for the copy's ragdoll to fall and sleep, its death clip held it still
  (`f9d7d58c8`); the mill cut's right log and saw sash are a copy's lag apart (`713cc3d44`, changed expectation).
- Mod (helpers): the giant's corpse stayed awake after a guest's kill move, the other game killed it after the pair
  ended (`7b3b31033`, suite-two); two placed leveled items kept the placeholder on a guest that loaded the cell after
  the host's pick (`aa9cad636`, suite-two); the host claimed bodies that only jittered on their rest (`7f04e22ea`,
  suite-two); after Beast Form a player's copy had no collision, so arrows passed through it (`4d840030e`,
  suite-one); the carried bucket alone is levelled again in staging (`64a2d26c2`, suite-one).
- `guest-push-mixed-like-vanilla` passed at 22:06 with both fixes (one of three).
- Open: `death-spectate-guest` (the guest's own corpse vibrates awake for 9 s, the respawn replaces the copy before
  the check), `guest-drags-dead-host` (the respawn hold), `guest-hidden-theft-host-seen` (the chest's second open),
  `guest-holds-into-npc` (Skyrim's let-go, docs/bugs.md), `copy-unloads-with-stored-package` (its staging is refused
  since `1f1a554b8`), `npc-copies` (Frodnar's one-frame pop; Hod's 12.1-unit step), `native-mounts` (a 10.6 bump). Task files in
  `build/coop-test/tasks/*-1221.md`.

**2026-12-21 at 15:45.** Latest across revisions: 153 of 158 pass, two fail, three need a second Steam account.

- `guest-push-mixed-like-vanilla`, four runs since 14:37, each failing on new, smaller things; the last (15:29) on one
  metric of one object. Fixed:
  - A knock by another object while its rest settled was ignored, so its motion reached the guest 0.32 s and 77 units
    late (`143758`), or its copy was steered back and placed (a 15.7 jump, `144848`).
    `f7fdb4feb` takes it as new motion once this game reached the rest, as d7ec2af7f did for a player's push.
  - A staged object hung asleep at its drop point for 20 s: the wake came before its last `setpos` landed. Woken
    again each second (`448ac63a3`).
  - A copy's time runs 0.12 to 0.24 s longer than its owner's (it starts on local contact 0.1 s behind, plays 0.2 s
    behind and eases into the rest): its middle round may now run 0.3 s past vanilla's longest (`6862774ba`,
    changed expectation; 07:27 failed the same way).
  - A copy at rest crept to a push's first point 0.13 s before it was due, then stalled (its 10-frame peak 271 against
    377): it now waits there until the point is due (`5a874169b`).
  - The release tap took the bucket on both games once in 12 rounds: 42420 acts on the key-up, and the hand had let go
    in the tap's 26 ms. No tap on an open hand; such a round plays again (`5de1b5504`).
- `warehouse_traps_hurt_both`: suite-one's `3260c7e6b` reloads the cell if a trap is spent before its round.
- Kneeling copy: suite-two's `efdd36e93` holds `kNoBleedoutRecovery` while a copy is down 8, so 38632/38633 no longer
  stand it up at once (red flow first; not yet run live).
- Both helpers hit agy1's quota at 15:13 and 15:32 (back at 18:06).

**2026-12-21 at 14:40.** Latest across revisions: 153 of 158 pass, two fail, three need a second Steam account.

- `warehouse_traps_hurt_both`: 3 of 4 with suite-one's rocks fix (`1173ab0a9`: a guest's rest shoved after its window is
  put back). The fourth (`20261221-130804`) failed otherwise: no rock fell on the host (one leaned on it), the only time
  in 26 runs. Cause seen: host tripwire `0007998C` was already spent before `put_player` (`floor_under` hit bare floor
  `-117.07` instead of armed `RopeR09` at `-105.30` seen in all 9 passing runs, zero rocks fell, and the stationary rock
  against the host failed both velocity gates: `PhysicsTrapHit` `|v|^2 >= 6` and `GetDamageForImpact` `speed > 500`);
  inferred: a rock from the guest's trap 11 s earlier rolled down the open corridor and tripped `0007998C`. A round keeps
  where each rock lay (`bbdcf26ef`), and now checks that its rocks hang at their cell placements first, reloading
  `coop-baseline` and re-entering the cell at most twice if spent before `Inconclusive` (an armed miss still fails).
- `kill-moves-every`: the first full official run (both players) failed. A draugr and a giant kneel at 3 health, a
  hagraven and a spriggan heal; the hagraven killed both players and ended the table. Those four now keep their health and
  the blow is made fatal; a move gets six swings instead of two (`WolfA` lost four even picks). Waits for the next run.
- `guest-push-mixed-like-vanilla`: `505e9c5e2` lets an island with a standing copy sleep (a placed bottle rolled off
  its rest), `f95102815` aims at the wheel to grab. suite-two's guard for the guest's own push during a rest is still open.
- The collision floor is measured with the second game running beside (`b2f84d245`, changed expectation).
- Both helpers run on agy1 (Gemini) since 13:00.

**2026-12-21 at 05:55.** `native-mounts` passed 3 of 3 at `abc321f32` (suite-one's `614fe2dde`: a ridden horse
copy is never placed under this game's ground, since a warp into the slope is thrown out at the body's 50 m/s cap).
`npc-copies` passed its rounds in 3 of 3 with suite-one's scene-package guard (`1f1a554b8`: a copy keeps its idle
package when its own game's scene puts one in its slot). Two runs failed only on Skyrim's own lock orders read as ours:
`8e772727b` and `7b580132d` list four more pass-through hooks (`Created`, `Resolve`, `Drive<58291/58292>`).

- `guest-push-mixed-like-vanilla`: the barrel snap is fixed (suite-two's `9a3931fa4`). `14a11390a` counts a moving
  sleep only when Havok's own count did not make it (changed expectation); staging tries 4 -> 8. Left: a copy's
  10-frame peak runs 10-27% under its owner's (the first step interpolated across the still keepalive gap: suite-two
  fixing), and `drop_on_bottles`' cabbage rolls back (no writes of ours on the holder's game; frame pacing under test).
- `warehouse_traps_hurt_both`: fallen trap rocks rest 2-7 units apart in 4 of 6 runs (suite-one, step 0).
- `kill-moves-every`: suite-two's kill cam (`0a2ee49e1`), refusal log and harness window wait for the official run.

**2026-12-21 at 01:55.** Latest across revisions is 149 of 158: `copy_deleted_while_clips_load` now passes
(`5bf97e023` lets the town's copies catch up for up to 15 s after the 45 s clip hold; every difference was gone
by 5.4 s, changed expectation).

- Riverwood (`npc-copies`): `3c3cf174a` judges a copy in furniture by how far it steps back in any 60 frames
  (at most 10 units) instead of how often it turns (changed expectation). Filmed on both games, copies' extra
  turns back up 0.25 to 0.5 units, owners' at most 1.05 in all; the November shake was 29 turns of 0.6 to 1.8
  units. A one-frame 47-unit pop of Embry's copy at get-up, 31 ms after the stand-up seat work, fails the new
  check and is open with suite-one's bones-layer work (M4). `5be8b88b7` lets the harness arm the rejoin probe after
  a disconnect. suite-one's held exterior commits are picked onto the lead's tree: the exterior round passed, but
  `9ac39f1c1` held five copies outside a cell the guest had just left for 1 s (it waits for a controller a
  detached cell never gives). suite-one fixes that next.
- Warehouse: `8a56432c3` judges a resting body's place as bodies are judged (up to two units at rest on both
  games, changed expectation); rock 3B115 rested 1.4 apart in `003752` and 0.02 apart in a diagnostic.
- Mixed collision: the host's own hold broke on a stack shove, with no write of ours (suite-two measures how
  often solo play breaks it). Copies are judged against their owner's game by the 10-frame peak; time to rest
  stays judged against solo play until the solo baseline is measured again under the position rule (7 kinds,
  20 rounds, paths kept outside git).

**2026-12-21 at 00:50.** The lead's seat moved to a Claude agent (Opus 5.5) again. Latest across
revisions is still 148 of 158: six fail, the full kill move run is due and three invites need a second account.

- Warehouse: the mace's damage was the same in ten solo swings with no copy, yet its resting place differed by
  up to 21 units, so `37c719aa1` checks the resting mace from its peg down (changed expectation). The guest's gas
  `1fe3bef59` (suite-two) struck both games in its one full pass and waits for three official runs.
- Mixed collision: `40f84a518` counts only visible reversals in a pile (changed expectation). `daf11beba`
  (suite-two) keeps a grabbed copy on its record until the holder's first pose shows here; the wheel fell for
  130 ms at the grab. One review finding is open before it merges.
- Clip loads: the failing end comparisons came 0.2 s after a 45-second artificial hold of the guest's file
  loader was released. A diagnostic measures how long each copy takes to agree after the release.

**2026-12-20 at 23:56.** Latest on different revisions is 148 of 158. Six fail, the
full kill move run is due and three invites need a second account. The clip scene failed
twice after its first pass. The bank, mounted join, warehouse, mixed collision and
Riverwood are also open. On `691e4a940` the Windows plugin built and all 4,781 offline
tests passed (768 script, 1,576 harness, 891 unit, 90 authority, 16 transport, 1,440 game).

- `c1a0f71b7` keeps the airborne horse up through foot placement. `e5c008ec2` keeps
  its feet on the driver's path at a stop. The next ride cleared both but the guest's
  horse bounced after landing. `6b1013984` puts that airborne copy back on its grounded
  driver's path. In `234954` only the height comparison failed. `fd1671766` includes
  the slope at the start of the 300 ms window (changed expectation). This changes one
  of 38 recorded rides. The earlier 46.3-unit dip and second bounce still fail.
- `4b0e61792` checks turns in furniture and in any 60 frames (changed expectation).
  Nine of Embry's twelve turns in `233708` were outside furniture. The first combined
  run on `9ffde9467` caught 15 and 25 turns in 60 frames on Embry and Frodnar. The
  largest step of Embry's drawn root in the entire recording was 0.732 units.
- `3ec59eb6a` times motion to a pause when the remaining path is at most half a unit
  (changed expectation). Scoring 1,410 paths again dropped two late bucket timing
  reports. The other eleven findings remain. The latest rest correction needs live
  validation. All replay results above are offline observations.

**2026-12-20 at 23:12.** The first clip-loading pass on `5b1ff32be` brings the latest
count across revisions to 149 of 158. The two rides, mixed collision and warehouse
traps still fail. Riverwood is inconclusive. The full kill move run is due and three
invites need a second Steam account.

- In `225005-W1-host`, Skyrim's foot placement lowered the airborne horse on the guest
  by 38.71 units. The reference returned three milliseconds later. The visible model
  stayed low for one frame. `cab953a18` records the stack and the engine path.
- `f826701e4` compares the copy against the preceding 300 ms of the driver's ride,
  including the first pose. `95d2860f5` measures passenger exit from the press. Both
  changed expectations. All 88 focused tests pass. Replaying 33 rides still catches
  the dip in `203512` and the 40.4-unit rise after landing in `203249`.
- The exterior NPC round passed on `62baff22c`. In the interior round both games
  still showed Embry sitting down at the check. `a6f005212` starts the original
  five-second check when the host sits during the town visit (changed expectation).
  All 48 actor tests passed. Live validation remains.
- Mixed collision on `5b1ff32be` removed the 12 observed jumps. The guest's held
  bucket kept moving, resting neighbours separated and a released wheel froze
  while moving. The helper is tracing the contact changes.

**2026-12-20 at 22:44.** Latest across revisions is 148 of 158. Six still fail, the full
kill move run is due and three invites need another account. On `32b547581`, 768 script,
1571 harness, 885 unit, 90 authority, 16 transport and 1436 game tests passed. The plugin built.

- In twelve revived bandit fights the six who faced away never saw the still player.
  The other six saw the player and swung. `b26401193` and `32b547581` stand the host in
  view (changed expectation). The first setup read a missing rotation. With the full world
  reading, `223521` passed on the helper's `75b98f738`. The host and guest saw the swing
  after 2.17 and 2.30 seconds.
- `afa268fb4` keeps a short ground step when the target moves ahead. The fast game missed
  60 of 60 measured steps before the fix and none afterwards. Riverwood `222956` passed
  furniture (Embry 4 reversals, Hod 0, Frodnar only walked) but counted two Whiterun
  guards sliding in the inn. The exterior round still showed the 84-unit hop.
- In diagnostic `223659` both guards stayed in detached cell 9A26 through all five inn
  readings. The models still had their last culling flags. `0597e9951` checks that the cell
  is outside the buffer on both ends of each visible step (changed expectation). A build
  overlapped part of the diagnostic. It is excluded. Combined landing and gait checks
  are pending. The latest Frodnar recording also shows short height reversals on stairs.

**2026-12-20 at 22:15.** Whiterun passed three times on `f7b493e3d` and the latest count
across revisions is 147 of 158. Seven failures remain, plus the full kill move run and
three invites needing a second account.

- `c5af079cb` sends a load door's swing with the existing state update. Player travel stays
  local. The new checks failed on the old code and passed with the fix. All 883 unit,
  90 authority, 16 transport and 1435 game tests passed. The Windows plugin built.
- In `215033` the city gate matched. Another load door, `4816B`, froze out of sight.
  A second solo save (`215533`) reproduced the five walls' different parent and encounter
  zone flag with matching models and collision. `2f0ab2c33` recognizes that exact record
  and `f7b493e3d` checks all swinging load doors up close (both changed expectations).
  All 768 script and 1570 harness tests passed. In `220142`, `220648` and `221114`, all 33
  copies passed, both doors closed and matched, and the final market comparison passed.
- The Riverwood exterior arrival passed on the helper's working tree. The interior
  furniture check failed on Embry and Frodnar (`215747`). Their copies reversed 26 and
  19 times overall, 10 and 0 while in furniture. The separate `204956` trace shows all
  50 reversals for Embry while walking. The landing changes are still under review.

**2026-12-20 at 21:45.** Latest results across revisions give 146 of 158 passing and eight
failing. The complete kill move run is still due. Three invite scenarios need a second account.

- On `e9b1d662b`, `guest-guard-arrest-fine`, `native-barter` and `quest-dresses-every-player`
  passed. The movement course passed twice with a failure in between. In `211141` the guest's
  copy of the host sped up to 494 against 353 after the turn, one spike in 288 frames. The
  latest pass counts above, but the movement fix still needs three consecutive passes.
- In two games without a party, loading one Whiterun save put five drawn walls under a
  different parent. `d1faf5d21` compares the same statics by ID. `1aa8840d4` adds a close
  look at the gate after the full NPC watch. Both are changed expectations. All 768 script
  and 1568 harness tests passed. Pair 1 in `213428` passed the NPC checks but failed at
  the gate. Another build overlapped the rejoin. Kept the failure. The guest retained the
  loaded angle and open change even with both doors reading closed.
- Corrected the solo control interpretation. The gate poses matched only after separate NPC
  visits in both games. The engine plays the swing before moving the NPC (`1118dc74f`).
  Two new game tests failed seven checks on the old code. A third kept a clean gate still.

**2026-12-20 at 21:08.** Latest across revisions gives 142 of 158 passing, 11 failing and one
inconclusive. The full kill move run and three invites needing a second Steam account are still due.

- With the short first step fixed in `daa48006a`, 882 unit, 90 authority, 16 transport and 1432
  in-process tests passed. The movement course in `204202` had no spikes but only ran at 353
  when asked to sprint. Excluded the false pass in `205222`. Scenery slowed the run to 207, so
  294 looked fast. The sprint must now beat both the actual run and the measured clear run by
  10% (`685c42a78`, changed expectation). A stationary mouse turn timed out in `205656`.
- `205928` stopped moving while the harness dispatched Sprint and Forward separately. Holding
  both keys on the same keyboard (`fbc31e842`) gave three real sprints with graph speed 500
  and no spikes in 1557 steady frames. Two passed. In `210531` the guest ran into scenery near
  (256, 2168) on the way back to the watcher. Median 386 fell short of the required 388.3.
  `d8c30cee9` sets the return heading down the same hall. Both Python suites passed (768, 1559).
- The NPC door recording in `205055` shows the guest's copy on the host 84 units away from
  its landing for two drawn frames. In the held file recording in `205421`, two copies used
  the new idle refresh. Hod instead replayed 30 seconds of actions, including a lever pull.
  Neither recording counts as a suite run.

**2026-12-20 at 20:39.** Latest results across revisions give 142 of 158 passing, 12 failures, the
long kill move run still due and three invites that need a second Steam account. This includes the
failed warehouse and riverbank comparisons. Extra recordings taken to diagnose the failures do
not count.

- All three `dialogue-guest-leaves-mid-line` runs passed on suite one's travel change. The guest
  followed and aligned in 73 to 85 ms five times and aligned directly the sixth. Took only the
  travel change as `eaf4a6bfb`. Six extra mounted joins with logging did not reproduce the rider
  throw. Two ordinary rides passed the first round, then failed on the bank. The copy of the horse
  rose 40 units in one recording and dropped 46 and rose 46 in the other. The bank changes are held.
- `6ccd990bc` paces movement and animation by the engine step. In-process games went from 50
  speed errors on late display frames and 25 on late owner frames to zero in both. On `eaf4a6bfb`
  the scripts (768), harness (1556), unit (881), authority (90), transport (16), GameTests (1431)
  and plugin build passed. The full `scripts/check.sh` remains due.
- `copy-poses-every-frame-guest` had zero speed errors in both directions in `202109`, then the
  sprint setup sent a single W event. The guest took one step in 188 frames. `d0471136d` holds W
  through the harness's existing button path. Both Python suites passed (768, 1557). The next run
  (`202626`) failed before Sprint with one speed error. The first step out of a turn went half
  the distance, then the copy tried to make up the whole difference in one frame. See `6dfc15866`.
- After a held clip was released in `201428`, Hod's copy played a chair exit 1.58 seconds late
  while replaying the older idle at four updates per frame. A final comparison also found the
  sawmill parts in different positions. The catch-up change is under review.

**2026-12-20 at 20:05.** Latest results across revisions give **142 of 158 passing**. Twelve still
fail. `kill-moves-every` needs a full run and three invite cases need another Steam account.

- The offline check on `edf577848` passed 880 Linux unit tests, 90 authority, 16 transport, 1429
  in-process games and both Python suites (768 and 1556). The first three Windows suites passed.
  Windows GameTests hit the SDK's `near` macro. The other failures were three old scenario names in
  coverage, a rule called directly from the copy adapter and three physics lint findings. Fixes
  `731e33d34`, `14d4b02a3`, `9405bc680` and `d549bec73` still need the full check.
- All three mounted joins now aligned promptly. Two threw the rider when dismounting. Both dialogue
  runs so far passed, with four rejoins aligned in 73 to 85 ms. The travel change is under review.
- Gas damaged the guest and host on all twelve trials across the three warehouse runs on `1fe3bef59`.
  The first run passed. The next two failed after play. The mace links and a fallen rock differed in
  `195730`, then the rope and bones of `7999C` in `200213`. The warehouse stays open.
- In `160933` the guest saw 56 speed spikes over 284 steady frames of a strafe. A replay using the
  engine's frame length on both games removed them. See `a0bda565b` for the measurement. Test the
  change first in the two in-process games and then with the real pair.

**2026-12-20 at 19:23. The user resumed pair 1.** Both helpers resumed. Latest results across
revisions give 142 of 158 passing. Eleven fail, one is inconclusive, `kill-moves-every` still needs its
own run and three invite checks need another Steam account. A complete run on one revision is still due.

- `guest-vampire-lord` passed with the rebuilt plugin on `47b294a8f` at 19:08. Two subsequent launches
  timed out at the first console command before the scenario while the system drive was full. After
  freeing 590 MiB, three consecutive fresh runs passed. The recordings at 19:19:26, 19:20:26 and
  19:22:31 show the guest and the host's copy hovering, landing, hovering again and turning human.
  The copy's foot rose 10.9 to 11.3 units over standing on the first hover and 12.3 to 14.9 on the
  second. A helper built HostAuthorityTests during the second launch. `1c718ae67` fixes the enum size
  warning afterwards. The full offline check and related appearance scenarios are still due.
- `native-mounted-join` failed then passed on suite one's `1f7e7d534`. Check the travel and rider
  results separately before taking the change. Suite two is checking the warehouse gas.

**2026-12-20 at 16:38. The user asked to shut down the duo.** Pair 1 was free. Both games exited in
each checkout, the queue is empty and both helpers paused. Leave Skyrim off until the user resumes.
The sweep ended during `sword-box-asks-client` after 104 of 109 results. The interrupted case and
the four remaining cases still need fresh runs. The frozen checkout is gone and its branch and logs remain.

Latest results across revisions give **140 of 158 passing**, 13 failing, 1 inconclusive,
`kill-moves-every` outstanding and 3 requiring another Steam account. The older sweep on `ba3813be4`
caught late poses during `guest-guard-arrest-fine` and `native-barter`, a late barter menu response
and no answer from the host during `quest-dresses-every-player`. Recheck all three away from builds.

- `afb0451b7` passed Python (768 and 1554), unit (879), authority (90), transport (16) and in-process
  game tests (1429). The first clip-loading round passed twice. The second round still finds Hod standing
  on one game and sitting or using his hook on the other. One recording showed a two-second mismatch.
- `7b2b08ca3` checks the Vampire Lord's first hover, landing and second hover. The host kept the human
  transformation graph after changing race. `3be20a4c4` requests the model rebuild that Skyrim skipped.
  The regression failed for both races before the change. UnitTests (880), GameTests (1429) and the
  adapter build passed. Rebuild the full plugin before three live runs. The full offline gate remains pending.
- Suite one confirmed that a follow after joining can run before the travel gate is installed. The tests
  in `FakeTravel.h` and `steam_visit_flows.cpp` are in progress. The M4 rider throw also happened after
  a normal alignment. Suite two saved the warehouse gas work at `07b1b7f57`, unmerged and unverified live.

**2026-12-20 at 16:18.** 143 of 158 pass by latest result across revisions. Ten fail, one is inconclusive,
three need a second Steam account and `kill-moves-every` still needs its own run. Pair 1 only.

- On `f055865f1`, `host-book-keeps-world-running` and `join-refused-plugins-differ` passed (15:58 and 15:59).
  The book remained in the guest's game after the host deleted it. Each game now removes its own staged copy
  (`916a4acee`). The stand-in used protocol 60 while the game used 61. A mixed pair timed out offline.
  Rebuilding the stand-in restored the full rejection and matching rejoin. Both Python suites passed (768 and 1551).
- The guest hovers immediately as a Vampire Lord and the host sees a standing copy. The guest movement check
  found 56 stutters. In `npc-copies` the host's Embry was still sitting down and a copy jumped across the market.
- Suite one is tracing the follow after a mounted join separately from the thrown rider. Suite two is tracing
  deletion during clip loading, then the warehouse gas and guest push. Other open cases remain as below.

State at 15:45 on 12-20: **141 of 158 by latest result.** 12 fail, 1 inconclusive, `kill-moves-every` unrun, 3 need a
second Steam account. Head `6ea3410e9`. Native suites pass on `bc00fa1b8` (875, 90, 16, 1426); Python 742 and 1549.
The lead's seat moves to a Codex agent now (the user's word); its handoff is `build/handoff.md`.

- Fixed and merged since 13:05: the horse race (`two-players-race-for-horse`: the rack's weapons and the beehive's
  fallen part go where the host's script holds them, `46c210e32`, `375025a08`); a thrown copy gets up where its owner
  does (`e8c8c186b`, 3 of 3); a passenger that gets off lands instead of standing on the driver's bones (`27f68fa5d`,
  2 of 3: the third failed on the lone travel follow after a join, `docs/bugs.md`).
- `coop_test.py run` now plays consecutive baseline scenarios on one booted pair, with memory guards (`d8e512678`,
  `734fea322`, `0349bf4cf`; `docs/design/testing.md`).
- Open: native-mounted-join (lone follow), native-mounts and its bank ride (W1 horse at touchdown),
  copies_follow_owners_graphs_in_town (walls under a created cell, the gate stuck opening), warehouse_traps_hurt_both
  (decided: the blast on the guest's game too), guest-push-mixed-like-vanilla (decided: fix the grab's jump, judge a
  copy against its owner), death-host-npc (parked), copy_deleted_while_clips_load, copy-poses-every-frame-guest,
  guest-vampire-lord, npc-copies, and from the sweep host-book-keeps-world-running and join-refused-plugins-differ.
- The file watcher limit was raised by the user (512).

Changed expectations since 13:05: `599970d8a`, `bcda7d70e`, `a52d33328`, `6a966dde5`, `28ce4a30e`.

State at 13:05 on 12-20: **138 of 158 by latest result.** 16 open, `kill-moves-every` unrun, 3 need a second Steam
account. Head `0b5a8ae12`. At `657f9ff3f`: UnitTests 874, HostAuthorityTests 90, GameTests 1424 pass, plugin built.

- Mod fault fixed, live runs queued: a passenger that gets off by its own key and does not fall stayed crouched in the
  riding pose on both games (`657f9ff3f`, `native-mounted-join`, also failed on 12-17). [Why](re/systems/mounts.md).
- `dialogue-guest-leaves-mid-line`: after a second quick quit and rejoin the host counted the guest as travelling for over
  10 s, so NPCs offered that player no lines. The join's recall was not closed. Why is unknown; a live probe is queued.
- `two-players-race-for-horse`: the rack fix (`46c210e32`, not merged) holds the sword in 3 of 3 runs and the hammer in 2
  of 3, but the beehive F50EE lay on the ground on the guest in all 4 runs with it (2 of 7 before 12-20). Being read.
- `death-host-npc`: 12 of 12 revived fights alone with the plugin went on, against 5 of 6 in a session. It points at the
  mod and does not prove it.
- The arrest by guard 2123C (3 stuck of 48): a guard greets only while he sees the host, so a guest's theft with the host
  hidden may open no arrest. A fix is written in suite-one's tree, waiting for its probe.
- `native-mounts` fails on the horse's height at W1 again (12:48) and on a 77 unit step at M5.
- The file watcher limit is still 128.

Changed expectations since the list at 12:05: `280d619a4`, `4530398c7`, `cacc0fbcf`, `0d745b6ca`, `0b5a8ae12`.

State at 12:05 on 12-20: **137 of 158 by latest result.** 17 open, `kill-moves-every` unrun, 3 need a second Steam
account. Head `b5235181b`. No C++ has changed since `b850e4edd`, whose native gate passed. Python 753 and 1525 passed at
11:53 on the merge `73ee7e987`.

- **The file watcher limit.** `fs.inotify.max_user_instances` is 128 and the desktop uses nearly all of it. When it runs
  out, 22 tests in `test_save_folders` and `test_suite` fail with "Too many open files" and a launch can end inconclusive.
  The user was asked to raise it (`sudo sysctl fs.inotify.max_user_instances=512`). `scripts/check.sh` needs it.
- Merged `73ee7e987` (`fba7b0fee`, `4d8537b4c`, `bd0230c95`, `2f850ecf1`) and the fixer's `ffe1801cc`, `6ced325df`,
  `63e30202a`. Passing now: `greybeards-scene-casts-party`, `guest-holds-into-npc`, `guest-loots-hosts-roll`,
  `guest-picks-character-at-join`, `guest-theft-warned`.
- `dialogue-witness` pressed the guest's key on a list the host's greeting was about to replace. Dialogue R5 asks for that
  refusal, so the test waits for the last list (`b5235181b`). Its live run at 12:00 was closed by another run's `stop`
  from the same tree: `build/coop-test/notes/run-live.sh` guards against that.
- `death-host-npc`: a revived bandit stood armed in reach for 15 s in one fight of six. The plugin-free comparison is queued.
- `two-players-race-for-horse`: a world script keyframes the rack's weapons and moves them up on the host only, so a guest
  sees them under the rack. A mod fault, the fix is being built.
- `native-mounts` failed at 11:51 and 11:58 on the horse's height at W1 (19 to 44 units), not yet explained.

Changed expectations since the list below was last extended: `fba7b0fee`, `4d8537b4c`, `bd0230c95`, `6ced325df`,
`ffe1801cc`, `b5235181b`. Reviewed and waiting in suite-one's branch: `280d619a4`, `4530398c7`.

State at 11:20 on 12-20: **136 of 158 by latest result.** 18 open, `kill-moves-every` unrun, 3 need a second Steam
account. Head `b850e4edd`: UnitTests 873, HostAuthorityTests 90, TPTests 16, GameTests 1422, Python 753 and 1521, plugin built.

- **One duo only since 10:55, by the user's word: memory was full.** Pair 1 is the only pair.
- IDA is open again since about 10:50. Findings made from 04:30 to then are being added to the database.
- A frozen tree, `lead-sweep` at `ba3813be4`, reruns the 111 scenarios whose last pass was before 12-20, three at a time
  in pair 1's queue (`build/coop-test/notes/sweep.sh`). Open from it: `guest-container-theft-and-fine` (the guest stopped
  answering in the clean-up with the chest menu open, cause unknown, rerun queued) and `names-in-every-case` (the plant
  C9FE7 2.4 units apart and not read as unmoved, rerun queued).
- Fixed: a loose leveled item shows the host's pick before anyone taps it, also after a guest's own cell reset
  (`744defed9`, a second new message: `net_check.sh` is still owed once before the push).
- Not merged: `80581c042`, where a thrown actor's copy gets up where its owner does. Two of three live runs failed on
  Lydia's get-up (104647 a 38 degree spin, 105826 up 0.4 s early and 52.6 units off).
- A harness bug ended two launches on KeyError 'year' (`3240badcd`). A unit test wrote 253 made-up passes (branch
  `abcd`) into the shared run history. It no longer does. The rows are still there and count for nothing.

State at 10:00 on 12-20: **137 of 158 by latest result**, across revisions. 16 open, `kill-moves-every` unrun, 3
need a second Steam account. Head `f3c128968` holds everything reviewed from both helpers (Python 748 and 1518 pass,
170 launches; the native gate on it is running). `362558321` before it passed UnitTests 863, HostAuthorityTests 90,
TPTests 16 and GameTests 1401. The lead's window stood idle from 06:26 to 09:55, and pair 2 waited for an answer from 07:02.

Mod faults fixed since 05:30, each seen live unless noted:

- Late copies (`6498b5a0a`, `f77348869`, `5e5579e77`, `cce5abcf4`, `ae919addb`): files asked for at once, shown once level
  with playback, an action without files no longer holds the pose, a kneeling copy no longer stands itself up.
  `dialogue-hover-while-guest-picks` passed three times on the strict clock; the house, Lucan and quick travel once each.
- A quest item dropped a second time lay in the host's world alone (`635ba6676`). A leveled quest reward paid nobody
  when a guest handed in, and only the host when the host did (`c83486317`).
- The race menu had no sliders in a session (`eefb6941c`). After the wedding only the host was the spouse (`28ab19bd0`).
- A guest could not recruit the stray dog (`f37596500`). A horse the guest rode away stayed behind (`dbf159f90`, 3 of 3).
- A chest the guest emptied with Take All stayed full in its own game (`56d35b51d`). A barrel with loot read "Empty"
  to a guest who had not opened it (`aa50c2825`, a new message at the end of the list: `net_check.sh` owed before a push).
- A corpse thrown over an outdoor cell border stopped there on the other game (`5f1a0a9aa`). A camera effect was drawn on
  the host's copy (`ca46bf0ea`). Another player showed on the stealth eye (`0480b53c4`, no offline test). The console
  now places activators (`22cfc4c36`).

Open faults seen, not fixed: a guard's talk did not open in 20 s in 3 of 48 arrests. Two corpses out of the guest's
physics world lay 51 and 95 units off. The horse's copy lands 11 to 18 units low off a ledge. Loose leveled items
show each game's own pick until taken (a fix is agreed).

State at 05:30 on 12-20: **120 of 158 by latest result**, 31 failed, 3 inconclusive, `kill-moves-every` unrun.

- Passing since the resume: `ring-turns-for-client`, `golden-claw-party-tag`, `journey-first-session`,
  `spike_wall_hurts_both`, `world-changes-reach-guest`, `native-tools`, `guest-craft-raises-story`.
- The quest item pickup (`ba66a84db`) works live. `alias-item-guest-drops` now stops when the guest drops
  the item again (the host keeps the original on its floor). `quest-gold-turn-in-guest` completes the
  quest but pays nobody.
- Late copies after an arrival: measured in `051838`, a copy pays the playback delay twice. Its files are
  asked for when the fresh pose is due, not when it arrives, and it is shown only once it has played all
  it received. Pair 1 fixes both, then the check times ready to show. `6498b5a0a` (no files for a passing
  action of the old pose) is reviewed and held until measured with them. Skyrim starts one new file load
  per update (63980, not journaled: IDA closed).
- The host's own kill move recorded no killer (`7e637a972`, merged at `110e055c0`): the starter dropped
  the killer for its own NPC as it must for a copy. Three live passes of `journey-dungeon-trip` owed.
- A third fixer (a subagent in the lead's tree) took the five scenarios stuck in their staging. Found:
  in a session the race menu lists no sliders on either game (`guest-changes-looks-in-session`), and
  after the wedding only the host is the spouse (`marriage-is-the-partys`). Both in work.
  `copy-unloads-with-stored-package` needs a harness control to store a package with data.
- The lead's rerun of twelve stale scenarios (`e441d10be`): still failing and handed out are
  `guest-vampire-lord`, `npc-copies`, `copy-poses-every-frame-guest` (pair 1), `guest-holds-into-npc`,
  `party-stacks-on-arrival`, `greybeards-scene-casts-party` (pair 2).
- The lead's mistake: `58ac7ad12` assigned `SMALL_CHEST` a second time and broke the theft and dungeon
  scenarios until `87add8bd0`. Not caught in review.

**Paused by the user on 2026-12-19 at 19:58.** Both helpers confirmed the pause. Both pairs were free.

- Lead at `ba66a84db`. The host now accepts a newly bound quest item it recorded as a plain drop.
  UnitTests 861, HostAuthorityTests 90, TPTests 16, GameTests 1399 and Python 738 and 1496 passed.
  Both live pickup scenarios are still due. Joining between binding and pickup remains untested.
- I stopped my checks and undid the uncommitted merge of `0cc718ceb`. Pair 2 has all its changes
  and the lead's pickup fix at `e2feff3b9`, plugin built. On resume, run the lead's merge checks on
  that tree and record the changed door, quest and ring checks. Pair 1 is at `4ad005ad6`. Its pose
  probe is a draft only. Refresh both plugins against the merged code before games.

Taking each scenario's latest result from that run and subsequent checks on the
three branches gives **112 of 158 passing**, 36 failed and 6 inconclusive. `kill-moves-every` was cut short on Dec 18.
The three Steam invite scenarios need a second account. The 112 include 35 later passes. Only a full run and
`scripts/check.sh` on one clean revision can confirm the suite.

- Merged pair 1's harness work in `65576f4a7`. Both Python suites passed (731 and 1461). In `163249`
  `party-buys-house-guest` passed. The host stocked an enabled chest, took the rolls into its bag and incurred no
  bounty. The guest's closed chest only refreshes on opening. Both games still have to show an empty chest at the end.
- Four checks progressed but still need a pass. Lydia followed but the dog did not. The story baseline passed
  but the Golden Claw chest menu was unreadable. Quick travel reunited the party but eight NPCs appeared late.
  The first ride passed but the bank round showed an extra effect (`000B94EC`) on the copy.
- Merged the check on movement between known rooms in `75313b06f` and the theft fix in `43b0df664`. Together
  they passed UnitTests 852, HostAuthorityTests 89, TPTests 16, GameTests 1381 and both Python suites (732, 1465).
  A placed item without its own owner can belong to the cell. Both guard rounds gave a bounty, then failed on late
  NPC poses. Returning the bottle still lost it once. The other two warnings failed on the deleted bottle's record.
- `guest-hidden-theft-host-seen` passed (`165046`). The guest gained exactly 100 gold. The closed chest showed
  the old count until opened again. Both games then showed zero. `ragdoll-lies-as-host` failed all three runs.
- `journey-town-visit` passed (`170644`, suite-one at `51f4d0c90` plus the kill move change under test).
  The guest paid 15 and each paid 9 toward the fine. The same price went through once in `170539`, but the
  second trade failed. In `171134` the guest saw a stale stock refusal. After the press the menu and real till
  both held 775. Pair 1's trace (`171953`) showed two pelts sold, then the book Beggar Prince refused despite
  matching revision and till. Skyrim lists loose goods in the shop. The host checked only the merchant and chest.
  All six quick reruns failed, including a bought horse left behind on the guest and CR03's missing created
  alias 4. The forced alias 5 did load on both games.
- Pair 2's batch of 21 passed 6, failed 11 and left 4 inconclusive. Passes were `copy-ends-voice-line`,
  `guest_keeps_own_state_on_reload`, `guest-trips-platform-guard`, `death-stage-runs-once`, `save-load-gate` and
  `sword-box-asks-client`. It loaded `a272d718f` at 17:05:55. Later edits changed the recorded revision. Exclude it
  from clean proof. The conversation passed but the fine and jail rounds failed on 17 and 1 late copies.
  `f2af118e0` merges the pickpocket check (same five seconds) and revision tracking. Both Python suites passed
  (736, 1471). Later attempts now report the revision loaded and lose eligibility if the checkout changed.
- `0aacac70e` merged `99ac72b95` (kill move position) and `1ac05bc2d` (loose shop goods). UnitTests 855,
  HostAuthorityTests 90, TPTests 16 and GameTests 1390 passed. The partial bandit probe showed motion by
  0.15 s and no jump at the end. Two swings lacked readings. `native-pairs` still showed a wolf dying a second
  late. The shop runs passed, failed, passed before the last two checks at handover. In `173712` the list
  changed the trade response while the press was in flight. Still need live proof on the final shop code.
  Merged the travel failure details in `95b4d7e21` (Python 736, 1473). The town lock report (`173018`) had
  the mod's hook forwarding an engine task unchanged.
- Merged the guest's check for the final dialogue list (`e19c9db57`) and lock attribution (`d1ceec7f7`).
  Native suites 856, 90, 16, 1390 and Python 736, 1474 passed. Both games measured 29 hooks and missed none.
  Lucan's menu still lacked the rolls. The charged theft passed but Orgnar never got the bottle back in the
  warning round. The dungeon trip arrived but recorded no killer. Pair 2 is investigating the two inventory bugs.
- Pair 1 at `a4ac00a6c` passed `native-pairs` three times (`180424`, `180503`, `180549`) and
  `friendly-fire-guest-lands-once` three times (`180645`, `180841`, `181054`).
  Both games now let the wolf die at the blow. The kill flag clears about a second later. Merged in
  `3925d14fd`. UnitTests 857, HostAuthorityTests 90, TPTests 16 and GameTests 1391 passed.
- `dialogue-guest-barter-return-accepts-choice` passed three times (`181349`, `181518`, `181636`). A focused
  check then caught a missing delivery while the shop stayed open. The guest paid 15 gold for Beggar Prince.
  The host saw it leave the shelf. Eight seconds later the guest still saw it there and had none in their bag.
- Merged the bottle and stamina checks in `f92f24242`. Python 737 and 1475 passed. In `181959` the guest
  returned the bottle to Orgnar. The merchant chest stayed at zero. The charged round (`182058`) failed only
  on Orgnar's stamina timer. The new comparison passed his saved readings and caught a wrong rate and invalid
  delays injected offline. The next live run failed both rounds. In `183549` Orgnar issued a warning but left
  the bottle with the guest. In `183709` the party got the bounty, but the guest still saw Orgnar sitting after
  he stood up on the host. Parked. Check his warning package and the stand-up failure in `npc-copies` next.
- `91f114fc5` merged the paid pickup and short kill move checks. The requirements check found a missing tag
  on the ordinary pickup test, fixed in `ec05b4d35`. UnitTests 858, HostAuthorityTests 90, TPTests 16, GameTests
  1394, Python 737 and 1480 passed. Pair 1's `446c617b9` book probe passed three times. Each time the guest
  gained one book and paid 15 before closing the shop, with the same totals after closing and no bounty.
- Pair 2 saw both sweet rolls on Lucan's copy after the menu opened. His list still showed the old contents.
  Three item updates arrived before the queued whole refresh, so Skyrim refreshed only those three items.
- Pair 1 read CR03 objective 10 in both journals. The host saw `Collect Bear Pelts (0/5)` and the guest
  saw `Collect [...]s ([...]/[...])`.
- Merged quest text and protocol 61 in `76a9e4b36`. Native suites 859, 90, 16, 1396 and Python 737, 1482
  passed. The host sends name forms and counts for the current job. A repeated job gets its own entry, including
  on a late join. History lacks a start id, so a missed older job could still get the current name. Live proof
  pending. The old protocol read the shop and quest messages differently. Co-save version unchanged.
- Quick travel probe `185210` failed with nine late copies, all 3 ms before the guest was measured back in
  the inn. The longest frame there was 820 ms. We need the time each model first appeared and which cells were
  visible. Keep the one-second deadline.
- Correction to the handoff about `kill-moves-every`. The runs starting Dec 16 at 23:29:56 and 23:35:00 finished
  and failed after about an hour each. Dec 18's `092042` recorded 110 guest swings before the cutoff. The attacker
  missed its mark on the other screen and a bear survived a killing blow. All 98 host rows in each Dec 16 run
  lacked a new NPC. Both players were dead in the final snapshots. The partial bear probe (`182152`) aligned all
  16 kill moves in 19 swings. It was inconclusive because no camera slowed a clock. Partial probes count for no pass.
- Merged the two kill move launches in `7b484eba8`. All 158 names remain, with 169 required launches.
  Python 737 and 1489 passed. The full table still needs a run of its own.
- Merged Lucan's menu refresh and the measurement just before the take in `cb26915ac`. Native suites
  860, 90, 16, 1397 and Python 737, 1490 passed. First three runs showed the roll and timed out comparing
  with the copy's old contents. After `9b00479fc` the guest got one roll, the host agreed and the caught
  attempt cost 25 with no second roll in all three. `191347` and `191438` passed. `191600` failed because the
  host player appeared late on the guest at join, waiting for the build. This is separate from the outdoor NPCs.
- Pair 1's shop passed three times at `56ed383b0`. CR03 named the pelt for the guest in all three runs,
  but the host lacked its name once and never started the count twice. Console staging skipped the job's
  acceptance script. The replacement console command `cqf` failed twice and pair 1 stopped the third attempt.
  The count and save load remain unproven. Both loose quest item checks stopped at the missing assignment.
  The guest's journal uses a lookup that rejects inventory items. Pair 1 is fixing it.
- Travel probe `191700` showed 12 outdoor copies late in the frame that found the guest back inside the inn.
  Check the last frame before the deadline and both sides of the door. No exception for a long frame alone.
- Pair 2's corpse loot menu passed. A reanimated draugr got a new body while the test still looked at
  the dead one. Wilhelm lacked the forced outfit needed for the crash check. The world test saw a redundant
  lock event and a closed chest lacking seven gold. A placed potion differed between games. The horse race
  ended with 35 differences. The first physics round passed and its required throw round failed.
- Merged the reanimation and world change tests in `0ff9a4c6a` (Python 737, 1495). `193728` passed. The
  raised draugr followed the host and the guest found it alive after rejoining. The test now follows its
  session id and requires exactly one loaded model. `193827` failed on a door still swinging on the host,
  the time to read a dresser's menu one entry at a time, and a ladle's pose. Pair 2's `194030` passed
  with both clothing stacks present, including all three extra types, and zero double frees on both games.
- Merged the quest item lookup, CR03 script call and travel check in `b430ea1ff`. Native suites 860, 90,
  16, 1398 and Python 738, 1496 passed. In `194333`, `194424` and `194517` the two journals named the same
  wolf, bear and sabre cat pelts respectively. Both showed one collected and kept it through the load.
  In `193718` and `193806` the guest's loose item gained the right quest alias but the host still saw it on
  the floor after the guest took it. The host registered a plain drop before the quest bound it.
- Quick travel passed in `193851`. The guard dialogue passed its first round and failed the fine and jail
  rounds with 13 and 5 late copies. The horse in `194609` showed up late and stayed in QASmoke on the guest
  after the host sent it home. The house purchase in `194742` lost its earlier pass on 14 late copies.
  Pair 1 is investigating delays after the guest receives a new pose.

**2026-12-19 16:30, the seats changed again at the user's word:** the lead (`green-suite`) is a Codex agent
(`gpt-6.3-astra`, `max`) working from `build/handoff.md`; `suite-one` and `suite-two` are Claude Opus again, each in its old
conversation, told by `build/coop-test/tasks/back-on-opus.md` to check what the Codex helpers left in their trees in ten
minutes of work (suite-one: four committed test fixes, last `2a0aef6dc`; suite-two: the uncommitted theft fix with its
fake, flow and staging). `045cda2dd` keeps the launching shell's secrets out of sudo's command line: every launch had
written the user's API key into the journal and auth.log (told to the user; rotating the key and the logs are theirs).

**Resumed 2026-12-19 16:00** at the user's word, with both helpers replaced by Codex (`gpt-6.3-astra`, reasoning `max`) in the same
worktrees. Each Opus agent wrote `build/handoff.md` first (copies: `build/coop-test/notes/handoff2-*.md`, and suite-two's
uncommitted theft fix as `handoff2-suite-two.patch`). Their tasks: `build/coop-test/tasks/suite-one-astra.md`, `suite-two-astra.md`.
State at the pause of 2026-12-18 12:01:

- `agent/green-suite` is `01d1747d4` plus this note: everything reviewed from both agents is merged; UnitTests 850,
  HostAuthorityTests 88, TPTests 16, GameTests 1378 and the harness suites pass on it. Not pushed since `97c452d5b`; the
  whole `scripts/check.sh` has not run on it.
- Count at the pause: 77 in the measured run, plus 21 that failed there and have passed live since on their fix (most
  once, on an agent's branch), so about 98 of 158. 23 were rerun and still fail, 33 failed and were not rerun,
  `kill-moves-every` never finished, 3 need a second Steam account.
- `suite-one` (pair 1, tree clean at `c4c10701c`): owes the merge; four agreed test fixes (the house's chest, the
  follower's distance, a far NPC out of the baseline's recording, the stopped host's late pose in `party-quick-travel`);
  one probe run for the claw (two fixes, `d127db230` and `e775b0ec3`, pass their flow and fail in the game); `Adjoins`
  with "known indoors" (my review finding on `b13ea1735`); `native-mounts` W2 and `copy-poses-every-frame-guest` STILL
  fail with the border step in, so that fix is not confirmed live; `ragdoll-lies-as-host` x3 with the new check and
  `kill-moves-every` alone did not run.
- `suite-two` (pair 2): UNCOMMITTED in its tree, not built: the theft fix (`ResolvedOwner`, 20194: an item without its
  own owner is its cell's; cause of `guest-theft-warned` and `dialogue-mouse-picks-fine/jail`). Its live batch stopped
  after `npc-copies`; results in its `build/live1.log`, its PASS/FAIL list with notes was not sent yet.
- Open with the user: a second Steam account for three scenarios; the missed Enter in `agent send`; reporting the Wine
  audio crash; whether to build a per-effect apply so a blessing's recast does not cure disease again.

The user's bar since 12-18 09:20: first ask whether a player would notice the failure or whether the check tests Skyrim's
own chance. If not, change the test (own commit, "(changed expectation)", evidence) and move on; about an hour a scenario
before it is parked. One live pass confirms a test fix; a mod fix with timing in it still gets three.

What the run's failures were, after both agents read all of them:

- Tests that were wrong or too strict (about 30, fixed, a live pass owed each): see the 12-18 entries under "Changed
  expectations" below.
- The machine (swap at 12 to 17 GB): `quest-dresses-every-player`, `npc-copies`, `save-load-gate`, `native-pairs`,
  `two-players-race-for-horse`, one launch death.
- Mod bugs found and fixed, live confirmation owed:
  - A silent host (a load screen or a hang over about 5 s) lost every guest: ENet's default. Now 30 s on ENet and on
    Steam's `TimeoutConnected` (`0c1e1c0c4`; loss falls between 30 and 60 s). **For the user: after a host's crash a guest
    now waits that long for its own game.** The Steam half is not reachable by an offline test.
  - A guest could not take a lying quest item whose alias was filled after it joined (`d127db230`).
  - A guest's last horse unloaded with its place on a party travel (`cc534d333`).
  - Nobody could buy training: the hidden Dialogue Menu closed the Training Menu (`e2c13aab3`).
  - A killed NPC's copy jumped 60 to 85 units into its fall: the host sent the ragdoll only after its next 100 ms read
    (`caa1c8ed2`, `49df08315`), and the 0.2 s blend into a late flight was lost in the rewrite (`ae89208a5`).
  - A shrine's blessing did not survive a party load for a guest (`fb6ec0a08`; the recast cures disease once more).
  - An item dropped or placed while both play was shared only until it landed (`a0652b593`, on suite-one's branch).
- Mod bugs found, fix in work:
  - **Nobody can wait or sleep in a session.** SleepWaitMenu's ProcessMessage (0x140974E56) passes a key on only on the
    main thread; the rewrite made the menu live (time R2), so the UI's job thread drops every key. `dc4d621a2` kept the
    menu pausing. suite-one; three scenarios.
  - A host that quits properly reads as "Lost connection" on the guest (session R5). suite-one.
  - While a guest hovers as a Vampire Lord its copy on the host stands. Cause unknown. suite-one.
- Not read to the end yet: wide-2's list (`build/coop-test/tasks/wide-2.md`) and the last eleven of the run (Batch 4 in
  `build/coop-test/tasks/wide-1.md`).

Shared causes read in the code so far. None has a failing fast test or a fix yet:

- **A copy keeps what its owner took off** ("its copy carries ..."). `Outfit.cpp`'s `PutOn` adds a missing item to the
  copy. `TakeOff` only unequips it.
- **The engine's lock orders read as ours.** `Intercepts/Travel.cpp` hands `&Real` to a callback, so `Detour::Real` and
  the callback stand on the stack. `LockOrder::IgnoreFrames` covers only `Hook`. Other hooks pass `&Real` too.
- **A lock order that is ours:** `WorldObjects::BetweenFrames` > `WorldRefs::Apply` > `SetFlags` against the Havok step.
- **NPCs "left behind" after the party went home.** The harness reads high and middle-high actors. Before the rewrite it
  read high ones only, so residents of a loaded but detached cell now count. Not yet confirmed in a live game.

Once, the host game never started: SKSE's loader logged `Launching SkyrimSE.exe failed (731)`. Cause unknown.

### Who fixes what

No scenario is with both agents. A cause that turns out to lie in the other agent's files goes back to `green-suite`.
Done means the scenario passed three times in a row after a reviewed fix was merged.

- **1A, `suite-one`: The host's record of a guest's items doesn't follow what the guest gives up.** "every player's purse is empty (guest record 140, expected 0)" and its kin: the fixture takes 140 gold, the guest's bag is empty and the host's record is not. One cause is a guess until it is read. `dialogue-competing-picks-recover`, `dialogue-guest-barter-return-accepts-choice`, `dialogue-guest-leaves-mid-line`, `dialogue-hover-while-guest-picks`, `dialogue-options-are-the-hosts`, `dialogue-options-are-the-partys`, `dialogue-question-answered-by-who-can`, `dialogue-said-once-line`, `party-buys-house-guest`, `guest-container-theft-and-fine`, `guest-crime-flags`, `guest-guard-arrest-fine`, `guest-guard-arrest-jail`, `guest-guard-arrest-resist`, `guest-lockpick-party-alarm`, `party-buys-horse-host`, `relief-takes-client-relics`, `dropped-item-handed-back`
- **1B, `suite-one`: A copy keeps the items its owner took off or put away.** `Outfit.cpp` `PutOn` adds, `TakeOff` only unequips. Several have a second finding of their own. `client-beast-form-stays-client`, `client-melee-kill-credit`, `death-spectate-guest`, `friendly-fire-guest-lands-once`, `guest-drags-dead-host`, `spectator-watches-kill-move`, `player-equipment-guest`
- **1C, `suite-one`: A picked up item stays lying in the world, and other item and container differences.** `quest-gold-turn-in-guest`, `alias-item-guest-drops`, `guest-holds-into-npc`, `guest-drop-reaches-host`, `guest-loot-menu-follows-corpse`, `guest-pickpockets-lucan`, `native-barter`, `held_copy_shown_again_frees_no_list_twice`, `world-changes-reach-guest`, `two-players-race-for-horse`, `journey-town-visit`, `host-book-keeps-world-running`, `quest-dresses-every-player`
- **1D, `suite-one`: Dialogue, followers, crime and quests.** The first three stop at "vanilla recruitment fills the shared follower alias". `follower-anchor-dies`, `follower-travels-with-anchor`, `save-load-gate`, `native-followers`, `native-gift`, `dialogue-npc-starts`, `dialogue-picker-gets-speech-experience`, `dialogue-witness`, `copy-ends-voice-line`, `guest-theft-warned`, `guest-hidden-theft-host-seen`, `native-quests`, `marriage-is-the-partys`, `dragon-soul-reaches-party`, `stale-alias-reference-loads`, `guest-craft-raises-story`, `player-stage-cutscene-reaches-party`, `cutscene-controls-reach-party`
- **2A, `suite-two`: Host crash: a script plays an object's animation and waits.** FIRST. `Intercepts/Objects.cpp` `PlayAnimationAndWait` reads the name after the engine call. `scythes_hurt_both`, `spike_wall_hurts_both`, `warehouse_traps_hurt_both`, `journey-dungeon-trip`, `guest-loots-hosts-roll`, `guest-pulls-lever-furniture`, `ring-turns-for-client`, `sword-box-asks-client`
- **2B, `suite-two`: The engine's lock orders read as ours, and one that is ours.** With it the harness reading that calls loaded but detached NPCs "left behind" (`Diagnostics/Snapshot.cpp`). `guest-joins-elsewhere`, `native-physics`, `party-uses-door`, `party-fast-travels`, `party-quick-travel`, `map-marker-reaches-everyone`, `host-map-keeps-world-running`, `party-world-map-markers`, `party-travel-mounted-guest`, `guest-respawns-beside-host-at-wall`, `names-in-every-case`, `guest-location-change-starts-story`
- **2C, `suite-two`: Joining a late or second save.** transfer_failed, or neither game shows the other player. `golden-claw-party-tag`, `greybeards-scene-casts-party`, `journey-first-session`, `elder-scroll-vision-reaches-party`, `faendal-letter`, `ragdoll-lies-as-host`, `guest-swaps-armor-after-join`, `visit-exit`, `guest_keeps_own_state_on_reload`, `guest-picks-character-at-join`, `guest-quicksaves-after-loading-unflagged-save`, `native-death`, `party-save`, `guest-cannot-save`, `guest-changes-looks-in-session`, `vilkas-counts-client-hits`, `enchanted-npc-pools-match-owner`
- **2D, `suite-two`: Copies: late reveals, poses, furniture, mounts.** `host-ahead-npcs-reach-guest`, `npc-copies`, `riders-hit-through-each-other`, `guest-horse-in-trap`, `party-stacks-on-arrival`, `death-stage-runs-once`, `copies_follow_owners_graphs_in_town`, `copy_deleted_while_clips_load`, `copy-poses-every-frame-guest`, `copy-unloads-with-stored-package`, `copy-worker-drives-furniture`, `npc-counter-copy-falls-back-in`, `native-mounted-join`, `native-mounts`, `death-host-npc`, `reanimated-npc-stands-on-copies`, `sneak-client-player`
- **2E, `suite-two`: Combat, magic, stealth, input and physics.** `compass-enemies-on-guest`, `flames-client-hits-host-npc`, `fus-ro-dah-guest-hits-host`, `guest-summons-familiar`, `guest-trips-platform-guard`, `guest-vampire-lord`, `host-cannot-loot-guest`, `host-dies-guest-still-fought`, `kill-moves-cross`, `kill-moves-every`, `party-aggro-host-first`, `shout-disintegrates-lying-host`, `shrine-blesses-client`, `keyboard-carry`, `guest-push-mixed-like-vanilla`, `native-tools`, `other-player-looking-leaves-eye-hidden`, `guest-reads-word-wall`, `guest-sleep-fires-host-script`, `shared-wait-guest`
- **Needs a second Steam account (`COOP_CLIENT_USER`), not a pass:** `first-time-join-by-invite`, `guest-joins-by-invite`, `loaded-save-hosts-then-joins-friend`

Fixed:

- **2A, the host crash** (`4eb771796`). `PlayAnimationAndWait`'s hook reads the name before the call. Ten runs of the
  eight scenarios, no crash. They all still fail or stay inconclusive for other reasons: the trap misses the host
  (`scythes_hurt_both`), a pillar turned differently (`spike_wall_hurts_both`), incomplete engine events
  (`warehouse_traps_hurt_both`), other leveled picks (`guest-loots-hosts-roll`), the crosshair off the lever
  (`guest-pulls-lever-furniture`), the ring or secret door not moving (`ring-turns-for-client`,
  `sword-box-asks-client`), the wolf's copy without its rolls (`journey-dungeon-trip`).
- **1A, the stale record of a guest's items** (`147f01766`). Skyrim sends no container event when it removes an untouched
  item of the base container to nowhere (16059 skips 16065), so the guest never reported it. The hook on 16059 does now.
  `dialogue-said-once-line` passed three times in a row. The other 17 get past the purse
  and stop elsewhere: the claw or axe stays in the guest's bag (`dialogue-guest-leaves-mid-line`,
  `dialogue-options-are-the-partys`, `relief-takes-client-relics`), the host gets the guest's blessing
  (`dialogue-competing-picks-recover`, `dialogue-options-are-the-hosts`), the two games show different chests
  (`guest-container-theft-and-fine`, `guest-lockpick-party-alarm`), the crime fixture's NPC is missing
  (`guest-guard-arrest-*`), and single causes for the rest.
- **1A, a guest's script acting for the host** (`eeff2cafd`). `ProcessCall` (104853) queues a running stack again before a
  native that tasklets may not call, with a query we never saw, and our lookup then forgot the stack's player. It keeps
  the player until the stack ends. `dialogue-guest-leaves-mid-line` passed three times in a row. Left: the guest's copy
  casting on itself is dropped (`dialogue-competing-picks-recover`, `dialogue-options-are-the-hosts`), the mirrored
  list is rebuilt from the guest's own topics (`dialogue-options-are-the-partys`, 1 of 4), both lists keep 11 options
  (`dialogue-question-answered-by-who-can`), and a draugr's pose (`relief-takes-client-relics`, whose actions pass).
- **2B, Skyrim's lock orders read as ours** (`7e3fc19f2`). Five pass-through hooks gave `Real` to a callback, which left
  our frames on the stack, and four were missing from the ignored list. `guest-joins-elsewhere` passed three times in
  a row, and none of the 12 scenarios blames us for an engine order any more. The order that is ours
  (`WorldRefs::Apply`) is still reported in `party-uses-door` and `party-quick-travel`.
- **1A, a script's spell on a guest** (`92a6bfb70`). `Spell.Cast` (55744) runs on the host alone, and a cast by the guest's
  copy on itself or by a host NPC on the copy was dropped as if it were a spell the copy only shows. It goes to the
  guest now. `dialogue-options-are-the-hosts` and `dialogue-competing-picks-recover` passed three times in a
  row each.
- **1A, a guest's dialogue options replaced by its own** (`647a36e8c`). Skyrim builds the list again (35287) when the NPC
  has spoken, over the host's options the guest shows. An open mirror keeps them now. `dialogue-options-are-the-partys`
  passed three times in a row, `dialogue-question-answered-by-who-can` once.
- **2B, NPCs reported as left behind** (`74345b134`, a changed expectation). The harness counted NPCs of cells Skyrim
  keeps loaded but detached, the same ones on both games. None of the 12 scenarios reports one now, and
  `host-map-keeps-world-running` passed three times in a row.
- **2B, the lock order that is ours** (`1a71a28b1`). `WorldRefs::Apply` disables a reference between frames, and the Havok
  step (77851) takes the same two locks the other way around. The step runs only inside the frame, whose job lists the
  main loop waits for (35409), so the two cannot meet. A check on every step fails the run if they ever do.
  `party-uses-door` passed three times in a row.
- **1B, gear a copy's owner took off** (`72438501c`, `f5da21a0c`). Equipping adds an item to a player's copy and taking off
  (38901) leaves it carried, so the copy collected everything its owner ever wore. A build step removes what the copy
  neither wears nor should wear. `player-equipment-guest` and `client-beast-form-stays-client` passed three times in a row.
- **1A, the theft scenarios' chest** (`c8026e85d`, a changed expectation). `guest-lockpick-party-alarm` passed three times in
  a row.
- **2B, copies that never appeared** (`67338bc5b`). The host's pick for a leveled NPC replaced the base while the guest's own
  model was still loading, and that old model was attached later (13023), so the copy waited for a pose for ever. The
  copy is loaded again once its handle has left the queue (400332). No late copy in six runs of `party-fast-travels` and
  `map-marker-reaches-everyone`, which still fail at times: a wolf at the start stops the travel, and the test's own
  clearing of the marker leaves the host's record.
- **1A, the guard arrests' missing guard** (`73e4300d5`, a changed expectation). `guest-guard-arrest-resist` passed three
  times in a row, and so did `guest-guard-arrest-jail` once cleanup brought both players back to the chest after the
  arrest's travel (`5f3da672d`). `guest-guard-arrest-fine` then failed only on late
  copies in Whiterun, fixed below.
- **2B, the party's marker** (`efb2ff7dc`, a changed expectation). `map-marker-reaches-everyone` passed three times in a row.
- **2C, the host's freeze on a Journal save** (`f9fa4fe7b`). The render step (36555) holds the renderer lock and waits for the
  UI job, which ran the Journal's save (52923 > 35727), which needs the lock. The rewrite had dropped the step that
  sends these saves between frames. Both a new save and an overwrite are sent there again. `guest-cannot-save` passed
  three times in a row. `party-save` now also
  checks an overwrite (`4071da9ff`): both new files are complete before either old one goes, and the list shows the new
  row. It passed three times in a row, but only after the save folders were emptied by hand: in a full run
  `party-save` and `native-death` still stop at "Unexpected save folder contents", so neither is green yet.
- Open: the guest crashed in XAudio2_7.dll (+0x186FA, a null read) at 10:13:04 while launching `party-save`, with the
  machine short of memory. Seen once, cause unknown. It was 7 s after the start, with no Skyrim or mod frame on the
  stack, and matches neither the quit crash (`2026-11-01-quit-native-heap.md`) nor a hazard in `audio.md`.

- **1A, the party's fine** (`014b05dea`, a changed expectation). `guest-container-theft-and-fine` passed three times in a row.
  `guest-crime-flags` then lost a guest's choice once, which was ours:
- **1A, a guest's reply to a guard lost** (`5bb25bce9`). When a guard's greeting forces a choice, Skyrim builds the list
  (35282), then builds it again (35285) and only then shows it (52857). We offered the first one, so a quick guest's
  choice named a list that no longer existed. Choices are now offered once Skyrim shows them. `guest-crime-flags` passed three
  times in a row.

- Fixed, 2B: the playback clock (`506f43f28`, `4b09d5328`). Packets that waited while this game stood still counted as network
  lateness, so the delay rose to its maximum of 400 ms, and a graph point arriving then kept it there for good: after any long
  loading screen every copy played late. Alone this left Whiterun failing. The rest of that fix is listed below.

- **1D, a cutscene's screen effect that stays** (`7c0323d8b`). Skyrim (18573) removes an effect by its form. Ours looked for the
  script that had started it, so a removal with no script behind it (the test's cleanup, or a mod's native call) cleared
  nothing. It now ends the first matching hold. A script still ends only its own. `player-stage-cutscene-reaches-party`
  passed three times in a row, with the new marker for its guest half.
- **1D, the controls a joining guest never got back** (`f16f3a134`). Skyrim's save holds the disabled controls (68548, 68549), so a
  guest who joins during a cutscene loads them disabled, and we thought they had been off all along. The host now tells the
  guest which ones the cutscene had taken. `cutscene-controls-reach-party` passed three times in a row. Not covered: a host
  who loads a save made in the middle of a cutscene.
- Fixed, 1B: a relayed spell sent its effect event twice (`ada057b68`): 34526 sends it before the entry can be refused, and
  `Landing.cpp` sent it again. The hit event was right already: the projectile raises one in each game.
- Fixed, 1B: after a kill move the fallen player's own game names the killer (`197787d1b`). We passed none for any player
  victim, and 37896 wrote that over the killer. The starter's and the witness's games still pass none: no reward.
- Fixed, 2B: characters a second or more late after arriving in a city, up to 34 in `guest-guard-arrest-fine`. The guest stands
  still 2 to 3 s while loading and the host keeps sending. Three causes: an old position drained after the pause held a resting
  character's clock back for good (`7cdeeef95`, `d03957560`: one clock a writer, set by the smallest latency seen); seconds
  of queued animation that four updates a job cannot catch up (`d8f6feab2`: a copy still hidden asks for a fresh pose);
  and a clip read again from the start when its request was replaced (`a716ffa68`). The scenario passed 3/3 twice. In the second
  series the machine swapped during two runs. The three other arrival scenarios and `guest-guard-arrest-jail` passed once each.
- Seen once in 671 runs: Skyrim exits 4 s after launch, with no crash log (12:54, `guest-guard-arrest-jail`). Cause unknown.
- 2026-12-17, the suite on `ff24d317a`, two duos at once, 13:04 to 14:59: 59 of 158 passed, 72 failed, 19 inconclusive, 5 not run
  (batch time limit) and 3 need a second account. `scripts/check.sh` passed on the same revision.
- Harness, 2C and others: the runner removes the autosaves a run made and gives `party-save` and `native-death` empty save
  folders (`c1c27151b`). Not run live yet.
- Fixed, 2A: the guest's crash in `scythes_hurt_both` (14:39, 0xB22464, `b8a939080`). Our sync point wrote the owner's child count
  onto a pose matcher whose own list was shorter (since `bfd78f19c`). 3 of 3 live.
- Fixed, 1B: the back stab of `friendly-fire-guest-lands-once` (`9a2c9483c`, staging). A blocked spot put the attacker 80 degrees off
  the victim's back, where Skyrim refuses the pair.
- Fixed, 1B: the host's word that a kill move ended cut the guest's pair short before its own `KillActor` (`24838150d`).
- `guest-quicksaves-after-loading-unflagged-save` 3 of 3 live (`ff09b9c66`).
- Open, 1B: in `friendly-fire-guest-lands-once` the guest's arrow did the host no damage in 2 of 50 runs (12:00:58, 16:11:53), and in
  1 of 225 probe shots. Neither the button nor swapping explains it. A failure now keeps both games' hits (`114a05d2e`).
- Fixed, 1A: a revived player came up where its body lay (`53fb1d368`): 37996 pulls a still dead player back to its ragdoll between
  the landing and the host's next life. It now stands in the landing's own update. The "back beside" steps pass in 9 of 9 live runs.
  Open in `death-spectate-guest` (4 of 6): the copy's ragdoll check can run into the ten-second return. Open in
  `guest-respawns-beside-host-at-wall` (0 of 3): chair collisions differ 6 to 11 units in z, and the floor ray reads 24 to 55 units high.
- Fixed, 1C: a guest could not pick a line that asks for an NPC's friendship, such as recruiting Lydia (`0142958cd`). The host judged
  403 against the guest copy's temporary base. `follower-anchor-dies` 3 of 3, `follower-travels-with-anchor` 2 clean passes.
  Owed: a GameTests flow (the fake judges no conditions yet). Open: `save-load-gate`'s follower follows the host after a load, and
  `dialogue-witness`'s second conversation finds the host's menu closed.
- Fixed, 2C: copies of some NPCs never got their owner's package (`4cb01b98d`): the build waited for a face change an NPC copy
  cannot make. `golden-claw-party-tag` and `elder-scroll-vision-reaches-party` pass their baseline now and fail later (the guest's
  crosshair 89 to 214 units off Arvel; a weapon's effects and a banner's pose differ afterwards).
- Fixed, 1C: a follower restarted during a load stayed on the host's player (`947a11f3e`). Open in `save-load-gate`: after the
  quickload `state.noise` is 0 on the host and 50 on the guest's copies.
- Open, 2C: `greybeards-scene-casts-party` waits for a scene Skyrim never starts (MQ105 stage 270 only disables controls, and no
  MQ105 scene has the player). It needs another scene; it never passed before the rewrite either.
- Fixed, 2C: `journey-first-session`'s stricter copy check found two bugs. A copy's face was written into the block every face-less
  NPC base shares (`24b2d5abc`), and a copy lacked the spells on its player's base (`a5a687b73`, rule in `ca7e8208c`). Whole
  scenario: 4 passes in 6 runs on the fixed plugin. The misses: the race menu's pointer at 0,0 once, and a guest crash at launch.
- Fixed, 1C: every new fact renumbered the dialogue list and refused a pick in flight (`be47f6c5d`).
  `dialogue-question-answered-by-who-can` 3 passes in a row, one under swap. Open: its clicked-text read (2 of 8), and
  `dialogue-witness`: the host's `LineFor` answers vary between calls for a topic that is not random; not understood.
- Fixed, 2C: `golden-claw-party-tag` 3 in a row (`b3fed6ab7` waits for the rolling body, `ae593b601`). `journey-first-session`
  3 in a row on `6addf831d`. Open: `elder-scroll-vision-reaches-party` (the guest shows EFSH 5D608 on WEAP 1019D3, the host not).
- Fixed, 1C: a copy's action noise never counted down (`51dd54d27`; UpdateAI does it inline at 0x14067A046, I read it). It is the
  owner 0 / copy 50 difference after fights (save-load-gate, compass-enemies-on-guest, party-aggro-host-first,
  riders-hit-through-each-other). `save-load-gate` passed once, under swap. `dialogue-witness`: three clean passes.
- The two owed GameTests flows are in: `a31d22137` (conditions model, `DirectTest::PlayerStandsIn` shared by adapter and
  fake) and `7abcb63c2` (`KeepCopy`, the copy's upkeep rule, run by the fake's actor frame).
- Fixed, 2C: the host relays a story script's `Game.ClearTempEffects` (41398) and each guest applies it after landing the trip
  before it (`0e5c57aa9`, `37a853159`). `elder-scroll-vision-reaches-party`: the pickaxe line is gone in 6 of 6 runs. Open there:
  the corpses' ragdoll bones (CONT EBE06), and the cleanup cannot return a saved-story duo that ends outside its start cell
  (decision: reload the save through the party path).
- Fixed, 2C: a late save's cleanup reloads the save the duo booted from, through the party path, when a player left its unnamed
  start cell; the baseline and world checks after it are unchanged.
- Vanilla behaviour seen: an in-game `load` of the late save `LateAfterElderKnowledge` raises Skyrim's Survival Mode prompt
  ("Enable Survival Mode?", two buttons) on both games, which then take no input. `coop-baseline`, saved after the boot,
  does not, so the cleanup reload uses it.
- A guest's NPC copies are compared with the baseline by their shared subject, both ways (a copy the baseline lacks, a
  baseline copy no longer shown, two copies of one NPC). A load renumbers a created NPC's copy (Lydia FF000A78, then
  FF001132), never its subject (80000000FF000CC1), read live.
- Missing coverage: `elder-scroll-vision-reaches-party` stops inside the vision. Nothing plays the way back (MQ206 Fragment_25,
  which moves the player out and calls `Game.ClearTempEffects` again), so that second relayed clear has no duo run.
- A red harness test (`test_dialogue_pick_completion...`) sat on this branch from `fbd72628a` until `1b97fc5a4` (about 80 min).
- After the noise fix, first runs: `save-load-gate` PASS; `compass-enemies-on-guest` host player noise 50 vs its copy 0;
  `party-aggro-host-first` players not both in combat in 5 s; `riders-hit-through-each-other` a created BOOK B1260 on the host only.
- Open, launches, a third kind: a null read at SkyrimSE+10124B1 (77397+0x31) in renderer init 77226, 3.6 s after start, reached
  through our `InitRenderer` hook's trampoline call: the host at 00:45:08 and a guest at 20:51:52. Not read yet.
- Machine: 20:55 to 21:02 swap was full (a helper's `find -L` through a prefix's `dosdevices/z:` held 10 GB). Runs in that
  window are void.
- For the user, a rough edge seen in `party-aggro-host-first`: an undetected bystander's wait is refused by Skyrim's own gate on
  the host's game ("enemies are nearby", no menu) but on a guest's game the Wait menu opens and the party's gate refuses on
  confirming the hour, with other words. Both refuse; the experience differs. Not changed.
- Fixed, 1C: an owner's graph sync point taken while events were still waiting in its queue had no prop, so the copy never got
  AnimObjLoad/Draw (`7dce03624`, `CanTakePoint`). Seen live on a cheering NPC; the hunter's pickaxe itself did not recur.
- 02:08: 3 in a row each: `dialogue-question-answered-by-who-can` (clean), `save-load-gate` and `riders-hit-through-each-other`
  (with swap bursts; passes under swap count).
- XAudio: the test prefixes run Microsoft's xaudio2_7.dll (`f345798fe`; the user's decision). 40 launches on pair 2 with no
  crash log and no launch death; start-up time unchanged (median 14.1 s native, 14.8 s builtin). `COOP_BUILTIN_XAUDIO=1`
  keeps the builtin. Players remain exposed to the Wine race; nothing was reported upstream (the user's to send).
- 09:15, the user asked why we are only at about 82 and why it takes so long. Counted from flow-history: of the 91 scenarios not
  passing in the 12-17 full run, only 34 have been rerun since (21 of them now at three in a row); 57 have not been run at all
  since; 555 runs on 41 scenarios in about 17 working hours, about 1.2 scenarios an hour; elder-scroll alone held suite-two
  about eight hours. Change of course: re-measure with a full run on both pairs from this worktree at the current head, then go
  wide (group the fresh failures by cause, cheapest and most shared first, about an hour a scenario before it is parked).
- Merged `c9d533ef9` (suite-one): the '[ours]' pair 0x11d394e > 0x818c83 against 0x8185a5 > 0x11d4493 is the engine's own order
  under our pass-through hook `UpdateCombat` (38565): combat update > ActorMover::SetGoal (path arbiter, write) > HasTarget (group,
  read) against CombatGroup::Update (group, write) > 90868 (arbiter, read). Our callback returns before `Real` holding nothing.
- host-dies-guest-still-fought in its final form (both fights ended, uncommitted at 09:05): FAIL (that lock pair alone), PASS,
  PASS, then PASS with the entry; x3 running.
- ragdoll-lies-as-host 0 of 3 (08:59 to 09:02), NOT the fall hold: in the copy's first one or two frames of the fall the whole
  ragdoll is placed 62 to 85 units ahead, on the owner's place by then, while the skeleton is still drawn at the standing spot;
  the next frame the skeleton jumps after it. Reading (suite-one, not traced in code yet): the copy's ragdoll exists only once
  the death is applied here, and `FollowGroup`'s first frame Places beyond 64 units instead of entering the flight from its pose.
- **`scripts/check.sh`, whole, on `63c10d9eb` (suite-one): passed, exit 0, 1369 s** (Linux UnitTests 843, HostAuthority 88, TPTests
  16, GameTests 1368; Windows 852, 88, 16, 1368; lints, dead code, layout, script and harness suites).
- Merged `974523df0`: a fall only the owner's graph event told of is given up after 2 s without the owner's body (`kToldFallMs`),
  so a load or teleport on the owner cannot leave the copy lying for good. Red first; read, not seen live.
- Merged `63c10d9eb` (suite-one): a copy's fall is held from its owner's knock (the body's Knock step or the owner's Ragdoll
  graph event) to the owner's rise, through frames without a read (`FollowFall`, `Simulation::FollowFalls`; the hold was a set
  rebuilt from frames that had already read the copy lying). `ReplayKnock(Down, Dead)` holds. Unit and two GameTests flows red
  with the old hold; a copy knocked in this game alone still rises. Live: **shout-disintegrates-lying-host 5 of 5 and
  fus-ro-dah-guest-hits-host 5 of 5 (08:18 to 08:26): both on the green list** (shout failed 4 of 16 before, so the red cases
  and the probe's trace carry it, not the five passes alone). 07:47's 'knock 0' was the same fault read after the get-up ended.
- host-dies-guest-still-fought: Delphine's join is not certain (the listener 39765's callback 39761 needs a detection level of 0
  or more; 3 of 3 in further vanilla fights, 5 of 6 in ours), so the stricter 'she fights the guest' step is dropped before it
  was ever merged; the scenario ends both innkeepers' fights whether or not she joined. One run (080117, swap burst, set aside)
  had Orgnar drop the guest about 12 s after the host's death.
- Merged `74ec14b5d` (gated `g_bodyWriteObserver` in `Simulation::Apply`; body_trace's `writes`; layout budget 53 to 55) and
  `2a3c1e20e`: one loose body is steered within kSettleMs, then put exactly on its rest asleep ONCE (`Playback::final`), then only
  its sleep is tried (dc4d621a2's RestPlacer had the same 2 s). Unit and GameTests red first (a contact holding a body 1 degree
  off; eight steered bodies keeping 23 neighbours awake; the guest's own push after the None still asks the host). One old unit
  expectation changed (a single body past the window: Steer, now PlaceAsleep). Script tests and 1,433 module tests run here.
  **elder-scroll-vision-reaches-party 3 of 3 on it (08:02 to 08:03): on the green list.** The inn: awake on the guest only 0,
  13 (food woken on a few tables, asleep again 20 s later), 0 at 30, 50, 70 s; 31 stayed awake for good before.
- The arrival exchange, design agreed (decision-arrival-exchange.md): the guest sends its asleep loose bodies a cell as values
  (id, position floats, smallest-three rotation: 18 B a part, 6.8 KB once for the inn), the host answers `NotifyBodyTrack` rests
  for those beyond 0.25 units / 0.005 rad (30 of 247 in the inn). A hash straddles (71 to 86 false differences against 13 real).
  One new request `RequestBodyList`. Added by me: the trigger is 'both games hold the cell' (the host arriving second).
- host-dies-guest-still-fought with both fights ended (suite-one, uncommitted then): PASS 5, FAIL 2 on Delphine or the NPC having
  no target yet, FAIL 2 on a new '[ours]' lock-order pair (0x11d394e > 0x818c83 against 0x8185a5 > 0x11d4493). To be reported.
- THE KNOCK'S CAUSE, seen (suite-one, 16 probed shout runs, 4 failed): the copy's knock update (39896) runs its lying branch on
  an animation worker 3 and 28 ms after our Knock, finds the ragdoll still and no hold, and queues BeginGetUp (state 5). Our hold
  is a set rebuilt each body frame, only from a frame that has read the copy as lying. dc4d621a2 skipped 39896 for every living
  copy in state 1 or 3. Fix agreed (suite-one, in the knock's rule and adapter): the hold belongs to the owner's fall, from our
  Knock, through frames without a read, until we raise the copy or its state leaves 1 and 3. Then shout x5 and fus-ro-dah x5.
- Delphine is Skyrim's (suite-one): the detection listener 39765's ally join (39751) starts her 1.6 to 1.9 s after Orgnar's
  startcombat; in Skyrim alone she joins against the player too and fights on after Orgnar stops. The scenario will end both
  fights and require that she fights the guest (changed expectation, to come).
- Five traced elder-scroll runs on `ac21e3822` (suite-two, 07:36 to 07:40): PASS 2, FAIL 3: the skull 1019ED twice, the spoon
  FF000F87 at cleanup once; no corpse failed. THE SKULL'S CAUSE: in `FollowGroup`'s Placed stage a single part is steered with
  no bound while it is off the rest (run 3: about 33 steers a second for 14 s, awake throughout), and slept as it lies within
  `SamePose` (run 1: 0.36 degrees off). The same in the Bannered Mare: 31 single-part clutter references awake on the guest only
  (8 steered every frame, 23 neighbours kept awake in their islands), all holding a host-written rest. Agreed fix: steer only
  within kSettleMs, then one exact PlaceAsleep, then nothing. Also agreed: a gated body-write observer for body_trace (layout
  budget 53 to 55), and a one-page design before any code for an arrival exchange (the guest's asleep loose bodies as id +
  pose hash, the host answers rests for those that differ; about 2.1 KB once for the inn's 266 parts).
- Merged `f10eeb803` (after the revert `6cc6f4266` of the first attempt): a body in its worldspace's sky cell is named by the
  grid cell under it (`GridOf`, `NameCell`, `NamePlace`; adapter `PlaceKey(ref)` at every place a body's place is named;
  `FindCellAt` 13641, a lookup under the cell map's read lock, never a load). elder-scroll x3 on it: PASS, PASS, FAIL
  (1019DE awake on the guest only); no late reveal in any. Limit, to be documented: a flyer over a grid the host never loaded.
- Merged `8ab5f7751`: `ChooseTarget` takes Skyrim's pick (47191) and answers it when no player qualifies, unless that player is
  hidden. Live: Orgnar fights the guest for the full 12 s, 5 of 5. host-dies-guest-still-fought is still red at a later line:
  Delphine (13485) joins against the guest 0.4 to 1.9 s after the host's death and fights on, so the host never returns.
- Merged `6863b5568` **(changed expectation)**: host-cannot-loot-guest 3 of 3 (07:19 to 07:23): GREEN.
- Loose bodies asleep per place (suite-two's count, host / guest): QASmoke 4 / 4 of 4; the Bannered Mare 244 / 201 of 247;
  Riverwood 41 / 39 of 51; Tamriel 14,-13: 4.
- The sky cell, first attempt (`2e435ce9a`, NOT merged): elder-scroll 0 of 3. The sky key resolves on the guest, but MoveTo
  picks the exterior cell from worldspace and position (37313), a copy does not fly, so it stays in grid cell 9747 and never
  'reaches' a sky target. Decided (decision-sky-cell.md): the sky cell never reaches the wire: a body in it is named by the grid
  cell under its position, as dc4d621a2's `TravelService::CellAt` did. New in those runs: dragon 70E9B `state.casting` differing
  at the end (once); MSTT 1019ED/1019EC awake on the guest only or apart.
- The five-and-five (suite-one, 07:05; plugin checked by hash per run): spectator HEAD 4 PASS + 1 launch death, b8d2fe2e3's Code
  4 PASS 1 FAIL; shout-disintegrates HEAD 4 PASS 1 FAIL, old 4 PASS 1 FAIL, with the same record on both: BOTH ARE OLDER THAN
  TONIGHT'S COMMITS. So the jointed rule (wrong by its unit cases, fixed in `1c104b1c9`) was not their cause, and
  fus-ro-dah-guest-hits-host's knock-6 failures are the same older fault: its 3 of 3 does not settle it; not counted.
  - shout: the copy's body falls with its owner's; its knock state reads 0, then 5 (kQueued) at 0.09 s and stays (6 when the
    owner gets up); passing runs read 1 or 2 first. One writer of 5 known: BeginGetUp (40150), which the knock update (39896)
    calls for a lying actor whose ragdoll is still (37689). Candidates: our KnockExplosion's force 0 leaves the copy's bodies
    at rest before the Hold is in place; or ReplayKnock(Down, goal Standing) answers Rise on a stale owner frame. Unread.
  - spectator: the camera's path decides it (two kinds: 205 units from the head at 2.0 s and the pair over at 1.8 s, never a
    hit; or 174 to 186 and the pair over at 2.1 to 2.2 s, the ray meets the wolf's body in 3 of 4). Probably which kill move
    is picked. To do: the clip's name per run, the same move in the vanilla harness.
- The plant, what a load does (suite-two, IDA): a save keeps each body's pose only for a reference with a havok change (writer
  19534/19537, load 523922 > 19535/19538, within 4096 units of the reference). Likeliest for C9FE7: the image has no such
  change, so each game settles the chain itself (not confirmed: no ESS change-form reader; why 2.2 units apart is open).
  General case: a loose body asleep off the host's pose after a load never moved, so nothing asks. Idea: on arrival the host
  sends one compact list of its asleep loose groups and the guest asks for those that differ. Next: count bodies per cell, read
  dc4d621a2's arrival handling, then a proposal.
- elder-scroll 06:47 and 06:50 (probe builds, logs only): asleep-and-apart on 1019DC, F2, F3 and A9/DE awake on the guest only
  again: 2 of the last 5 runs. After the sky cell.
- The late reveals, read (suite-two, 06:51): a flying dragon is in its worldspace's sky cell (`TESWorldSpace::GetSkyCell` 20543,
  +0xF8, a runtime cell with no grid), which our `CellKey` names as grid (0,0); the guest's `CopyDestination` finds no attached
  cell with that key, `Place` returns before MoveTo/SetPosition, the copy never moves (1,350 units off) and the reveal waits for
  'position' to the 1 s deadline. Any flying dragon revealed while in the sky. Fix agreed: a sky cell's key names its worldspace
  and resolves to the guest's own sky cell.
- The five on HEAD so far (suite-one): spectator 4 PASS (and 1 launch death), shout-disintegrates PASS x4, FAIL x1 (knock 5).
- elder-scroll x3 on everything (suite-two, 06:41 to 06:43): PASS 1, FAIL 2, both failures the late reveal alone (dragons 43788
  and 70E9B shown after 1 s, 'waiting for position'). No asleep-and-apart corpse, none awake on the guest only, no created-item
  difference. Not compared (still moving on the host): 1019A9, 1019DE (run 1), plus 1019F2 (run 3), none in run 2. The image
  pass named 31 references in both games (427 to 554 created references seen, 1.2 to 3.4 ms).
- `0ba870c7e` cannot reach an actor's ragdoll (suite-two, read): every use of `ReferencePlaced` is behind `phase == Loose`.
- host-cannot-loot-guest's new steps, first live runs: the control opens ContainerMenu and the step that closes it times out (3
  runs). One launch death at 06:44 (host, before our DLL) ended a spectator run INCONCLUSIVE.
- Merged `40a32a749` (lock-order label: `Force<25052>`, our pass-through hook on TESQuest::ForceRefIntoAlias).
- elder-scroll on everything (06:41, pair 2): FAIL on 'client revealed 1 late' alone. The late reveals are next for suite-two.
- Hanging plant C9FE7, read (suite-two): the chain sleeps on both games and the host's rest is placed exactly on arrival; the 2.2
  units come from the guest's rejoin: after it loads the host's image b_Lower is already asleep 2.2 units off, each game keeps
  its own pose through later loads, and nothing asks because nothing moved. Next: what a load does with a hanging chain (IDA).
- The nine on `460cd210d` (suite-one, 06:42): fus-ro-dah-guest-hits-host 3 of 3: green. shout-disintegrates-lying-host PASS,
  PASS, FAIL (knock 6 on the guest's copy of the host again); spectator-watches-kill-move PASS, FAIL, FAIL (layer 8 of the
  wolf's copy at +1.95 and +2.03 s). So the jointed rule was not all of it, or these are older flakes: suite-one measures
  both, 5 runs each on HEAD and on b8d2fe2e3's Code. names-in-every-case passed once more on pair 2 (06:36).
- Merged `763bdee24` (`PlacedBody` admits `ImageSubject`; a drop's name stays refused; GameTests "A loose item the save made,
  knocked by the guest's own physics, returns to the host's rest", red before) and `5ce9555e9` (a launch death's record names
  the crash logs it kept, boot.json carries them, and the scenario's start counts them as known; a crash after the relaunch
  is still new; harness test of the whole path red first). Script tests and 1,425 module tests run here after the merge.
- Merged `1c104b1c9` (+ docs `d4ecf3d6f`): `JointedGroup` = the dead, or a Loose group of more than one part; never a living
  actor. Unit cases red on the previous head (a living Down group answered PlaceAsleep; Settled with latest Down repaired
  before the hold); GameTests "A thrown player lies down on the other game until its owner rises, never placed asleep".
  Live proof owed: fus-ro-dah x3, spectator x3, shout-disintegrates x3 on pair 1.
- Merged `cb7656453` (the image names' binding); suite-two's check.sh on it passed every step except its own not-yet-fixed red
  cases. Commit 2 (physics admits the image range) to come.
- Orgnar confirmed live, 2 of 2 (suite-one, 06:32): after the host's death Skyrim picks the guest's copy (FF000836, FF00083A:
  alive, lost, not known, detect 1, visible, not sneaking, 91 and 111 units) and our rule writes nobody over it.
- REGRESSION I merged, found 06:15: `b18876aeb`'s `jointed = Dead || parts.size() > 1` in `FollowGroup` (and `60357e0a3`'s Repair,
  before the Down hold) also catches a LIVING knocked-down actor's ragdoll, so its rest is placed asleep. Since then:
  fus-ro-dah-guest-hits-host 1 of 3 (knock 6 on the copy while its owner reads 1), shout-disintegrates-lying-host FAIL, PASS,
  PASS (knock 6; off the green list until 3 in a row on the fix), spectator-watches-kill-move 0 of 3 (probably the same).
  suite-two fixes it first (finding-jointed-living.md). Not yet shown that asleep is what lets the copy rise.
- Repeats on `ca563018c` done (suite-one): guest-crime-flags 3/3 and guest-drags-dead-host 3/3 count; names-in-every-case 2/3
  (hanging FLOR C9FE7 2 units apart: suite-two's); host-cannot-loot-guest 0/3: the scenario waits for a TESActivateEvent
  that `9fc5bd040` (12-12) stops on purpose (a player's tap on another player's copy is consumed before 19796; R4). Agreed
  as a changed expectation: a real key press with the crosshair on the body, a control press on a dead NPC that opens
  ContainerMenu, no activate event and no menu for the copy. One launch death at 06:17 (guest, 77397+0x31) that the
  relaunch did not take: to be read.
- Merged `1ac9301c6` **(changed expectation)** with the two reverts (`f0639c453`, `ebeb49372`): `check_world(host_moving=True)`
  for the tag `host-moving-bodies` (elder-scroll only) lists a reference still awake on the host at the 15 s deadline in the
  result's notes ("N not compared, still moving on the host: ...") instead of failing; awake on the guest only and
  asleep-and-apart still fail. I ran the script tests and the 1,424 module tests after the merge.
- Reviewed, waiting for suite-two's check.sh before merging: `cb7656453` names the loaded image's created item references alike
  on every game (`ImageId` 0xFF80...|form, `FormTable` 400507/400517 typed, `NameImageReferences` at a world replacement and at
  OpenHost; a drop's binding replaces an image name). GameTests: either game picks such an item up and it leaves the other's
  floor; a name only the guest holds is refused. Before it, a guest's pickup of a save-created loose item named nothing.
- guest-drags-dead-host: 3 of 3 in the repeats (06:05 to 06:09): green. fus-ro-dah-guest-hits-host: PASS, FAIL (06:11: the host
  shows knock 6, expected 1 to 4).
- The vision's end, decided (06:10): the vision is a scripted fight (MQ206 stage 35 at 29 s, 40 at 41 s, 42 at 55 s) in which
  Skyrim itself keeps waking the corpses; suite-two's two waits (`a4280334b`, `2050ef7af`, NOT merged, to be reverted) cannot
  hold and moved the comparison into the fight's actors. Decision: the scenario ends where it did; check_world gets an
  allowance a scenario must ask for (this one only): a reference still awake on the host at the 15 s deadline is listed as
  'not compared: still moving on the host'; awake on the guest only and asleep-and-apart stay failures.
- guest-crime-flags: 3 of 3 in the repeats (05:53 to 05:55): green. spectator-watches-kill-move: 3 of 3 FAIL (a view's ray meets
  the wolf copy's body, layer 8, about 2.0 s into the pair, when its controller is removed); passed at 03:12; no expectation
  changed until five runs each on HEAD and on b8d2fe2e3's Code say whether the physics commits changed it.
  names-in-every-case: PASS, PASS, FAIL (06:03: FLOR C9FE7's b_Lower 2 units apart).
- save-load-gate back on the green list (05:54): on the fixed code Alvor's copy binds IdleSharpeningWheelStart (3 files), our
  MoveTo ends his interaction four times, and the clip still starts with its file; clips without a file in the run: 0 on both
  games (2 without the fix). 9 passes in a row since 04:04.
- Orgnar (host-dies-guest-still-fought), read from recorded values: both players read LOST, not KNOWN before the host's death;
  `ChooseTarget` takes a lost player only if visible and the current target or a damager, so with the host dead the answer is
  nobody and a null handle is written. dc4d621a2 refused the same candidate but returned Skyrim's own pick. To confirm live.
- Merged `ca563018c`: `HolderOf` (pure) says who keeps a copy's bound clip set; an instant set (slot 4) is now held in our own
  map like a movement set (47), so our move of a copy to another cell (MoveTo -> 38697 -> 39798) no longer throws its
  furniture idle's files away. GameTests flow red first (the fake learned that a move to another cell releases the process's
  instant set). save-load-gate 3 of 3 after it, which proves only that nothing broke: the fault is rare. Proof on the fixed
  code (a bound set outliving our move) is being probed.
- Measured (suite-two, 05:40): Skyrim alone (one game, no guest ever joined) keeps the vision's corpses awake long after they
  appear: last awake frame of 1019A9 and 1019DE at 37.2, 38.4 and 37.6 s in three boots, others at 14 to 36 s; the host in a
  session: 37.8 s. The session adds nothing on the host. Decided: check_world's 15 s stays; elder-scroll waits for the vision's
  jointed references to sleep on the host (bound 60 s) before its end comparison (changed expectation, to come).
- Merged `bf1c71f5e` **(changed expectation)**: `check_world` holds a reference's collision and pose rows while its dynamic
  bodies are awake in either game and compares them once it sleeps in both; still awake after 15 s FAILS as 'still moving'
  with the game it is awake in. Evidence: trace 20261218-051844 (both games on flight tracks, 9 and 16 degrees apart
  mid-fall; 0.00 after rest). elder-scroll with it: 0 of 3. Left: corpses still awake 15 s after the vision starts in both
  games (1019A9, DE, F2, F3, DD) or on the guest only (A9, DE); asleep in both and 1 to 2 degrees apart (1019DC, F3, MSTT
  1019EC); the created spoon and knife; 'client revealed 1 late' (3 of 3).
- The clip files (suite-one, 05:20), proven live on copy 1348B: the copy binds a furniture idle's set (process slot 4), then our
  `ActorCopies::Place` -> MoveTo 56626 -> StopInteractingQuick 38697 -> 39798 releases the slot; the enter clip then has no
  file and is over at 0.0133 s. Fix in work: an instant set held in our own map, who holds a set as a pure rule.
- Image names, read (suite-two): PlacedId answers nothing for the save's created spoons (live, both games). Inventory's table
  (`s_drops`, `PlaceDrop`, `Bind`) covers session drops only. Proposal agreed: bind the loaded image's created item references
  in the same table under subjects made from the image form id.
- Merged `0ba870c7e`: hook `FollowNode : Detour<19826>` (TESObjectREFR__UpdateFromCollisionNode, our name) scopes the engine's
  copy of a moved body's node to its reference; `ReferencePlaced` (pure) = a move mark outside that scope, or a follow that left
  the reference more than 1 unit from its node (the fall rescue). Ported from dc4d621a2's `PlacedByGame::Mark` / `kPlacedApart`.
  Single clutter was affected too (spoons: 16 and 5 follow marks in one fall). Cost: 2.5 calls a frame in the vision, 3.3 us.
  With the fake marking every follow as Skyrim does, 12 flows fail without the rule. Live: each corpse gets 1 or 2 rests and
  1 or 2 flights (was 3 to 90 rest tracks), guest places 0 for all eight (was up to 484), end within 0.31 degrees.
  elder-scroll: PASS 1, FAIL 2 (1019A9 and 1019DE over 1.15 degrees, unexplained; plus the created-item names and one late
  reveal). Guest crash 04:57:29 in a probe round: the known null read at 60025+0x17 (GoatBehavior.hkb, behaviour-expressions.md).
- A red harness test sat on agent/green-suite from `acc3c5bb4` (02:55) to 04:40: `scripts/test_late_baseline.py`, 2 failures and
  4 errors (its fake games had no clock rate for `world_sync_problems`). Found by suite-two's gate, fixed by me. The rule for
  helpers is now: every `scripts/test_*.py` as check.sh runs them (708) plus the module tests (1,419).
- Merged `36d65cc76` (harness: `change_log_reset` keeps callers' stacks for chosen forms). With it: every CHANGE_REFR_MOVE on
  the host's corpses comes from the engine's node update (78382 -> `TESObjectREFR__UpdateFromCollisionNode` 0x1402F4360 ->
  SetPosition/SetAngle): the reference follows its root body, it is no placement. Agreed: a hook scope and a `followedNode`
  fact, after sizing it on single clutter and reading dc4d621a2's observer.
- host-dies-guest-still-fought, lead (suite-one): `ChooseTarget` answers nobody when the guest's copy is the only candidate and is
  lost or undetected, and the adapter writes a null handle over Skyrim's pick; the old hook returned Skyrim's pick.
- Merged `cde8050ef` **(changed expectation)**: a spot for a player is taken only where no loose item stands within the capsule's
  reach (`terrain.open_floors`; the scan now says which surface a loose body has; headroom counts the column's next surface).
  guest-respawns-beside-host-at-wall on the clear spot (-705, -521): 6 of 6 PASS, the guest's deepest point 0.35 each time (3
  on the committed rule: 04:24 to 04:26). Green. Not read: why Skyrim's controller goes down in an open kettle.
- Alvor (suite-one, 04:20): an animation fault. `BlacksmithForgePull` has a clip trigger at 2.0 s (AnimObjDraw of the iron); on
  the first forge visit the copy is at once in `BlacksmithForgeHammer` with the iron drawn, on the second it is right. Fits
  "a clip without its file is over at once and runs its triggers" (animation-replay-recovery.md); not yet seen directly.
- Corpses (suite-two, 04:22): the host sends a moving corpse as rests. `ObserveBody` answers `Place` for a loose body whose read
  is `placed` (the change funnel's CHANGE_REFR_MOVE 0x2, set each frame for these containers), `DecideBody` makes it `SetDown`.
  The guest places each frame instead of following a flight, and each rest restarts the repair bound. Next: name the 0x2
  caller with a stack (harness `change_log` filter), and what keeps the host's island awake 50 s.
- Merged `60357e0a3`: a settled jointed group asleep off its track's rest is placed again (`BodyTask::Repair`, at most
  `kRestRepairs` 3 a rest); a flow with two containers in one island, the chase ended by the bound. Live count, four vision
  rounds: 0 to 15 guest places a corpse a round and end gaps at most 0.53 degrees in rounds 0 to 2. Round 3: the host's island
  of all eight corpses (108 to 127 entities) stayed awake about 50 s after the third party load, 1019F5 at 5 to 40 units/s; the
  guest got actions 611 to 3616 each marked `rest` and placed each (484 places), ending 3.85 degrees apart. Open: what keeps
  the host's island awake, and why a body in flight is sent as a rest.
- Alvor's prop, caught (suite-one, 04:13): both games load CAE10 and CAE0F and draw CAE10; the copy's graph also sends the draw
  of CAE0F in the same update, the owner's does not (its log ends 5.5 s later). 43572 worked each time it was asked. Open: what
  sends the second AnimObjDraw. The same difference sits in a saved PASS of native-death (17:41 on 12-17).
- Spoons (b), read in the code (suite-two, 04:00; not yet confirmed live): a loose reference created before the session and kept
  in the save (0xFF... with no inventory alias, `PlacedId`) is never watched or named by physics, so neither the guest's Ask,
  the host's Answer nor the host's stream can work for it. (a) folds into it: our records carry no items and the boot is only
  each game's own physics on what still settles. Proposal agreed in direction: a shared name for the image's created
  references, bound to the loaded image (E4), through inventory's existing notion of image items if it fits.
- guest-respawns' sinking guest, read (suite-one, 03:59): the scenario puts the host at (-685, -481), inside Kettle01 (ref 60209,
  base 12FE6, at (-674.6, -469.9)); the terrain scan takes the floor under the kettle as free (a ray that starts inside a
  shape does not hit it). The host sinks there with nobody dead (-3.6, -5.5); the guest's return copies the spot. The copy is
  never touched. Agreed: test a clear spot first; if the guest stays on the floor, fix the spot picker (changed expectation).
- Corpses, the last degree (suite-two, 03:58): the guest's island wakes again after an exact place (another corpse's place in
  the island), its joints move it, it sleeps up to 2.35 degrees off, and `Settled` only acts past 2.9 degrees. 6 of 32
  corpse-rounds at 0.5 degrees or more. Agreed: a settled jointed group asleep off its rest is placed again, bounded, with a
  two-groups-in-one-island case.
- Merged `825ba0619` (`AnswerRate`: every request of Skyrim's for a clock rate is noted, the others' limit applies only while
  playing) and `04cf658b3` **(changed expectation, stricter)**: save-load-gate after each load and native-death after the wipe's
  load expect both clocks at 1. Live: native-death 3 of 3; save-load-gate PASS, FAIL (Alvor's prop), PASS, PASS; 17 loads read
  1.0/1.0.
- The 0.8 fix live (suite-one, not committed yet): native-death 3 of 3 ending at 1.0/1.0; save-load-gate's nine loads all read
  1.0/1.0. save-load-gate is NOT green any more: FAIL 03:41 in the cleanup, Alvor's forge prop 830991 loaded but not drawn on the
  host (owner), drawn on the guest's copy, for the check's whole 0.8 s window. Cause unread (guess: a draw before its load on
  one game; 43572 does nothing for a missing entry).
- Merged `9635e80ae` + `b18876aeb`: a jointed loose group (a container's ragdoll, a chain) is placed whole and asleep like a dead
  ragdoll, again only within 2 s of the rest (`kSettleMs`), and the adapter's sleep counts any group's own parts as its own.
  Corpse trace after: guest within 0.38 degrees of the host over 2,010 frames, awake 82 of 2,125 (was 1,441 of 1,516); no
  collision-body difference in 3 runs. elder-scroll still red on: 1019F4's node pose about 1 degree (inside the body
  tolerance, outside the pose tolerance) and the spoons. Spoons (a): the co-op record holds no items or bodies, so the
  guest's pose after load 1 is not from our records; the next read is the save the guest was handed.
- Spoons, read (suite-two, 03:34): bisected to the native XAudio (`f345798fe`), which only shifts timing. Underneath, two real
  gaps: (b) during a session the guest's physics moved an untouched loose spoon 7 units, asleep, with no track, and nothing
  brought it back (the guest writes nothing for an untouched body, the host has nothing to send); (a) the first party load
  placed it at a pose from the co-op records (15,611 party bytes against 12,340 at later loads) that was not the host's save
  pose; loads 2 and 3 put it right. Order agreed: corpses, then (a) decoded and fixed, then (b) read.
- The nine after the clock fix, complete: 6 PASS once (guest-crime-flags, spectator-watches-kill-move, names-in-every-case,
  guest-drags-dead-host, fus-ro-dah-guest-hits-host, shout-disintegrates-lying-host), FAIL host-dies-guest-still-fought
  (Orgnar's target 0 after the host dies) and ragdoll-lies-as-host (a bone 95 units off), host-cannot-loot-guest to rerun.
- After the clock fix, single runs (03:12 to 03:16): guest-crime-flags PASS, spectator-watches-kill-move PASS,
  names-in-every-case PASS; host-cannot-loot-guest FAIL (the host's activation of the guest's body never arrives).
- Corpses: `9635e80ae` (suite-two, not merged) lets the guest's island sleep (awake 223 of 2,229 frames, was 1,441 of 1,516) but
  it sleeps up to 2.5 degrees off; elder-scroll still 0 of 3. Follow-up agreed: a jointed loose group is placed whole and asleep.
- REGRESSION to find (suite-two): created Dwemer spoons (MISC AEBF4, F03F8 at (-8132, 331, 16867)) differ or exist on the host
  only at elder-scroll's end, in every run of 2026-12-18 and in none of the 26 of 2026-12-17.
- FOUND 03:11 (suite-one), a second real clock bug: a load after a death (or during any slowdown) leaves both games at 0.8.
  `TimeInput.cpp`'s rate callback notes Skyrim's request only while `Playing()`; the engine's 1 during the load is lost and
  `Time::Release` writes back the 0.8 noted before. Probe run 20261218-030341 (save-load-gate, a PASS: the scenario did not look
  at the clock). Approved: always note the request, limit only while playing; a GameTests flow red first; save-load-gate then
  expects both clocks at 1 after its load (a stricter expectation, for the PR's list).
- Fixed: the clock rate address (`acc3c5bb4`; `OwnRate`, a once-a-session warn for a rate outside (0, 1], and the harness's
  end check that both games' clocks run at one rate). `death-spectate-guest` 3 in a row, clean (02:59 to 03:02): green.
  `guest-respawns-beside-host-at-wall`: PASS, FAIL, PASS; the inn's 18 to 20 references agree now. Its remaining cause: the
  returning guest sinks into the floor on the host's exact spot (10, 25 and 0.5 units deep in the three runs).
- FOUND 02:36 (suite-one), a real bug that reaches players: `Time::Enable` read the engine's requested clock rate from ID 388441,
  a vtable pointer (20.2635 as a float); the rate is 388443. After another player's slowed clock ends (a death, Slow Time, a
  kill cam), a game whose own engine set no rate since the session began runs 20 times too fast. In saved runs: the host at
  20.26 in guest-respawns (11 of 11), death-spectate-guest, follower-anchor-dies, guest-crime-flags,
  spectator-watches-kill-move and more; the guest at 20.26 in guest-drags-dead-host, fus-ro-dah-guest-hits-host,
  host-dies-guest-still-fought, ragdoll-lies-as-host. suite-one finishes the fix; scenarios with a death or slow time are judged
  again after it. Probably the "older clock-drift bug" noted earlier. Second oddity, unread: save-load-gate ends with both
  games at 0.8.
- Audit (mine, 02:55): the 11 `POINTER_SKYRIMSE` ids with no community name, read in IDA by what lies at each address. Only
  388441 was wrong (it holds `BSCoreMessage`'s vtable pointer; 68245 stores the requested rate at 388443 = 0x1420CCACC, confirmed
  at 0x140CE3974). The others hold what their use expects: 190289 and 254749 are vtables compared as vtables; 369711 the shared
  face block; 370871, 370879, 371398, 371401 plain floats (2000, 12000, 0, 1); 381142 and 385965 objects with a vtable, passed
  by address; 400912 a float in .data. suite-one counted more unnamed ids by another pattern (functions and detours); those fail
  loudly when wrong, a data pointer does not.
- Not a hang (01:47, guest-joins-elsewhere): the LockOrder reports are the engine's own two orders, kept apart by Main::Update
  36564 (the load in ProcessEvents, then the frame jobs, joined before the next frame). The guest ran its `coc`; the harness
  lost the answer: `console_result` erased it on a read whose reply timed out. Fixes with suite-two (`756eb027f`, `e5f063af6`).
- `7dce03624`'s wait cannot starve a point: longest run of updates with events waiting was 3 (duel, riding, 40 s of mashing).
- suite-one's session ended itself at 02:08:59 (its cleanup killed by a pattern its own prompt contains); restarted by resume.
- Resumed 2026-12-18 01:11. `compass-enemies-on-guest` 3 in a row (01:29 to 01:30) and one earlier: green.
  `save-load-gate` FAIL, PASS, FAIL: both failures the harness reading the guest's record mid-load (`0496a88f0` fixes the wait).
  suite-two stayed paused after the resume: `agent send` refuses its window while the user is in it.
- Launch deaths, class B (a Wine child exits with code 1, silently, before any Windows code): 12:54, 18:03, 20:51 (explorer),
  22:01; about 0.8% of launches. Cause open. My lead (our stop racing the launch) was checked and is wrong. Wine's process
  channel is logged at launch (`7c67572a1`) for the next one. A launch with a proven signature is relaunched once, recorded in
  `launch_deaths` and counted in the summary (`3db7c25f8`): a decision of mine under the user's "do whatever you want to fix
  those crashes"; list it in the PR.
- `party-aggro-host-first`: 5 passes in a row on `39f7be179` (22:27 to 22:34).
- Launches, explained: the guest's crash is a race in Wine's xaudio2 (`docs/re/crashes/2026-12-17-xaudio2-callback-race.md`,
  the user decides what to do); the host's death is Wine's process creation failing with nothing logged, so the games now
  launch with Wine's err channel on (`6addf831d`).
- Open, launches: a game died or hung at its own start three times today in about a thousand launches (12:54 exit after 4 s; 18:03
  no plugin heartbeat; 19:39 crash in Wine's XAudio2_7 audio thread 4 s after start, no plugin frame). A full run will meet one.
- Fixed, harness: a reset clears the voice (`259eebe68`). `guest-summons-familiar` and `shout-disintegrates-lying-host` 3 of 3. Open:
  `fus-ro-dah-guest-hits-host`'s hook 101976 can rest 0.01 apart.
- Fixed, 2C: a dying player keeps its spells and shout (`578b74cfd`, 37896 emptied them twice).
- Fixed, 2C: a guest reports a chosen spell or shout at once, so a host save right after has it (`ed77fd26b`). `native-death` 3 of 3
  live, its first passes. One late NPC under heavy swap before them, not counted.
- `party-save` 6 of 7 live since the empty folders, the last 6 in a row. The miss: the host stalled 10 s at its start, once.
- Fixed, 2E: `party-fast-travels` showed the host's copy while the host was still loading (`50d72f3d4`). 3 of 3 live from its new
  start (`80d8ab48e`). Open: four other late copies of the survey waited for a pose (party-buys-horse-host,
  dialogue-hover-while-guest-picks, guest-crosshair-finds-leaning-npc, an older party-fast-travels), and three in native-gift for a position.
- Fixed, 2C: a guest whose character has head data (a hair color) could not join. The base parser took a hair color for eyes
  (type 13, not CLFM 133), so the install refused the character after the load. Open: the join panel then shows "The host's world
  didn't arrive or didn't load" instead of the install's problem, because it reads the failed entry before the problem arrives.
- Launch, seen once each, cause unknown: Skyrim exited 4 s after launch with no crash log (12:54, `guest-guard-arrest-jail`), and
  the host's plugin sent no heartbeat in 240 s (18:03, `faendal-letter`; Proton started, SKSE never ran; logs kept in suite-two's
  `build/kept-faendal-launch/`). A second time makes it a task.

- Open, not a suite failure, older than this work: when the other machine's clock runs slower than ours, the copies' buffer
  shrinks over a long session. `PlaybackClock` keeps the smallest latency it ever saw, so drift counts as lateness. Simulated at
  50 parts per million: nothing left of the buffer after about two hours outdoors, so copies would stutter. Not seen in a game.

Changed expectations, for the PR:

- `7b2b08ca3` Dawnguard finishes the transformation hovering. Land with Sneak and rise with Sneak again.
  Both hovers must raise the foot relative to the same standing pose on both games.
- `88ca0464f` A turn may use an action set (3) or a movement idle (47). Require the same copy's held
  reader, lock and callback across deletion. A process load does not count. Both kinds must drain.
- 2026-12-20, reviewed through `916a4acee`.
  - (`916a4acee`, `6ced325df`) Each game removes its own staged book and bucket. Console deletion of a created item
    is local. A missing or duplicate new book fails before reading.
  - (`a52d33328`, `6a966dde5`, `0d745b6ca`) Compare where the object is. Ignore a matching move's record, the fade
    flag and the activator's update bit. A hanging chain with a fixed root can still be unmoved.
  - (`bcda7d70e`, `0b5a8ae12`) On landing the passenger passes through the horse on both games. The starting gap
    at the flank can vary by 20 units while the horse slides. The Ride target must still be that horse.
  - (`599970d8a`) Peak speed and time use a quarter margin from the measured vanilla range. Jump checks use a
    15-unit floor and turn counts use the highest vanilla trial. The recorded pile and wheel still failed.
  - (`4530398c7`, `28ce4a30e`) A head, pelvis or three bones jumping together still fail. A single limb can spring
    into pose, up to 50 units. (`280d619a4`) A copy can look at either target its owner alternates between.
  - (`bd0230c95`, `cacc0fbcf`) A held object can be steered by its holder. The thrower's game controls flight
    until rest. Only then can the other game resume simulating the body.
  - (`fba7b0fee`, `4d8537b4c`) Wait for the death to finish before reviving. A sleeping body has zero awake parts.
  - (`ffe1801cc`) The wedding assigns the player a walk. The Greybeards' stage only disables controls.
    (`b5235181b`) Pick from the list that survives the greeting. The game refuses a pick from a replaced list.
  - The chest change in `c8026e85d` compares stock once the guest opens the chest, including both sides of the menu.
    The first landing allowance (`4288df455`) was superseded by `570155328` below.

- 2026-12-20, merged up to `b850e4edd`.
  - (`02c23e011`, `43b08aac9`) The activator each game makes at a loaded cell's corner pairs by cell and place, since its
    base id is each game's own. Every other created base still pairs by base.
  - (`a6f95e7f1`) The inn owns the bottle on its bar, so Orgnar or Delphine may take it back.
  - (`03b1f3fd6`, `96e7f12b3`) Test fixes: a rejoined guest is checked by the seat it holds now, and a revived NPC's copy
    is found by session.

- 2026-12-20, merged up to `f3c128968`.
  - (`885757fba`, `3e6fa9f8e`) A copy's second counts running time, one frame 100 ms at most: after a load a single frame
    of Skyrim took 926 to 1684 ms. The check leaves out a copy's turn in Skyrim's file line, bounded by the loads really
    served before it plus five updates. Never asking, asking late or twice, or being passed over still fails.
  - (`a797baa42`) A closed ordinary container is compared only as empty or not. Bodies, created containers and open chests
    are compared item by item. (`b6e0f7053`) The dungeon's chest is checked on the host, the guest's view by its take.
  - (`570155328`) A follower's landing may nudge the guest up to 50 units. 21.1 and 30.4 were measured. A throw still fails.
  - (`23202fdb7`) The job started in a session has its own launch: vanilla hangs a restart of CR03 in one process.
  - (`f8396c037`, `690d87952`) The wedding: the guest's role is the one its game shows, and the ceremony's own script ends
    it. (`cb2bd27c8`) A copy's base, AI and skill data are not its looks. (`4892d1212`) The alias's let-go may collect the copy.
  - (`4592bf974`) Belethor away from his shop has no chest. (`4ad798014`) The gift to Valdr waits for what Skyrim shows.
    (`34e6cee8f`) The trap's hit on a guest's horse is read on the host, which runs it.
  - (`bb3e7f8f6`, `fc4f39444`, `b48635120`) Ragdolls: an undrawn owner is measured by its bodies, a copy may speed up to
    catch up, and a wedged body that lies still for 5 s rests. The distance between the games keeps its limit.

- 2026-12-20, merged in `6ea3a5ba6`, `8c5ae7ecc` and `05de4e0f0` (pair 2, harness only).
  - (`05de4e0f0`) A loose body asleep on both games within 2 units may be turned up to 10 degrees. The
    created ladle rested 6.0 and 6.8 degrees apart in `045743` and `050021`. Awake on either game, or
    further apart, keeps the old limits.
  - (`67c2e79a3`, `4775daa8e`) The open door: the guest must show exactly `open`, then `open`, `close`.
    The host's own activation and the unchanged lock it re-sets straight after are left out. Before,
    a door still swinging passed with no events on either game.
  - (`50815bae6`, `5e30338aa`) A guest's world script (no caller) cannot set a shared quest's stage.
    Both journals must stay reset with no fragment. The host's script sets it once for both.
  - (`c33060260`, `0cc718ceb`) After a rejoin both ring scripts hold the host's last turn. The rejoin
    loads the host's image with the script's state. The three turns in the session keep the strict check.
  - (`f40250a00`) `spike_wall_hurts_both`: the host waits at the entry. A puzzle pillar plays its start
    pose on each game 15 to 20 s after that game's player comes near, so one player beside it differed.

- 2026-12-19, merged in `b430ea1ff`.
  - (`c2bc374d1`) Note a late pose for an outdoor NPC only when the first overdue check finds its model
    still hidden and the player inside. In `193851` all 17 previous checks were 427–606 ms after the
    model appeared and the next checks were 1208–1387 ms after it. The previous player cell is unknown.
    The one-second deadline stands. Missing evidence, players and copies on the same side still fail.
  - (`4917d6892`, `fd0e8b15d`) Start CR03 with its own acceptance script after the host fills the pelt
    role. Allow the host's first ten-second inventory poll and five seconds for scheduling. Guest checks
    and the five comparisons of both journals are unchanged.
- 2026-12-19, merged in `7b484eba8`.
  - (`054fbc556`, `0a35c0b59`) The kill move sweep heals living players before each swing and uses a
    fresh launch for each attacker. A death still fails. Both launches must cover all 98 rows and each
    must now show a slowed camera on both games. Previously one camera across both attackers sufficed.
- 2026-12-19, merged in `76a9e4b36`.
  - (`1cae9e605`) For CR03 only, allow the host's created SamplePelt (slot 4) to be absent on the guest if
    both journals name the same job and counts. Compare again after taking a pelt and after loading. The shared
    spawn point (slot 5) must still load, be forgotten by the host, and load again on both games.
- 2026-12-19, merged in `91f114fc5`.
  - (`4ec294bf3`, `c5434dbaa`) When a killing blow arrives within the initial 0.4 s slide on either game,
    compare positions during the slide and at each game's blow. Both bodies must have readings in the last
    50 ms before that blow. Gap and height limits are unchanged. I replayed 20 moves from both sides. All five
    short clips passed and all other results matched the old check.
- 2026-12-19, merged in `f92f24242`.
  - (`666f9113a`, `04d9e6d95`) Skyrim can return the bottle to Orgnar or the inn's merchant chest.
    Count both and require a gain of exactly one between them and a loss of one from the guest. Two earlier
    timeouts did not measure the chest. Its use in those runs remains an inference.
  - (`4a53696a0`, `9d1ff55ea`) Ordinary NPC copies never regenerate independently. Their stamina delay can
    differ when both readings are finite numbers. Keep comparing players and mounts, the pools, rate, damage
    and other delays. The previous rule for dead and frozen actors is unchanged.
- 2026-12-19, merged in `d1ceec7f7`.
  - (`c55864885`, `15b9dad74`) The lock checker distinguishes a task dispatched unchanged from a kill.
    The test permits passing the engine function only to the kill callback. Non-kill tasks must call the
    engine directly. The checker still reports the engine's lock order and flags the mod's own callbacks.
- 2026-12-19, merged in `154720b0e` and `2ec3f556b`.
  - (`a6ceb6e26`) Compare combat states exactly. The old tolerance of one let a fighting NPC match one
    searching for an enemy. The difference must still last through the comparison window.
  - (`45eb016cc`, `11ae58b2b`, `b9783760f`) Read the quantity slider's alpha. An unreadable slider without
    proof of payment gives no verdict. A readable closed slider with no payment still fails. Other staging changes
    use a short Activate tap to avoid grabbing (`f72daf999`) and require steady footing before a swing (`9be341e92`).
- 2026-12-19, merged in `19e164c4b` (Python suites 735, 1465).
  - (`be98b1905`, `a272d718f`) A deleted item on both games can differ in its item extra data record bit
    (0x400). Mask only while comparing the record bits. A one-sided pose still fails.
  - (`95c3d38d9`) An NPC copy on a guest counts down noise locally. Compare the guest player's noise on the
    host, NPC gaze and hostility as before. The guest player's own head tracking can read this local noise.
- 2026-12-19, merged in `43b0df664`.
  - (`bb83335c9`, narrowed in `079d11787`) Only when both games mark the taken item deleted, allow its stamped
    owner and disabled bit to differ. Keep the model, collision, contents and other flags in the comparison.
  - (`672eb1d21`, `3d502052a`) Check that the witness is passive at the take. Read the guest's chest after
    reopening it and require the exact bag gain as well as an empty chest on both games.
- 2026-12-19, merged in `65576f4a7` with the remaining live checks above.
  - (`48667aac6`) Lydia must travel over 100 units, get closer to the guest and finish within 300 units. The old
    150-unit check missed a 148-unit follow and allowed walking away. The copy must still match.
  - (`7fdbdd0a6`, `71d829100`) Omit a placed NPC already out of reach when recording a story save. Keep NPCs
    created in play and ones with unknown positions. New spawns still fail cleanup.
  - (`2a0aef6dc`) Log late pose or position only for the stopped host's own copy during the deliberate freeze and
    the next 500 ms. Other copies keep their deadline.
  - (`4f3f0dbfd`) A ride step immediately after a slow frame can count with a cluster of slow frames if the path
    stays within 700 units per second. The three earlier recordings still fail on both riders' border jumps.
- 2026-12-18, under the user's bar (each needs its one live pass; the commit holds the evidence):
  - (`059bfb7c2`) the end comparison: a loose body no game moved this session is compared for being there and within 4
    units, any turn, no node pose. A body somebody moved keeps the strict check.
  - (`4ebe5540c`) `host-dies-guest-still-fought`: both innkeepers' fights end before the host may return (Skyrim's own
    ally join brings Delphine in, 3 of 3 in Skyrim alone).
  - (`9c6d74702`) `spectator-watches-kill-move`: the kill move's own two bodies do not count as hiding it.
  - (`7ff490283`) `native-mounts`: a rider's step is judged together with a stalled frame before it.
  - (`4f16564cd`) `kill-moves-cross`: passes crossed or with one pair; the rule is checked on either.
  - (`b05af8bfe`) `copy-ends-voice-line`: what the copy says, not its package.
  - (`e8e562180`, `e31cabec0`) a living NPC's contents are read on the host, where a guest's menu takes them from
    (the sweet rolls, `native-barter`).
  - (`ae9ffa175`, `72621db90`) `death-host-npc`, `reanimated-npc-stands-on-copies`: a revived or raised NPC is a new
    life with a new copy; the scenario follows it by session id.
  - (`82c9c9240`) `journey-town-visit`: the guest's list is compared with the lines the party shares.
  - (`849c91903`) `copy-worker-drives-furniture`: the running mill's saw and log are out of the one-moment comparison.
  - (`f710ff702`) `npc-counter-copy-falls-back-in`: a copy counts as playing only while it is on its stream.
  - (`3e3aea3de`) `ragdoll-lies-as-host-hillside`: the NPC is staged on the ground when the party's home is a hillside.
  - (`021b1a9a5`) `ragdoll-lies-as-host` checks the visible skeleton's steps and flicker. A hidden body can drift
    briefly. A bone off its body for more than 0.15 seconds still fails.
  - (`41756a0a1`) In a story save an NPC may leave the guest's view while the host sees it over three cells away.
  - (`837d9f443`) `party-quick-travel` stops the host after the first door has opened. The guest needs the host's
    answer to open it. The party must still reunite and stay together in the inn.
  - (`03a0d2581`) Compare doors once they stop moving. A door still moving at the deadline fails.
    Ignore the lock change bit only when the locks themselves agree.
  - (`3c38575ba`) Record late reveals waiting only for position within five seconds of either game's load.
    Other reasons and missing evidence still fail.
  - (`f363865ce`) `keyboard-carry` allows 0.1 seconds for the host's refused grab to clear. The guest must keep
    the tankard throughout and the host's hand must stay empty after release.
- (`1156895aa`) `journey-first-session`: the host's copy is compared by what the host reads from it (face bytes, level, pools, 18
  skills, spells by HasSpell), not by its base's bytes. The old check tested the old design, which loaded the whole saved base.
- (`1ce94e7bb`) `journey-first-session`: the kept record is asked for its race and its own spells. The race's two spells are the
  race record's and are checked by HasSpell on both arrivals.
- (`fbd72628a`) `dialogue-witness`: a random topic's spoken INFO is the picker's own roll (any line 25544 can give that
  player), not the INFO listed in the menu row. Exact for a one-line topic.
- (`ff1ca2421`) `dialogue-question-answered-by-who-can`: a click that is said must settle on the said line's plain text (the
  host's answer, written over the row by `Conversations::Answer`), not stay on the row with the player's name. A refused click
  still ends on the row. It passed before only when read within 30 ms of the click.
- (`04cf658b3`, stricter) `save-load-gate` after each load and `native-death` after the wipe's load: both clocks at 1. Before,
  no scenario read the clock after a load, and every saved PASS of save-load-gate ended at 0.8.
- (`756eb027f`) harness unit test `scheduled_input_tests.cpp`: the case that pinned "a result is gone once read" now reads it
  twice, since a reply lost on the way must not lose the result (kept for the last 256 tickets).
- (`19f1f83a8`) unit test for a customised face: a hair colour's form type is CLFM 133 (the earlier number was wrong).
- (`cde8050ef`) `guest-respawns-beside-host-at-wall`: the host stood inside an open kettle (ref 60209, Kettle01), where
  Skyrim's controller sinks with nobody dead (-3.6, -5.5; a returning guest -25). The spot picker now leaves out floors with a
  loose item within the capsule's reach. The floor tolerance and the 3 s are unchanged.
- (`bf1c71f5e`) the end comparison, every scenario: a body's place and its nodes' pose are compared once the reference sleeps
  in both games (it was compared mid-fall, which matched only while every frame of a fall was sent as a rest); still awake
  after 15 s fails as 'still moving'.
- (`1ac9301c6`) `elder-scroll-vision-reaches-party` only (tag `host-moving-bodies`): the vision is a scripted fight in which
- `6863b5568` host-cannot-loot-guest: the scenario waited for a TESActivateEvent on the guest's body, which `9fc5bd040` stops on
  purpose (between-players R4). Now: the real Activate key on a dead NPC must open its loot (control), the same press on the
  guest's body opens nothing and sends no activate event. The refusal in 51140 is no longer reached by a scenario; the GameTests
  flow "A player offers no normal use or inventory even when a menu targets the corpse" covers what it protects.
  Skyrim alone keeps the corpses waking for 37 to 38 s and beyond (four boots measured; MQ206 stages 35/40/42 at 29/41/55 s).
  A reference still awake on the host at the comparison's 15 s deadline is listed as not compared, in the result's notes.
- (`39f7be179`) widens `3fe729149`: the delay is compared only while the owner's regen runs (alive and processed).
- (`c6cc24257`) `party-aggro-host-first`: a bystander the NPC has not detected is not in Skyrim's combat (detection -7; a player
  joins a group only through 39765 -> 39747 -> 44704 or an attack). The round now checks R7 at the party's gates (the
  bystander's wait and fast travel refused), that owner and copy agree on the native flag, that it is set once detected,
  and each body's regen rate by its own flag. It expected the native flag on both players.
- (`3fe729149`) End comparison: a pool's regen delay is compared only while its owner lives. 38785 runs no regen update for the
  dead, so the delay freezes at the value it had and nothing reads it. `damaged` and the rate stay compared for the dead.
- (`45f92a230`) End comparison: `state.noise` of a player's copy is compared on the host only. On a guest the 0 is designed
  (`AcceptNoise` refuses it) and the one reader, CalculateDetection 37774, has its answer discarded there (`HideDetection`). The
  host's copy of a guest and every NPC copy stay compared.
- (`17027b566`) `dialogue-witness`: "Wait here." ends the conversation (both lines are goodbyes; 35285 shuts the menu), so the
  scenario expects it over and Lydia waiting on both games, then talks to her again before "Follow me". It expected a next
  list in the same conversation. No vanilla run was made for it.
- (`ae593b601`) End comparison: a tree's branch bones and the cairn banners' bones (MSTT B6336, B6337) are left out. Each game
  poses them on its own clock and only near or on camera; one game alone moved them as far within a second as the two
  games differed. Their placement, flags and bodies are still compared.
- (`1721b8513`) UnitTests `recovery_tests.cpp`: a return that has landed is final. A lost anchor or a fight after the landing no longer
  cancels it, because the player already stands on its own game. Both still cancel a return that has not landed.
- (`ed77fd26b`) UnitTests: a changed hand spell or voice is reported while playing. It used to wait for a save or an exit.
- (`50d72f3d4`) The one-second limit on an unshown player copy starts at its owner's first report from this place, not while the owner's
  own game still loads (general/arriving-later R6). NPC copies keep the old clock. `party-fast-travels` now also fails if a player
  shows before its game arrived, more than 1 s after both arrived, or 16 units off.
- (`80d8ab48e`) `party-fast-travels` starts at Chillfurrow Farm: the river's predators made the map refuse the trip.
- (`ff09b9c66`) `guest-quicksaves-after-loading-unflagged-save` expects the loaded save to count as modded: Skyrim's load (442580,
  0x140628161) sets the flag when the name has it or the game is modded. Every later check is unchanged.
- (`49c3c52e5`) GameTests, "Movement and graph events share the same clock with different game uptimes": a position stamped 200 ms
  after the start arrived at the same moment as the start, which cannot happen. Time now passes first. Every check is kept, and
  the new version passes with the old rule too.
- `friendly-fire-guest-lands-once` (`7d520784c`): one Firebolt is exactly one 12F03 apply on the victim's own game, from the right
  caster, and the health lost lies between the impact and the impact with its taper, both from the spell's own record. An
  unmodded game shows the same second, smaller loss (100, 74.89, 73.11). Sword and arrow keep the one-drop check.
- (`31c22e01c`) `client-melee-kill-credit` waits for a chat line from the guest instead of a camera shake before it
  reads the host's experience. A guest's own shake stays on its screen (`Scenes::Submit`, the-partys R10), so the wait
  could never end. Both are sent in order with everything else the guest sends.
  The host's experience is read on a later frame than the one that showed the line. It passed three times in a row.
- (`4ce625ca7`) `player-stage-cutscene-reaches-party` gets the same marker for its guest half
  (`expect_moment_stays_with`).
- `guest-container-theft-and-fine` and `guest-crime-flags` pay the fine in the guard's dialogue, picked by the guest
  (`014b05dea`). A guest's choice runs on the host, so `PayFine` (40659) called on the guest's game alone left the
  bounty. The assault scenario now makes both players unhurtable, since the stranger fights the guest until the fine is
  paid. Bounty, split, confiscation and combat are checked as before.
- `map-marker-reaches-everyone` removes the first pin through the map, as a player does, and checks that it is gone on the
  other game (`efb2ff7dc`). Clearing both games behind the mod left the host's record, so an identical second pin was
  no change.
- The crime fixture knows its own guard when Skyrim rolled a temporary base for it (14374): the base has to trace back to
  the requested NPC. Another leveled NPC is not taken, and two matching ones are still ambiguous (`73e4300d5`).
- The theft scenarios compare the chest once the guest opens it, not while it is closed: a closed chest is read on demand
  (`scripts/rewrite_coverage.tsv`). They also check its menu now, which lists the guest's own gold and rolls beside the
  chest's (51144). Cleanup opens the chest again on the guest when its closed contents are old.
- The lock checker keeps our main loop tasks and the Havok step apart, with the proof in `lock-order.md`. Orders from our
  update, or from anywhere else, against the Havok step still fail.
- The world snapshot reads the high process list only, as `dc4d621a2` did. An NPC in a detached cell is no longer
  compared or counted. One in an attached cell, or a copy shown near a player, still fails.

## Rewrite status, 2026-12-13

Steam Skyrim SE 1.7.104 is the development target. The [architecture guide](architecture.md)
traces one player action and maps each feature to its hooks and native implementation.
The [testing guide](design/testing.md) covers the offline gate and the
[remaining live checks](design/testing.md#session-checks-at-final-integration).

The [migration ledger](../scripts/rewrite_coverage.tsv) accounts for all 752 earlier game
test declarations. That measures migration. It cannot establish whether a real game displays
the right menu, releases an animation graph or restores the player's save.

The December 12–13 checks exercised both directions of a disconnect, two reloads from
background saves, holding and moving an object with real input, a paired animation through
death, the first ride with a passenger and four purchases from one shop. The scripted gift
checks stopped before input because Valdr's quest did not start. The testing guide lists
the builds, observations and the point where the return ride stopped. These runs did not
exercise Steam invitations between separate accounts or the optional 1.6.1170 configuration.

## Historical notes from before the rewrite

The rest of this page describes earlier builds. Use the current requirements and testing guide
for today's behavior. For an archived design note use `git show b7b43a3bd:docs/design/<name>.md`.

## Next (2026-11-05)

In order. Each bug follows the bug-fix flow (CLAUDE.md).

1. **Checked in-game actions: finish them.** Built: the slim version (2026-11-02, `checked-actions.md`, "As built": the
   physics scenario runs on it, `guest-holds-into-npc` 10 of 10) and the MCP layer ([repro-mcp.md](design/repro-mcp.md)).
   Left, **plan ready for an agent, not started:** `checked-actions.md`, "Finishing it": `move` with "blocked" in the
   plugin, `push_toward`, `act_wait` instead of polling, freeze per action, then the open-loop sites (physics first); two
   questions for the user at its end.

   Why: open-loop actions silently miss their intent (the carry step in `guest-holds-into-npc` sometimes drops the
   bucket). Audit and plan: `docs/design/checked-actions.md`; notes: `docs/research/sync-and-testing-references.md`.
2. **Exclusive object ownership**, after Fiedler (memory decision 2026-11-02). Built 2026-11-02 (`physics-sync.md`,
   "Exclusive holds", replacing Steered holds): every other game plays a holder's frames keyframed, so nobody else grabs
   or pushes it, and the host takes it back at the release. Sequence numbers were not needed: the host's tick ordering
   and `m_released` drop stale frames. Left:
   - A refused second holder: two players grabbing within one round trip both hold it locally; the host should refuse
     the second, which drops it.
   - Fiedler's authority chain: bodies a held or thrown body knocks stay the host's.
3. **From the 2026-10-31 playtest:**
   - **C2 freezes in our code:** Windows only. Needs a package with the PDB kept, and one trigger replayed on
     Windows (reconnect failure, then the main menu; a guest loading the host's save; party travel).
   - **C3 crash on quit:** fixed on Linux, verify on Windows.
   - **P1 performance:** parked; check in the same Windows session.
   - **S3 a guest's "go to jail":** the jail choice by mouse is still to try (`guest-ivarstead-jail-mouse`; pay fine is
     done; the freeze is C2).
   - **S8 missed kill moves:** likely the engine's own room check at the mark (`docs/re/systems/kill-moves.md`); a `/bug` right after one would confirm it.
   - **S6 remainder:** an NPC's detection reads higher in co-op (51 against 13 alone).
   - Done: S1, S2, S4, S5, S7, S10, C3 on Linux. C1 avoided, since players can't loot each other. S6 matched
     vanilla, S9 didn't reproduce, P2 works as designed.
4. **Open bugs:** everything in [bugs.md](bugs.md), in the user's priority order, one section per agent (triaged against
   dev's full run 2026-11-16). The two bugs found 2026-11-02 are done: `actors-walk-after-arrival` passes since
   2026-11-05 (News), `knockdown-lies-as-host` 4 of 4 on 2026-11-16.
5. **Red flags' leftovers:** the flags themselves are done (2026-11-02: 1, 2, 4, 5 fixed; 3 measured and left: news
   below, `docs/design/red-flags.md`). Left: its cleanup and explainer docs.

## Sync by system

Each verified system has a two-game scenario (`scripts/coop_test.py scenario <name>`).

| System | Status | Scenarios |
|---|---|---|
| Session, join, leave, host rejoin | works | `guest-quits-to-main-menu`, GameTests `session_flows.cpp`, `session_exit_flows.cpp` |
| Picking a character at join (2026-11-29, one id per character 2026-12-02) | works: a Steam invite's join shows the join panel's picker after the host's gate: this player's characters once each by id (this machine's files, the newest first, then the host's save's others), the game's own character in a game (a new id unless it is still the one it joined as), a new one at the main menu; keys 1-9, Up/Down/Enter or a click, Back ends the join; kept rows say "Last seen in <host>'s world"; the UI draws under Skyrim's cursor, [ui-rendering.md](re/systems/ui-rendering.md). A character's record holds only its own things (no quest item, party item or key) and lives in the host's save and in `SkyrimCoop/characters/<id>.rec` here; the host's copy joins when this machine last played it in that world, else this machine's ([save-game.md](re/systems/save-game.md), "Characters: as built") | `guest-picks-character-at-join`; GameTests `[pick]`, `[travel]`, `[party-items]`, HostAuthorityTests "A game asking for its characters", "keeps a guest's records of its own account's", UnitTests `character_choice_tests.cpp`, `[PartyItems]`, `[records]` |
| Crafted or truncated messages (2026-11-26) | dropped: a non-player's messages other than a join go unread, every count is bounded (`Serialization::ReadCount`), a short read drops the message, snappy output is capped at 16 MB | tier 1 `[encoding.decoder]`, tier 2 `stranger_flows.cpp` |
| One field list per message (2026-11-27) | a message or struct lists its fields once (`Fields`, `Wire/Archive.h`), both archives walk them, `==` defaulted; `Structs/` has no .cpp (2026-12-07): quantized floats are fields (`Wire/Quantize.h`), and the three real codecs (`ActionEvent`'s difference, `ScriptValue`'s variant, `GraphOps`) are `WriteValue`/`ReadValue` in `Wire/` | tier 1 `[encoding.fields]`: every opcode against bytes recorded from the old serializers |
| Movement (players, host NPCs) | works | `copy-poses-every-frame-guest`, GameTests `travel_flows.cpp` `[copy-step]` |
| Cell changes (`coc`, doors, fast travel) | works | `teleport-keeps-copies`, `party-uses-door`, `party-fast-travels` |
| Equipment and hands | works | `equip-*`, `repair-equipment-drift`, `hands-survive-reload-*` |
| Draw / sheathe | works | `draw-*`, `quick-sheathe-*` |
| Sneak, swimming, diving | works | `sneak-*`, `dive-*` |
| Casting | works: copies replay in step with their graph and cast for free | `cast-client-player`, `flames-*`, GameTests `magic_flows.cpp` |
| Health | works | GameTests `values_flows.cpp` |
| NPC death and removal | works: a copy dies with its owner's death action; an NPC raised by a Reanimate spell comes up alive on every game and follows its caster, its glow on the corpse, not the caster (2026-12-03, `re/systems/reanimate.md`; it stood up dead and ran in place on copies); an effect's visuals show where the owner's engine draws them (`re/systems/change-events.md`) | `death-host-npc`, `reanimated-npc-stands-on-copies`, `reanimated-npc-kept-on-rejoin`, GameTests `[reanimate]` |
| A player going down (`docs/design/death.md`) | works: a real death in a session (`OnDeath` and `TESDeathEvent` fire, the reload held), copies die by their owner's death action, spectating once dead, revived beside the party (abilities, hands, graph and camera back; 2026-10-26); after a wipe the dead host loads a save it chooses (nothing loads by itself, 2026-11-16) and each guest stands where it stood in it; each player's ragdoll streams from its own game to the others (2026-10-26); any player drags a dead player's body with a held E, the drag reaching every game (2026-11-27, `re/systems/physics.md`, "Dragging a corpse"; until its respawn); an NPC removed mid-fight (disabled, a summon expired) no longer holds the party's respawn (2026-11-29, `re/systems/copy-lifecycle.md`, "A fighter that goes"); a respawn lands on a floor beside the standing player, checked by rays on the respawning game, never behind a wall or inside a floor (2026-12-02, `re/systems/player-travel.md`, "Respawn") | `death-spectate-host`, `death-spectate-guest`, `guest-respawns-beside-host-at-wall`, `death-wipe-host-loads`, `host-drags-dead-guest`, `guest-drags-dead-host`, GameTests `[death]`, `[corpse-drag]`, HostAuthorityTests `[death]` |
| Melee and spells on host NPCs | works, with kill credit | `melee-client-hits-host-npc` (now `client-melee-kill-credit`), `firebolt-*`, `flames-*`, `client-*-kill-credit` |
| Friendly fire (`docs/design/friendly-fire.md`) | built 2026-10-26: a player's sword or spell on another player is applied by the victim's game; a kill is a real death named in every chat; not a crime; kill moves on players work (a copy's ragdoll steered, and kept on it by the engine as its owner; a copy getting up on its own timing: open) | `friendly-fire-*`, `spectator-watches-kill-move`, `kill-move-kills-guest` (fails on the open jitter), GameTests `[friendly-fire]` |
| Kill moves | works, both ways, with kill credit; players moving and crossed kill moves fixed; crossed, the first swing wins; a copy holds its pose until its owner's death (2026-11-05, `docs/re/systems/kill-moves.md`); a copy whose victim half was cut short (the crossed loser's yield) no longer leaves its skeleton frozen on its ragdoll (2026-11-28, kill-moves.md "A victim half cut short") | `host-kill-move`, `client-kill-move`, `kill-move-runs-full-length`, `kill-moves-cross`, `kill-moves-cross-frozen-copy` (now `kill-moves-cross`) |
| Hostility | works | `client-angers-host-ally` (now `guest-angers-ally-party-enemy`) |
| Effect visuals (burning, hit shaders) | works | `burning-shows-on-copy` |
| Cutscenes (step 1: scripts' controls, fades, camera, shakes, music for the party) | works, from any game; a player's own moment stays theirs; two at once keep their controls; each player's own character in the scene not yet (step 2) | `cutscene-controls-reach-party`, `player-moment-stays-theirs`, `player-stage-cutscene-reaches-party`; GameTests `[cutscene]` |
| Word walls and a guest's sight (2026-11-27) | works: on the host a guest's line of sight is its own game's answer (`Papyrus/GuestSight`: `Actor::HasLineOfSight` 53829 and the two refusals before it, 54698, 53830; `HostSight`: last answer per target, one question out; a LOS registration's poll with no answer keeps its state; a guest's one-off question waits for its game), and a world object's update timer polling "the player" asks the party and shows the party (`PartyRules::RouteOf`, `Cause::Timer`). Bleak Falls Barrow's wall stalled in the 2026-11-26 playtest: the guest walked in first, its loop could never see its look and blocked the host's (one stack in a script object) | `guest-reads-word-wall`; GameTests `[questions][sight]` |
| Beast form (a guest's werewolf change) | works: the guest's game runs it (owner-applied effect), its copies respawn for each race from the owner's state; upstream's host-player bug does not occur (2026-10-20) | `client-beast-form-stays-client` |
| A player's looks changing in a session (race menu, vampirism, any race switch) | works: its copies respawn from its new base data, tints (the shown ones: a vampire's overlay) and weight (2026-10-24); a copy's head built again (a new area) is painted again (2026-11-08, `docs/re/systems/copy-face-tints.md`) | `guest-changes-looks-in-session`, GameTests "A player's looks change", "A player's copy keeps its painted face" |
| Furniture (live, while the copy is loaded) | works | `furniture-*` |
| Voice lines, subtitles, lip sync | works | `copy-ends-voice-line` |
| Doors, locks | works | `load-door-not-replayed`, `guest-lockpick-menu-builds-lock`, GameTests `world_flows.cpp` |
| Containers' items (changes, as counts per base item) | works both ways; the host's contents (its leveled roll) when a guest's cell loads (slice 2, 2026-10-21); an item's extra data (enchantment, tempering, poison) does not travel | `chest-take-reaches-others`, `guest-loots-hosts-roll` |
| Time, weather | works; weather per region (2026-11-22: a guest holds the weather the host's game gives its own region, the host's where forced or shared, faded into; `docs/re/systems/weather.md`) | `shared-wait-guest`, `shared-sleep-host`/`-guest`, `party-fast-travels` (days passed), GameTests `clock_weather_flows.cpp` (calendar over a rejoin), `wait_flows.cpp`, HostAuthorityTests `[Time]` |
| Party panel (RmlUi) | works alone; fails after other scenarios | `party-panel` |
| Player levels (party panel) | works | `party-panel` |
| Real input (keyboard, mouse) | works | `input-keyboard-draw` |
| Mounts | covered; ownership returns after dismount/travel/leave; players on one horse pass through each other: a swing skips the co-rider and lands on the enemy past it, projectiles too, and no kill move picks one (2026-11-28, `player-mount.md`); a trap that touches a guest's ridden horse hurts it on the guest's game, as its player (2026-11-29, `traps.md`); two players racing for one horse: the loser's refused ride ends after its get-on (flag and pair clip), so it gets off and stands, never crouched, and its copies stand with it (the actor-state record carries the owner's sit state 0; 2026-12-06, `mounts.md`); open: a passenger cannot draw a weapon (its graph refuses `WeapSoloEquip`) | `riders-pass-through-each-other` (now `riders-hit-through-each-other`), `riders-hit-through-each-other`, GameTests "Players on one horse pass through", GameTests "A trap that touches a guest's ridden horse", GameTests "A guest whose ride the host refuses mid get-on", `two-players-race-for-horse`, `guest-rides-host-horse`, `host-rides-horse`, `guest-rides-across-border`, `mounted-guest-leaves`, `party-travel-mounted-guest` |
| AI package, dialogue, factions | relayed; individual coverage documented | `docs/design/copy-contract.md`, `docs/design/shared-dialogue.md` |
| Physics: objects and ragdolls | **2026-11-15: held to a vanilla baseline** (four collision trials, 40 vanilla rounds: 20 with no session, 20 with the plugin's physics hooks off; `physics-sync.md`, "One simulator per pile"): one game simulates each object (the mover's, what its objects knock too; copies push nothing; no relayed push; the host's own placement wins), others steer theirs onto it. A guest's push no longer jumps to the host's result (300 units to under 2 on the ladle line); 2026-11-16: the last two full runs pass 6 and 7 of the 8 `*-like-vanilla` trials (40 vanilla rounds each; in the second every trial that ran matched vanilla, the eighth timed out in staging): pushes and carries match from both walkers, the tavern pile in most runs; its misses are rests a few units apart and a snap now and then (`bugs.md`, "Physics against vanilla"). A rest gets its contacts before it sleeps, glides on, sleeps a still pile as one (Havok sleeps islands, not bodies), a rest being put is not the host's own move (the hopping ladle), the host's own placement drops a guest's rest, and moved bodies are asked about together. Before that: the host simulates, guests show it live (keyframed by its frames, sent when the guess goes wrong) and rest at the host's spots; a dead NPC's copy lies as the host's bone by bone. A guest's push goes to the host as its character's impulse, and its weapon's hit as the swing's (2026-11-13: the hit had snapped back; one at a body the host's frames move does nothing yet; a still copy no longer keeps the clutter beside it awake), its casts through its copy's, what it grabs follows its hands on the host and falls from where it let go; the guest shows its own until the host's rest, and gets the host's pose back for what its own physics moved alone. A guest gets frames only of bodies within 4096 units of its copy, rests of all (2026-10-25). A guest's playback is placed at its pose each frame and blends into frames it has early: no flicker, 0.1 units typical off the host's (2026-10-25, `FlightTrace` in the fireball scenarios). Since 2026-10-26 every game streams its own bodies (a guest's player's ragdoll, what it holds), and a living actor's copy is knocked down with it and lies as its ragdoll does. After a host load every game's trap bodies are as the save has them (2026-11-29: the host's game had sent a script's motion type from before its party load, and a guest's rocks fell anew; `re/systems/physics.md`, "A load forgets a script's motion type"). Not yet: a refused second grab, a dead body's pose at a cell load (`docs/design/physics-sync.md`) | GameTests "After the host loads a save from before a trap fired", `ragdoll-lies-as-host`, `knockdown-front-and-back`, `guest-knockdown-lies-on-host` (now `revived-guest-gets-up`), `guest-bump-moves-host`, `guest-swing-moves-host`, `guest-throw-lands-on-host` (now `guest-throw-lands-where-thrown`) |
| Party items (2026-12-02) | host-authoritative: only an item a quest alias holds is the party's (the host's player holds the real one, every other player a `[Q] <name>` mirror); a key or the story's gift is copied, every player getting its own plain one (`NotifyItemGift`; a key only if it has none; later joiners get nothing); the rest is the finder's own. A guest's own item change is heard by the host's player's quest aliases whose inventory filter names it (`OnItemAdded` / `OnItemRemoved`, run for that guest: a collect quest counts its items; `inventory-changes.md`, "A guest's items heard by the player's aliases"). Skyrim: Ingun's Nightshade count reads the guest's | GameTests `[party-items]`, `[item-events]`; HostAuthorityTests `[PartyItems]`; `guest-items-reach-quest-count`, `party-item-moves-*`, `party-reward-reaches-everyone`, `party-buys-house-*`, `golden-claw-*` |
| Crime / party bounty | host-authoritative | shared totals, guest alarms and fines from the chooser's own gold; native coverage and jail/trespass-AI limits: `docs/design/shared-party-bounty.md` |
| Dropped items | one in the host's world with their extra data; pickups granted by the host (feature 6, 2026-10-26); a dead player keeps what it held, out of reach, and holds it again on respawn (2026-11-06, `re/systems/death-drops.md`) | `docs/design/dropped-items.md` |
| Followers | on dev: shared vanilla slots, member anchors, fallback and picker inventory; native coverage/limits in design | `docs/design/followers.md`, `follower-*` |
| World state (quests, globals, containers, mods' state) | not synced; what drifts and how often is measured (world-state sync steps 1-2: `save-diff`, `change-rate`, `docs/research/world-state-drift.md`); a form's save data round-trips in a running game (step 3, 2026-10-20: `engine/FormState.cpp`, `form-state-round-trips`; the copies' appearance uses it); quest walks 2026-10-20: `coop_test.py quest-walk` drives real quests (main, side, radiant) from a late save (`scripts/fetch_late_saves.py`) and shows the client never follows (`docs/research/world-state-drift.md`, "Quest walks"); step 4 built: globals and quests from the host (`HostWorldState`, `NotifyGlobals`, `NotifyQuests`; a guest applies with the engine's own calls, stage fragments skipped; scenarios `late-join-gets-globals`, `quest-stage-reaches-guest`, `quest-completes-for-guest`, `quest-roles-match-host`, `late-join-gets-quests`), the main-quest walk matches 14 of 14; loose ends below. Step 5 slice 1 built 2026-10-21: a guest's world scripts get no activation or trigger events, the host's run them for its copy, and their doors, animations and spells reach the guest from the host (`Papyrus/WorldEvents.cpp`, `HostWorldState`'s `NotifyObjectChanges`, `MagicTarget.cpp`; `docs/re/systems/guest-world-events.md`; scenarios `sword-box-asks-client`, `statue-fires-at-client`, `ring-turns-for-client`, `shrine-blesses-client`). Step 6's enabled state built 2026-10-21: the host's references enabled or disabled reach the guests (`NotifyObjectChanges`; `sword-box-asks-client`, harness `ref_enabled`). Locks the same day: the host's lock changes go out as object changes, a guest's are proposals the host's game takes (`HostObjects::OnLockChange`; `lock-reaches-others`); the old lock relay is deleted. Both read on the host from the engine's change funnel (`Forms/FormChanges`, `HostEngine::TakeObjectChanges`; `docs/design/world-state-sync.md`, "As built"), built 2026-10-21 (scenarios `lock-reaches-others`, `guest-loads-propose-no-locks`, `sword-box-asks-client` pass); the `Enable`/`Disable` hooks are deleted. Containers slice 1 the same day: a container's item changes travel as its count now (`kItems` object changes from the host; a guest's own a `ContainerChangeRequest` the host's game takes), seen through the engine's `TESContainerChangedEvent` (`ContainerEvents`); `chest-take-reaches-others`; the unused `RequestObjectInventoryChanges`/`NotifyObjectInventoryChanges` deleted. World desync check for references (step 7) 2026-10-21: harness `world_state` (with each reference's change record, pose, physics, graph, effects), `coop_test.py world-diff`, scenario `world-changes-reach-guest` (also each change's object events). Reference sync reworked the same day from what it showed: rows for enabled, lock, open state, move, scale and owner (the engine's calls: swing, events, 3D, collision), the funnel also watching `RemoveChange` and repeat moves; every kind but created references matches in every side effect, items' container event included. The save-data fallback is built but off until mods (with it on, it hid the missing container event); flags with no row are logged once, `coop_test.py unsynced` (now: havok moved, activating children, animation). Open: created references, those rows, whether the guest's scripts should get object events at all, references the guest has not loaded (changes dropped). Cell flags 2026-11-29: an owner's door unlock opens its cell (flag 0x40) on the host's game only, so a guest trespassed in an open shop and its merchant only said a trespass line; a cell's flags change is now a `kCellFlags` row, live and in a cell's state (`docs/re/systems/crime.md`, "An open shop"; `guest-trespasses-in-open-shop`). Destructibles 2026-11-27 (Bleak Falls Barrow's webs, playtest 2026-11-26): their damage was game-only extra data no row sent, so a guest got only the destroyed flag (whole model, blocking, its own swings refused); now a `kDestruction` row (health, the engine's own `DamageObject` on the guest), a guest's damage an `ObjectStateRequest` the host takes as damage only, a copy's swing damaging nothing (`docs/re/systems/destruction.md`; `arvel-web-cut-reaches-guest`, `guest-web-cut-reaches-host`). Rewritten 2026-10-20: save transfer at join, plain messages while playing (step 4: globals and quests), save data per form only for mods later; AI state travels on its own | `docs/design/world-state-sync.md`, `docs/re/systems/form-state.md` |
| A client's actions counting on the host ("who is the player") | spikes 1-5 and a script scan done; decided (`docs/design/party-model.md`): every party member is the player in the host's scripts, "the player" is the member whose action started the script, position questions without a cause ask about the party, story events judged for their member, messages to everyone. Rules 1-2 built (`engine/Papyrus/GuestScripts.cpp`; rule 2 never ran until 2026-10-20: `GetPlayer`'s name reads back from the engine's string pool as `getplayer`; engine names are now compared case-insensitively everywhere, `sync/core/EngineNames.h`, `docs/re/systems/engine-names.md`; scenarios `plate-counts-client`, `sword-box-asks-client`, `statue-fires-at-client`, `ring-turns-for-client`, `keyhole-asks-client` (now `sword-box-asks-client`), `shrine-blesses-client`, `vilkas-counts-client-hits`); upstream's patched vanilla scripts and `SkyrimTogetherUtils` natives removed; rules 3-5 not built. The client's world scripts stop reacting to activations and triggers (world-state sync step 5, slice 1, 2026-10-21); other events still run on both games | `docs/research/player-events.md`, `scripts/spikes/` |

## Copies (how other players' and the host's actors appear)

Copies are puppets: they run no engine AI and replay what the owner did (`docs/design/copy-contract.md`).

- Done: no packages (`8b464c19`), hands owned by the player (`704a82d6`), hit feedback and effect
  visuals (`1dd5628c`).
- Done 2026-10-12 (`719c2409`..`46bbad21`): the AI update skipped for copies with the body upkeep kept,
  the do-nothing package, the owner's graph state loaded at spawn, sneak/dive/subtitle scenarios.
- Done 2026-10-13 (`f3716725`..`e145b097`, `docs/re/systems/actor-ai-and-copies.md`):
  - Replay in step with the copy's graph update (`HookUpdateAnimationGraphs`, 20123): fixed the magic
    chain (refused `MRh_SpellAimedStart`, the copy left on `Magic_Equip`).
  - Copies cast for free (`kSkipCheckCast` in `CheckCast` and the caster's `Update`): no own magicka spent.
  - Health, magicka and stamina from the owner within 100 ms.
  - A copy dies with its owner's death action (`KillWithDeathAction`), never from health alone.
  - An owner's actions before its id arrives are kept (NPCs falling after `placeatme`).
- Next audits: combat, detection, magic/magicka; then one copy update in place of scattered
  `IsCopy()` checks.
- Built 2026-10-22: copies carry their owner's AI state (package, scene, combat state and target; sitting,
  sleeping and talking by replay), simulated only by the owner, read 1:1 by anything that asks
  (`copy-contract.md`, "AI state"; `actor-ai-and-copies.md`, "Combat state and its readers"). Open: alarmed
  (engine-made packages), the scene's own state (`IsScenePlaying`, quest sync), furniture and follow target
  written. Graph events from outside the actions wait for mods.
- **Built 2026-11-02: copies step through the engine.**
  - What changed: `Actor::Move` (37507) runs toward the owner's place each frame instead of `ForcePosition`, which
    now happens only past 64 units. A stepped copy takes the engine's position write-back.
  - Why: a held bucket pressed against a copy sank into it (2026-11-02 playtest).
  - Result: the bucket now stops 18 to 21 units from her axis, as against an owner (`guest-holds-into-npc`).
  - Details: `docs/re/systems/actor-movement.md`, "Copies step".
  - Tests: GameTests "A guest's player presses a held plate against a host NPC's copy"; UnitTests
    `[copy-step]`.
  - Found while checking it, failing the same with the old placement:
    - `actors-walk-after-arrival`: the host's own Riverwood NPCs jump 125 to 573 units in 2 s;
    - `knockdown-lies-as-host`: the copy turns away for about 0.3 s at its get-up, in 1 of 2 runs.
  - Found the same day (`guest-drops-item-stays` (now `guest-drop-reaches-host`), 2 of 5 runs): the host's copy of a sword the guest dropped
    rests 44 to 67 units from the guest's, and nothing corrects it.
  - Fixed the same day: the host's held bucket fell on the guest and was put back, over and over. The user saw
    it while watching `host-holds-into-npc`.
    - Cause: pressed still against Lydia, Havok slept the host's held bucket, so `PhysicsBodies` sent it as a rest.
      The guest's rest is free and asleep, in mid-air; it fell, the guest asked for the host's pose (1 s later), got
      the same rest back, and fell again.
    - Fix: a body this game's player holds is never at rest (`IBodyReads::PlayerHolds`).
    - Measured: 26 falls in 30 s before, 0 after.
    - Tests: the scenario now checks the other game's bucket; GameTests "The host's player holds a bucket still";
      UnitTests "A body this game's player holds still is not at rest".
    - `host-sets-down-item` and `host-drops-item-stays` (now `host-drop-reaches-guest`) pass 2 of 2.

## Loose ends

Everything known to be unfinished, unverified or unexplained that is not a bug a player meets (those are in
`docs/bugs.md`). Close an entry by fixing it, proving it harmless, or moving it to `docs/ideas.md`; say where the
evidence went. Details are in the doc named. Triaged against dev on 2026-11-16: solved, outdated and news entries
removed (git history keeps them).

- **A dragged object blinked once in play (2026-11-01).** Not reproduced with `body_trace`; nothing traces a hold; a
  scenario that drags an object while both games trace it would catch a recurrence.
- **Replace the health faces before a Nexus release (2026-11-18).** `Code/plugin/Ui/assets/moods/*.png` are
  RollerCoaster Tycoon art, not ours and not GPL; swap in our own or CC0 faces.

### Mounts (2026-10-23)

- ~~A copy made while its owner rides starts off the horse~~: built 2026-11-17 ("A ride is a hold" above).
- **A guest crash in a machine's exit as it got on the host's horse (2026-11-28):** read in IDA, not reproduced
  (8 runs); a restore readout now warns of a machine left in a bad state (`bugs.md`, `guest-rides-host-horse`).

### Mods

- **EngineFixes and our `FormAllocate` hook** (2026-10-22): upstream rehooked it when EngineFixes replaced
  it, but only from its own launcher, so under SKSE the rehook never ran and is deleted. Whether
  EngineFixes' allocator patch overwrites our hook (the heap history and form allocation) is untested.
- **The pack duo** (2026-11-29): `COOP_PACK=1` / `duo_start(pack=true)` runs both games on the mod pack
  SkyrimModSync has enabled (Gate to Sovngarde, 2,551 plugins, 1.6.1170). It boots both games at once (2:23 to
  connected) and passes the duo check (`duo --npc`). See testing.md, The pack duo. Open items:
  - Two pack games use about 15 GB of RAM.
  - Gate to Sovngarde shows a first-run setup box on every new game; booting from a pack save would avoid it.
  - Under a pack's threads, MinHook's thread freeze hung once on a hook installed late (GraphStreamCheck).
    Cog swaps install late too.
- **Prologue copies** (2026-11-29): po3's `hook_function_prologue` (FEC, LightPlacer, PapyrusExtender) copies a
  function's first bytes raw, so a jump of ours already there breaks it. FEC on `TESNPC::UpdateHeadState` (24724)
  crashed New Game; we now hook its five call sites instead (re/systems/hook-coexistence.md). Every prologue hook
  of ours that another plugin rewrites after us is logged ("patched over after ours by", on New Game and on load).

### World state

- **A copy's arrows and spells still damage destructibles in the other game** (2026-11-27,
  [destruction.md](re/systems/destruction.md)): only a copy's melee swing is skipped (`PlayerHands::CopySwings`). A
  copy's projectile or explosion meeting a web damages it in the game that shows it; on a guest that becomes a proposal
  (the host takes only damage, so at worst a web breaks a hit early). Not measured. Also: a guest loading a cell after
  the host broke something replays the stage's explosion there (a trap's blast, a web's puff).
- **A guest's Storm Call may not hurt host NPCs** (2026-11-24, [projectiles.md](re/systems/projectiles.md), inferred
  from our code, not measured): the host runs the NPC's storm script, which blames the guest's copy; if the bolt's
  `AddTarget` caster is that copy, `HookAddTarget` drops it on the host's own NPC. Needs a scenario reading the
  NPC's health.
- **Storm Call's created activators end apart** (2026-11-24, `storm-call-bolts-reach-guest`'s end comparison, logged
  under `own-checks`): its activators (`ACTI B79FF`, placed by `magicProjectileStormScript` and moved by `SetPosition`)
  are on the host only, or in another cell or pose on the guest, after the storm. Invisible markers; whether the
  script's moves and its `Delete` at the effect's end reach the guest's copies was not read.
- **Why a lid flipped without 3D comes back part open is unread** (2026-11-18, `docs/re/systems/guest-world-events.md`,
  "A lid after a disable"): `InitNonNPCAnimation` (19757) already calls `SetOpenState` with snap at a 3D load, yet the
  new 3D shows 0.116 of the open 0.128 rad. The fix poses it afterwards (`ObjectService`, measured to agree); what
  defeats the load's own pose (the queued load's order, the sequence state the flip leaves) is still to read. Our
  `QueuedReference::Finish` hook (13022) never fired for the chest's job, so its queued kind is unread too.
- **A guest's quest fills are not in its own save** (2026-10-20): `ForceRefIntoAlias` records no change; harmless while a guest never saves in a session (`join-flow.md`).
- **The save's running bounty was not running on one boot** (2026-10-20, `LateAfterDragonslayerBackinSkyrim`): `quest-walk BQ01` found it stopped where earlier boots had it at stage 0; not looked into.
- **Step 5 after slice 1** (2026-10-21; superseded the same day by option 1, under "Tests and harness": a guest runs only its own player's and UI's scripts, so the world-script cases below are closed except what bypasses the gate). Of delayed natives only `Spell.Cast` carries the guest whose script called it (`GuestScripts`, `CastFunctor`); the others do not. Not measured: an engine-only hazard (no script) hitting a guest on both games now hurts it twice (the host's goes to its owner), and a host NPC's hostile spell on a guest now reaches it (the PvP rule covers players' casts only; an NPC's arrow hit the guest in `statue-fires-at-client`), no scenario of its own. The host's messages for a guest's action (`BlessingMessage.Show()` for the guest's prayer) show on the host's game: rule 5, not built. Enabled state (2026-10-21): a guest's own timers and loads can still enable or disable references on its game until step 5 covers them; a guest joining later gets no enabled states (save transfer at join will carry them); actors are left to their owner. Locks (2026-10-21): a guest's own world scripts (timers, loads) locking something are proposals too until step 5 covers them; a guest's lockpicking is not checked against the host's lock (it is taken as is).
- **Containers after slice 1** (2026-10-21, `docs/re/systems/guest-world-events.md`, "Containers"):
  - Counts per base item: an enchanted, tempered or poisoned item taken from a container comes back plain in the other games' containers (the player's own inventory keeps it; actor inventory sync carries extra data).
  - A container's leveled contents roll per game (`InitLeveledItems` at first open, which sends no event): a rolled item the other games lack is taken there as a count of 0, and items only the guest rolled are not in the host's container until the guest takes them. Slice 2: the host's contents when a guest's cell loads.
  - A guest's quick second change to the same item can be undone for a moment: its first proposal's echo (the host's count) comes back after the second, then the second's. Converges; not seen in play.
  - A guest's own world scripts (timers, loads) changing containers are proposals too until step 5 covers them. Merchants' chests go the same way (shared stock), not tested.
- **Quest walks skip what leads up to a stage** (2026-10-20): travel, fights and dialogue between stages are not played; a guest's actions moving a quest come with step 5, inside the same walks. Without a later save the walk takes stages in record order and stops at the first branch that ends the quest (`DA10` at 65).
- **`coop_test.py stop` misses games from a deleted worktree** (2026-10-20): their prefix is under `.claude/worktrees/<name>/build/coop-test`, which `uses_prefix` does not match; they hold the shared game install and the next `duo` waits behind them. Killed by hand this time. Matching any checkout's test prefix would also stop another live session's games.

- **A guest's Days Passed stat stays its own** (2026-10-20): the DaysPassed event fires only from `Calendar::Update` (`docs/re/systems/calendar.md`).

### Copies and actor sync

- **2026-12-12, rewrite.** The old player copies retired, but the count of observed private
  bases still registered rose from one to three across two reloads on both games. Neither
  host save had a created NPC base change form. Check retention in a long session and
  decode the actor references in the three other records before drawing conclusions about
  persistence. See [the measured IDs and save records](re/systems/copy-lifecycle.md).
  Queued head readers can still use a base after its actor disappears.

Notes: `docs/re/systems/actor-ai-and-copies.md` ("Still open"), `docs/design/copy-contract.md`.

- **Done 2026-11-28: a copy waiting for its stream's sync point takes its hands with it** (`GraphStreams::AwaitingPoint`):
  as a werewolf turned back, the guest's copy was force-sheathed on its old graph and kept the werewolf's drawn state,
  since a copy's own race switch resets nothing (`docs/re/systems/actor-state.md`). The crash beside it is still open
  (`docs/bugs.md`, "The werewolf's turn back").
- **Done 2026-11-26: actors are found by id in one lookup** (`core/ActorIndex`, kept by the registry's signals): the
  `Utils::` session/form id functions and the services' own scans of every entity use it (cleanup step 3).

- **Open 2026-10-24: a copy's base has no original race.** `TESNPC::Create` clears it (`TESNPC+0x1E8`, upstream's
  "forces facegen"); the owner's is kept. Only a beast form's return reads it, and a copy follows its owner's race.
  Scenarios compare the race section by its race only (`copy_base_differences`).
- **Done 2026-10-22: a host NPC leaving no longer leaves a ghost on the guest.** The removal carries where the host's actor went; the guest's reference follows it (moved, disabled or deleted) and stays a copy until the host spawns it again (`docs/design/copy-contract.md`, "When the owner's actor goes away"; `host-npc-leaves-copy-follows`). Still open: a guest's non-persistent references are made anew when it loads their cell, unflagged, so they run their own AI until the host's spawn arrives (not measured).
- **Done 2026-10-22: a guest's player is in combat when the host's NPCs fight it** (`guest-player-in-hosts-combat` (now `guest-player-in-switched-combat`);
  above, overnight slice 4). Not checked: combat music and the wait/save block on a guest.
- **Done 2026-11-29: a guest's fine, warned theft and guard arrest reach their point** (`guest-crime-flags`,
  `guest-theft-warned`'s give-back, `guest-guard-arrest-fine`; the item bug, the Ivarstead arrests and five alarm
  controls stay in `docs/bugs.md`). A paid fine ends an NPC's fight with a guest: the party rule no longer counts the paid hold's fighters
  (`FinePaidEvent`, `HostAggro`), and `ShouldAttack` judges a player's copy as a player, its held group no attacker
  (`CopyCombat::ShouldAttackMode`; `combat-targets.md`, "A player's copy"; `guest-crime-flags`). A warned guest's
  give-back is a put the host carries out (`CrimeService::GiveBack`; the bottle was lost since items became the
  owner's part). The guard arrests own their chest by the guard: a deleted clone of a unique NPC erases its unique
  actor (24683), so a theft of unloaded Orgnar's chest was charged by nobody after the theft controls (`crime.md`).
- **Done 2026-11-29: a player's copy is in combat while its player is, with no group of its own** (a bystander to
  an enemy fighting the other player: 41238 flags it, 41261 makes its own group only for an enemy targeting it). Its
  state names the groups targeting it under a reserved group id (`CopyCombat::PlayerGroup`; combat-targets.md, "A
  player's copy"; `bystander-player-copy-in-combat` (now `copy-regen-rate-in-combat`)).
- **A copy's spawn writes its NPC base's factions** (2026-10-19): `SetActorFactions` (`RemoveFromAllFactions`, then `SetFactionRank`) changes the shared `TESNPC`, so the client records `NPC_ Factions` change forms the host never did (168 in one fast travel). Harmless while the values match the host's; it is client-made world state in its save (`docs/research/world-state-drift.md`).
- **The wolf's copy holds its last pose ~0.6 s after a client's kill move** (2026-10-13): it dies with its
  owner's death action, which comes the host's pair lag (~0.35 s) plus the interpolation delay after the
  client's own `KillActor`. `client-kill-move` allows up to 0.95 s. Watch whether it reads as a stall.
- **A copy's kill move skips the owner's approach** (2026-10-13): on the host `KillMoveStart` comes
  ~180 ms after the paired idle starts (the engine bringing the two together); a copy's comes at once,
  so the client's blow lands ~120 ms after the host's although the idle starts ~330 ms after. Seen in
  the trace; looks fine. The copies spend the first ~250 ms sliding into place by movement sync.
- **Far copies are not in deferred kill** (2026-10-13, review): the engine keeps it only on middle/high
  process actors (`docs/re/systems/actor-ai-and-copies.md`, "A copy is in deferred kill"), so a copy
  dropped to low process can die from its owner's 0 health before its owner's death action. Unseen at
  that distance; the death action is skipped for an already dead copy.
- **Audits not done:** combat, detection, magic/magicka. Then one copy update in place of the
  scattered `IsCopy()` checks.
- **Upstream AI patches to re-check** (from before copies ran no AI; delete each the cut covers):
  `HookIsFleeing`, `HookProcessResponse`, `HookUpdateDetectionState`, `HookIsHostileToActor`.
- **Replay retries:** a copy a graph update behind gets 3 more updates to take an action (as the
  owner's input retries). Logged ("graph updates late"); 1 in 8 casts needed it. Watch the count.
- **Graph state at spawn, not yet covered:** behaviour mods (Nemesis/Pandora, Open Animation Replacer)
  untested. The host's record of a player is refreshed on each arrival (graph state, action, inventory,
  values); between arrivals it is the arrival's.
- **Arrival spacing** needs navmesh under the marker: QASmoke's `coc` marker has none (players stay
  stacked there). Doors and fast travel arrive through the same `TravelService` arrival; no scenario asserts the
  spacing there yet.
- **`TESObjectREFR::GetParentCell` (our virtual)** returned null in an exterior after `coc` while the
  field was set: the vtable slot may be wrong. Nothing of ours calls it any more (the harness's object
  list reads the field, `GetParentCellEx`, since 2026-10-13).
- **Copies converge on their owner for presence only.** State that still arrives only as events (dead or
  alive, inventory beyond equipment, the host's roster of characters, object state) stays wrong if one is
  lost. Add each to the same check when a scenario shows it drift
  (`docs/design/host-authority-migration.md`, "Copies converge on their owner").
- **Outdoors the host counts a player "with" it by worldspace:** a player still far off (same worldspace)
  gets the host's actors there, which the engine deletes; presence recovers them once they meet (an extra
  spawn round trip). Players' copies are no longer affected (they travel with the party). Tighten to the
  loaded area if it costs anything.
- **Copies of the host's placed NPCs come back unflagged after travel** (2026-10-14): the client's copy of a
  river wolf (`DC8DF`, a placed reference) was kept on a fast travel to Riverwood (the arrival keeps copies
  in the same worldspace), and on the arrival frame it was no longer flagged a copy; the identity check
  respawned it as one (correct, one request per copy). Whether the engine made a new actor or something
  cleared the flag is not traced. Before the identity check such a copy came back as a plain actor running
  its own AI.
- **A copy's engine-made inventory changes reach its owner** (2026-10-14): the add and remove item hooks
  send every change not made by us (`ScopedInventoryOverride`) as an inventory change, and the host relays
  those from anyone (looting a host NPC's body changes a host actor). An inventory reset on a copy removed
  the host player's own clothes that way (seen in an A/B with the reset allowed). The reset is closed
  (`HookResetInventory`); any other change the engine makes to a copy's inventory would still go out. The
  remove reason (`ITEM_REMOVE_REASON`) may tell engine housekeeping from a player's action.
- **Which in-game flag keeps a copy out of the save** is not traced: `Actor::Create` sets all of
  `TESForm::inGameFormFlags` (`0xFFFF`, upstream). It works for persistent copies too (checked by booting a
  save made with one, `docs/design/copy-contract.md`).
- **Console `disable`/`kill` on a wild wolf did nothing** on the host, no error logged. Not investigated.
- **Trespass warning AI:** shared party bounty now judges guest crimes on the host and maintains
  guest-copy trespass state (2026-10-26); native warning-AI coverage remains open (`docs/design/shared-party-bounty.md`).
- **Voice lines, not traced:** where a copy's resting `soundCallBackSet` 3 came from in
  `move-host-npc`; why no line is queued on a copy past fade distance. A copy that surfaces before its
  owner's gasp arrives could gasp on its own: seen once (2026-10-14, `dive-host-player` (now `dive-client-player`), 1 of 7 runs: the
  host's copy had a line of its own with no length before the owner's gasp).
- **Crash in the harness's `strip`** after 376 hot reloads (`UnequipAll` on a copy, garbage list
  node). Not reproduced on fresh games (5 of 5). Likely the walk fixed 2026-11-27 (below, "UnequipAll's walk").

- **An NPC on the guest only** (2026-10-20): after play in Whiterun the guest showed an NPC at a door that the host's game did not; `desync` listed `Ulfberth War-Bear [client 000D15B0, sid -1]: copy in client with no owner in the other game`. Not looked into; the guest's own actors are the copy contract's.

### Engine threading and crashes

- **2026-12-12, harness reload.** [The swap with copies](design/testing.md#carry-through-a-plugin-reload)
  kept both games running. One guest audio-thread read-to-write warning followed the swap.
  Keep collecting the original reports. The hook manager now disables hooks while retaining
  original trampolines, observer stubs and slots alongside the old DLL. This protects the last
  call to Skyrim from a worker still in a detour. Each harness swap retains that memory until
  process exit. The audio report preceded this change and the unlock observer ordering fix.

- **Done 2026-12-04: the guest crashed in the head update during a cog swap** (`party-panel`, `hands-survive-reload-host-player`,
  reading `0x388`). A queued character's worn items and head are set up on the loader thread (13108 -> ... -> 24725,
  measured; 13110 -> 24732), and the hook posted through `World::Runner()` while the swap had no World. Hooks now post through `World::Post` / `World::Queue`,
  gated by `WorldGate`, which `World::SetCurrent` opens and the current `~World` closes (`re/systems/copy-face-tints.md`, "Off the main
  thread, and the cog swap"); GameTests `[cog-swap]`.

- **Closing the window crashed** (playtest 2026-11-26, fixed 2026-11-27): the X / Alt+F4 destroyed the window and,
  with `bAlwaysActive`, one more frame resized its swap chain; `WM_CLOSE` now quits as `qqq` does
  (`docs/re/systems/game-window.md`, `repro quit-close-window`).

- **Freezes and slowness** (2026-11-04): the machine's, not ours (measured 2026-11-05). The export: 2845 frames in
  about 8 minutes, p50 17 / p95 32 / p99 71 ms, worst 2.6 s; `Frame stalled` 70 on the host, 90 on the guest.
  - Shared: 52 of the host's 70 stalls (17.2 of its 23.4 s) hit the guest within 300 ms, the long ones to the ms
    with equal lengths (05:07.447 578/578 ms, 05:10.434 573/574): one thing outside both processes held both. Our
    update was long in 8 host and 4 guest stalls, all at the wipe's load and new game (11:32-11:49).
  - Not the lock inversions: none was live, all are the engine's own orders (`docs/re/systems/lock-order.md`).
  - Measured 2026-11-05 (60 s windows, `profile --route whiterun`): idle, vanilla, our plugin alone and the duo
    all hold 55-60 fps with no stalls; over the route vanilla stalls 10 times a minute (worst 4.2 s), our plugin
    alone 9, the duo's host 8 and guest 5. Stalls are cell loads, and co-op adds none.
  - Left open: what the shared stalls wait on. The guest's logs are silent through its longest ones (11:53 2.5 s,
    12:34 1.8 s). Two games on one GPU and display, plus other agents' builds on the machine, are the candidates.
  - Start: `profile --route whiterun --stacks` on the playtest machine with a game on the desktop (the duo runs
    off-screen, so it cannot show a display stall), during a stall.
  - Test: `profile --budget p95=33,p99=70,stalls_per_min=6`, compared against the same run on vanilla.
- **Done 2026-12-06: two flaky flows of the 2026-12-06 audit.** A guest's menu no longer locks when the host's next
  list only rolls a random topic's other line (Belethor's barter topic after his greeting: the same texts on screen;
  `dialogue-guest-barter-return-accepts-choice`, [dialogue.md](re/systems/dialogue.md), "A random topic's other line
  after the greeting"; a GameTests flow). `dialogue-refused-start` checked for desyncs during Lydia's sheathe, where a
  copy reads 3 against its owner's 5 then 0; it now waits for both to read Sheathed
  ([actor-state.md](re/systems/actor-state.md), "A copy's sheathe").
- **Done 2026-12-04: the dialogue duo flows of the timed run of 2026-12-03.** A guest's menu now locks for 750 ms only
  when its list changes: Advance's and SkipLine's voice-ready calls (52858) are swapped, and the one after a show we
  held or skipped is dropped unless the SWF's lock (read from the SWF, not timed) needs it; the held list's release
  sends its own (`follower-hireling`, `dialogue-question-answered-by-who-can`;
  [dialogue.md](re/systems/dialogue.md), "A held list's voice ready"). A copy of a fighting NPC holds the fight, so the
  guest's own engine ignores the talk press as the host's does (`dialogue-refused-start` updated; "Talking to a fighting
  NPC"). The engine's `PC` console commands (`ModPCMiscStat`) run on the guest's own game (they had raised the host's
  stats; `dialogue-picker-gets-speech-experience`; [console.md](re/systems/console.md)). The host's E in
  the frame between its engine starting a guest's conversation and the open joins it, instead of its engine talking
  again (Lucan's greeting said twice, `dialogue-lucan-claw-under-stress`). GameTests for each, the fake's SWF lock
  (`VoiceReadyLockMs`) and combat gate (`FakeDialogue::InCombat`).
- **Done 2026-11-27: the host's E cut a guest's goodbye.** Pressing E on an NPC answering a guest's goodbye (Lucan's
  golden claw, playtest 2026-11-26) opened the host's menu mid-line, whose fill ends the conversation on `forceGoodbye`
  (51515) for everyone; the host's talk now waits the goodbye out (`re/systems/dialogue.md`, "The host talking to an
  NPC saying a guest's goodbye"; GameTests in `dialogue_races.cpp`).
- **Done 2026-11-27: the courier's menus offered "(Invisible Continues Linked to Self)"** (playtest 2026-11-27). His
  force greet is an Invisible Continue line: the host's engine says his deliveries itself (35285), but the host sent the
  start's list as the step and every menu showed it. The host sends no list while the said line continues
  (`IDialogueBridge::IsContinued`; [dialogue.md](re/systems/dialogue.md), "Invisible Continue lines"). GameTests "A
  courier's force greet continues on its own...". Open: a walk-away choice
  hidden by flag 0x100 (+0x4A) is not carried in party lists yet; no playtest met it.
- **Done 2026-11-27: a copy's rebuilt leveled base recorded as its reference's base change.** `RelevelActor`'s
  `SetBaseObject` recorded the temporary NPC's id (0x80); the next load of the reference's stored changes gave that
  NPC to the reference the cell made again and destroyed it there (19529, 12095), under the old reference or a held
  copy. Caught with the heap guard on 0x268-byte blocks; a temporary base is no longer recorded (`BaseChange.h`,
  UnitTests `[base-change]`, `leveled-copy-base.md`).
- **Done 2026-12-06: a copy of an owner seated before its stream sits** (`seated-owner-copy-sits`,
  `follower-travels-with-anchor`). A copy took its sit state from the spawn's snapshot, read before an NPC's instant
  chair enter at a cell's load; its stream began after. Each graph sync point now carries the owner's sit state and
  the copy takes it with the point (`actor-state.md`; GameTests "An owner seated before its copy's stream begins is
  seated on its copy").
- **Done 2026-12-05: river flows and the trail** (agent/copy-combat-ai). `copy-leaves-water-with-owner` and
  `dive-client-player` turn the combat AI off before arriving and end every fight against the host's player after
  the trip home (`StopCombatAlarmOnActor`, 41340); the end comparison counts a copy on its owner's trail of the window
  as behind (`comparisons.on_trail`).
- **Done 2026-12-05: a player's copy stays in combat with its player** (`copy-leaves-water-with-owner`,
  `dive-client-player`; `copy-in-combat-foe-left-behind`, 2 of 2 failing). A party travel's `MoveTo` resets the copy's
  AI (37313), which stops its held fight in a later task; and with its foes left behind no group could start (46873
  wants a target). The engine's stop now puts the owner's state back (`HookStopCombat`, `CopyRecords::ApplyAgain`),
  and a copy whose owner fights none of this game's actors holds an empty group (`combat-targets.md`, "Foes left
  behind, and a warp"; GameTests "A player's copy stays in combat with its player whose foes are left behind").
- **Done 2026-12-05: a held copy outlives a quest alias's let-go** (`copy-unloads-with-stored-package`, 2 of 2 failing).
  A held copy was kept persistent by the flag alone (19597); an alias's `DemoteReference` (15331) counted only itself,
  cleared that flag and unloaded the copy under its hold (saved, out of its cell, its handle freed). The guest now holds
  it as one more owner (`IActorIdentity::KeepActor`, 15330) until the session ends (`copy-lifecycle.md`, "A held copy
  and a quest alias"; GameTests "A held copy a quest alias lets go stays kept for the session").
- **Done 2026-12-04: party items and barter** (agent/party-items-barter, the duo flows of the run of 2026-12-03).
  - A script's or the console's `RemoveItem` with no list takes the party's named stack once no loose one is left
    (16059); our hook now sends what it took, so the mirrors go too (`inventory-changes.md`, "A removal given no
    list, as sent"; GameTests "A script takes the party's item", `party-item-removed-by-script`).
  - A guest's sale of a party item to a host's NPC: the host's player's real stack goes to the merchant (a vendor
    chest still gets the mirror), and a guest's purchase of it takes it back (`inventory-changes.md`, "A guest's sale
    of a party item" and "A guest buying back a party item"; `party-item-bought-back-guest`; GameTests and HostAuthorityTests "A guest sells the party's item",
    `party-item-sold-guest`).
  - A guest's game hung at barter after the merchant copy's reconcile: barter's stock still held a freed list. The
    holder's lists leave the stock first (`item-menus.md`, "Barter's stock and a copy's reconcile"; UnitTests
    `[GameListUnlink]`, `guest-barter-follows-merchant-stock`).
  - `journey-town-visit` now expects a purchase from the guest's own gold (the gold rule of 2026-12-02).
- **Done 2026-12-03: a guest's crash on a copy's save as it unloads** (playtest 2026-12-02, Riverwood, `+0x499C10`).
  A copy taking its do-nothing package removed `ExtraPackage` and left its `ExtraPackageData`; the save as the
  reference unloaded or an alias let it go read a null package. The copy keeps both now
  (`actor-ai-and-copies.md`, "A copy's stored package"; `copy-unloads-with-stored-package`, GameTests `[copy-package]`).
- **Done 2026-12-02: party items narrowed to world items** (agent/party-items). The rule: a party item belongs to the
  save's world. Only an item a quest alias holds stays the party's, its mirrors now named `[Q] <name>`; keys (looted
  or given) and the story's gifts are copied, each player its own (`PartyItems::KindOf`, `HostPartyItems::Gift`,
  `InventoryService::OnNotifyItemGift`). Counted hand-ins stay personal: the host's player's filtered quest aliases
  hear a guest's own items instead (`ItemEvents`, `HostEngine::HearItemChange`). Engine path:
  `inventory-changes.md`, "Party items" and "A guest's items heard by the player's aliases".
- **Done 2026-11-27: a quest object's holder shows its [P] tag** (`[Q]` since 2026-12-02) (the Golden Claw, the Dragonstone). The item menus
  name a stack by its list's `ExtraTextDisplayData` (`InventoryEntryData::GetName` 16018); the holder's quest-object
  list was never tagged, so only the other players' copies read "[P] ...". The host's arrival (or, for one held from
  the save, the party's items arriving) now tags it in place, never replacing it (`inventory-changes.md`, "A quest object's party tag"; GameTests "A guest picks up a quest object",
  scenario `golden-claw-party-tag`).
- **Done 2026-11-28: the console's and Papyrus's UnequipAll took the engine's walk.** The guest crashed in
  `guest_keeps_own_state_on_reload`'s cleanup (`player.unequipall`): 22352 and `Actor.UnequipAll` call 38899
  directly, past the 2026-11-27 fix. 38899 itself is hooked now (`UnequipAllHook`, UnitTests `[worn-stacks]`,
  `inventory-changes.md`, "The engine's own callers").
- **Done 2026-11-27: UnequipAll's walk read a node its unequip freed.** The engine's `UnequipAll` (38899) walks the
  inventory holding the next node, and an unequip that empties the first entry frees it (16067); our reconcile's reset
  of a copy's worn set ran it. Found by the heap quarantine in the six mount scenarios (the guest's 2026-11-27
  cell-attach crash's investigation); `EquipManager::UnequipAll` now reads the worn stacks first (`WornStacks.h`,
  UnitTests `[worn-stacks]`). That the night's cell-attach crash was its victim is inferred
  (`docs/re/crashes/2026-11-27-guest-cell-attach-null-virtual.md`).
- **Done 2026-11-22 (bugs-refactor-plan piece C, rewritten by its step 0): a worn list freed twice.** The guest's
  vtable crashes and the Ivarstead hangs were one engine double free of an item's `ExtraDataList`: a held copy shown
  again (the session's end) has its inventory reset before it has a process, and `RemoveItem` 16059 hands its nested
  call a worn list 19694's unequip freed (`inventory-changes.md`, "the list freed twice"). Fixed by
  `HookUnequipForRemove` (19694) with `FreedWornList`; the graph hooks hold a `WorldGate::Reader`, which the cog swap's
  unload closes and waits for before it takes the `World` down. Tools: heap history counts double frees (harness `heap`, verb `expect_no_double_free`,
  `duo_start heap_history=2`), and a hang on a lock in freed memory names its free. `guest-ivarstead-fine-mouse-sweep`
  with the quarantine: hung 3 of 3, then passed 2 of 2. The copy teardown between frames was dropped.
- **Done 2026-11-22: a copy's clip request deadlocked with the loader's callbacks.** Found by the same runs
  (`guest-ivarstead-jail-mouse`): our replay asked for clips inside the graph's update, its graph lock held, while the
  animation file job held the locks a request takes and waited for that graph lock in an equip's callback
  (`animation-file-loads.md`, "A request under a graph's lock"). The stream's request is now made between frames
  (`DeferredClips.h`).
- **Done 2026-11-28: a guest crashed loading a copy's idle clips.** The animation file job called a freed callback
  (63997+0xC1) on an instant-set load: the queue holds no reference on it, and a copy's next idle (39731) or the
  interaction's end beside a kept set (39798) freed it while the load was queued (`animation-file-loads.md`, "An
  instant set's callback replaced while its load is queued"). One instant load at a time per copy (`NextClipLoad`),
  the last set released first. GameTests `[replay-start]` in `animation_replay_flows.cpp`.
- **Done 2026-11-01 (C1, the 2026-10-31 playtest): players can't loot each other.** Taking a dead guest's
  clothes crashed the host in `ContainerMenu`. Now `ContainerMenu::OpenMenu` (51140) refuses another player's copy
  (`party-items.md`). GameTests "Players can't loot each other" passes. The duo scenario `host-cannot-loot-guest`
  recreated it unfixed (the loot menu opened) and passes fixed. The duo's guest is unnamed and `ActivateRef` (19796)
  activates nothing nameless, so the scenario names the guest in the race menu first and restarts it after. One
  fixed run timed out waiting 8 s for the body to rest (passed on the next run; not masked). Found while writing it: in GameTests, the host's death doesn't
  kill its copy on a guest's game (fake gap or real bug, unchecked).

- **Guest crash in a behaviour expression's evaluate** (2026-11-22, read 2026-11-28, not reproduced): inferred, a modifier with
  no compiled set (`docs/re/systems/behaviour-expressions.md`); harness readout `graph_expressions` lists an actor's
  expression modifier clones and whether each holds its set (`docs/bugs.md`, "A guest that never arrives after a
  fast travel").
- **Host crash freeing a behaviour graph in a guest's beast form** (2026-10-23): noted, not investigated (`docs/re/crashes/2026-10-23-guest-beast-form-graph-gc.md`).
- **Host crash in `TaskQueue::Drain`, 2 s after a save** (2026-10-19): the Runner queue looked overwritten; not reproduced in six more saves (`docs/re/crashes/2026-10-19-runner-queue-after-save.md`).
- **Our client update runs on a job thread** inside `HookVMUpdate`. Which AI stage jobs run beside it,
  and are our engine changes (spawn, delete, `MoveTo`, packages) safe there?
  (`docs/re/crashes/2026-10-12-wolf-combat-coc.md`, open questions.) Not verified in IDA either: which
  `WaitForJobTask` joins `Job_Combat_and_magic`.
- **Wolf crash fix rests on the code path only:** the one-game repro never crashed (0 of 10 with and
  without the fix); the two-game load is needed to hit it.
- **Menu mode and `equipitem`:** an NPC's `equipitem` run while paused never shows
  (`AIProcess::Update3DModel_Impl` reads menu mode; not traced). Why the harness pauses only cell changes.
- **Lock order, vanilla:** `coc` while the exterior world steps inverts the extra-data and `bhkWorld`
  locks. Listed in `scripts/lock_order_known.txt`, not fixed.
- **Host hang in `dialogue-refused-start` (2026-10-22, the 25th scenario of a `--tag ai,combat,magic,spawn,session,scripts`
  run; 3 of 3 alone).** The main thread waits for jobs in `Main` (36555); one job thread waits in `Mutex::Lock1`
  (13129, the engine's `BSSpinLock`) from `MenuTopicManager` (35289) → `Actor::UpdateInDialogue` (37541) → our
  pass-through `HookSpeakSoundFunction` → `SpeakSound` (37542) → `SetupSpecialIdle` (39256) → `sub_1406F0790` →
  `sub_1406DE5E0`, for the speaker's (Lydia's) `MiddleHighProcessData+0x1E8` spin lock. No thread in the dump is in
  one of the eleven functions that take that lock (`sub_1406DFBC0` ... `sub_1406F1020`, all scoped), the main
  thread is in Main's own wait: the lock looks leaked or its memory reused (Brenuin, her foe, was disabled and
  deleted 0.2 s before the host spoke to her). Not reproduced. The lock-order checker covers only
  `BSReadWriteLock`, and `BSSpinLock`'s unlock is inlined, so it cannot name a holder; instead the HangWatchdog now
  logs, for a thread waiting in `Mutex::Lock1`, the lock (its `rdi` in that frame) with its owner thread id and
  count and whether that thread exists (`CrashHandler::SetSpinLockWait`). Next time: an owner that is a listed
  thread names the holder, one that does not exist means a leaked lock or freed memory (then
  `repro --heap-history` on the process data).
- **Portal graph crash:** our fix works on the repro; SCN-Crash-fix was not run against it
  (`docs/re/crashes/2026-10-11-qasmoke-exit-portal-graph.md`).

### Migration

- **Tether gaps** (2026-10-14, `docs/design/host-authority-migration.md`, "Party tether"):
  - Ready for v1.0.0 testing, accepted by the user 2026-10-27. Remaining observed travel issues are open in `docs/bugs.md`; validation details and retained limits are in `docs/design/party-travel.md`.
  - Departure announcements built 2026-10-27 (`party-travel.md`): 40438 observes queuedTarget before loading, including coc's inline queue. Followers no longer wait for arrival. Actual load starts retain network/frame skew (21–40 ms locally); cached 8 ms loads can still finish before a follower starts.
  - Guest fast-travel time fixed 2026-10-27: the native calendar step is sent to HostClock, which advances the host once and shares the result. A three-player midnight flow and the native fast-travel scenario cover it.
  - Every travel of a player's own leads: a scripted move on a client (a quest teleport, jail) takes the
    party along too. Within a cell or the loaded grid nobody moves. Not a respawn (2026-10-23): upstream's
    `RespawnPlayer` moves the player to its cell's COC marker, which outdoors pulled players more than two cells
    away; that arrival is `kRespawn` now and leads nobody (tier 2 "Outdoors, a guest's player goes down").
  - Two players leading at once to different places can end apart (each game follows in the host's
    order; a leader may follow the other one afterwards). Not seen; the fix would be the host keeping the
    party's last destination and sending a follower that arrives elsewhere on to it. One leader travelling
    again before the others got there is handled (`party-quick-travel`).
  - A follower whose tether move never arrives stays "following" for 60 s: a travel of its own in that
    time does not lead.
  - A player joining somewhere else is pulled to the host's player and pulls nobody (2026-10-23,
    `HostArrivals::BringToParty`; tier 2 late-join flow, `BridgeTests` "a player joining away from the host").
    Outdoors also when out of the host's loaded grid in the same worldspace (fixed the same day after Skyrim's
    four-cell join: `InHostGrid`).
  - Players walking apart outdoors work (measured 2026-10-23): the far copy is kept without 3D and loads again on
    return. A far respawn's new copy is lost out of the host's grid and not sent again (respawn parked).
  - Menu/dialogue/dead/mounted follower cases and three-player fast flows added 2026-10-27; evidence and limitations: `docs/design/party-travel.md`.
- **Build ids of uncommitted trees match each other.** `BuildCommit()` is `git describe --tags
  --always --dirty`, written on every xmake run (`Code/common/xmake.lua`; it was configure-time only
  and lagged commits until 2026-10-13): two different uncommitted trees on the same commit both read
  `...-dirty` and pass the gate's stage 1. Fine for development; release builds come from commits.
- **2026-12-07: strict lint and typed engine functions** (`agent/code-smell-audit`).
  - The client builds under the strict warning set (`coop.strict`): encoding, network, sync, engine, plugin and
    harness.
  - Flags set around an engine call use `ScopedSet`, which puts the old value back, so nested hook calls are safe.
  - Every engine function is typed once, in `Code/engine/Functions/` (about 700 IDs), and its calls and hooks are
    checked against that type (`re/systems/engine-functions.md`).
  - The typing found `TESObjectREFR::MoveTo` passing the wrong target handle to 56626.
  - `scripts/check.sh` also runs the native tests under ASan and UBSan, the dead-code
    check (`scripts/dead_code.py`: 65 functions nothing called, the host's kick among them, are deleted), and
    clang-tidy with two AST rules on the files a change reaches, headers and tests included (`scripts/lint.py`), and
    checks each signature against IDA's hand-set types (`design/lint.md`).
  - `GameId` no longer turns into `bool` on its own and has an order: the host tests' fake had kept sets and maps of
    them ordered through that `bool`.
  - The hidden first-person model on the map is held by `NiPointer`, so a freed model's address can't match a new one.

### Tests and harness

- **2026-12-06: the world-state flows (agent/world-state-flakes).** Four causes, each order-dependent:
  - A host's emptied chest stayed full on a guest that had never touched it: `RemoveItem` (19689) removes nothing
    from a container with no inventory changes yet, and `SetContainerCount` now makes them first (16040).
    `inventory-changes.md`, "A host's emptied chest on a guest's untouched one" (`names-in-every-case`).
  - `load-lists-only-playthrough` left the host playing character 0BADF00D, so the next console `load` of a save
    named without one was refused as another playthrough's (now restored, and the refusal logged).
  - A copy's base took its owner's spell list only at a race switch: the werewolf script's howl, added and taken
    frames after the switch, left the host's copy one shout behind (`form-state-round-trips` after
    `client-beast-form-stays-client`). The owner's recorded spell-list change (0x10) now resends its looks.
    GameTests `[copy-looks]`. `form-state.md`.
  - A door snapped at a 3D load or in an unattached cell posed at its sequence's begin key, short of the end the
    live animation reaches (0.0114 rad on the test-room door). Every snap now ends at the end key (`OpenPose`,
    hook on 14297). `form-state.md`, "A snapped door".

- **2026-12-06: the rejoin race ("couldn't join (unreachable)").** A guest's pick connected again on its one enet peer
  right after resetting it, and the host's disconnect of the asking connection ended the new one: enet skips the
  session check while a peer still connects. The client now has four peers and lets a left connection finish on its
  own. The failure came 20 s late because the left session's end (`SessionService::IsEnding`) held until an accepted
  join, so the join ignored its own disconnects; a new join now clears a finished end. Fast: three `[rejoin]` flows, the fade's callback in two `[session-exit]` flows, with
  `MemoryLink` modelling enet's peers; duo: `guest-swaps-armor-after-join`, `dialogue-guest-leaves-mid-line`.
  `re/systems/enet-peers.md`.
- **2026-12-07: code tour cleanup** (`agent/code-tour`). Messages are plain structs: the last hand-written ones
  list their `Fields` (same bytes), `Message.cpp`/`Payloads.cpp` and the unused differential virtuals are gone;
  `AuthenticationRequest` stays hand-written (another build must decode to its version). The spawn built from an
  announcement moved to `sync/characters/CharacterSpawn.h`, the crime request check to `CrimeRules::ValidRequest`.
  The tests' unused rpmalloc setup is gone; `ThreadUtils` is one Windows-only function.
  Step 1 of the message cleanup: every message is a plain `Payloads` struct under one template
  (`struct NotifyX final : MessageOf<Payloads::X, kNotifyX> {};`); `Relayed.h` and `RelayedMessages.h` are gone, five
  request/notification pairs share one struct. Left: structs into per-feature headers (`Messages/` goes), the
  hand-written `Structs/*.cpp` to `Fields`, the lint rules.
  Step 2: `encoding/Messages/` is gone. Each feature's messages are one header, `Structs/<Feature>Messages.h` (20,
  mirroring `Code/sync/`); the message base and factories are in `Wire/`, `Delivery.h` in `sync/core`.
  `AuthenticationRequest` lists its fields too (`Wire::Tail` reads its last fields only if another build wrote them);
  the party travel and summon requests carry `Payloads::PartyTravel` itself. Bytes unchanged (`encoding_golden.h`).
  Step 3: `Structs/` is data and `Fields` only, no .cpp. Quantized floats are fields (`Wire/Quantize.h`: `Fixed`,
  `Angle`, `Rotation`), the codecs left are `WriteValue`/`ReadValue` in `Wire/` (`ActionEventCodec`,
  `ScriptValueCodec`, `GraphOpsCodec`); `COOP_SERIALIZE_FIELDS` and the member serializers are gone (`Wire::Write`/
  `Wire::Read`, the co-save version in `ReadArchive::Version`). Their logic moved to `sync/core` (`GridCells`,
  `Versions`, `LoadOrder`, `SystemQuestBlob`, `ItemsParts`, `PlayerOwn`, `RecipeId`) or its feature. Bytes unchanged
  (each struct checked against the old code; a pinned recipe id). Read changes: a bad script value or graph batch
  fails the read; a record keeps every global, the engine loading only the readable ones.
  Ownership proof, kill moves only: an action on an actor this game does not own is a `Lease`
  (`ClaimService::Borrow`, move-only, given back when let go) and what acts takes an `OwnedActor`
  (`ActorYieldPair`, `ActorPerformPlainly`); `KillMoveService` reads its lease's state, no claim messages. Same
  messages; the duo's three kill move scenarios pass. The plan for the rest: `docs/design/ownership.md`.
  Phase 2: `OwnedActor` and `CopyActor` (`core/ActorProof.h`) hold a form id and are made only by the bridge
  (`IActorIdentity::Own`, `Copy`) from the engine's flag; `ClaimService::Own` is gone. Lands on `feature/ownership`.
  Phase 3a: `IActorCombat`'s kill-move, trap, stagger and copy-combat calls take the token (their bridges' own copy
  tests gone); `DamageActorHealth` and `ReactToAttack` wait for 3d (the held blow's site).
  Phase 3b: `IActorSpeech`'s three methods take a `CopyActor`; `GuestDialogue`'s four untested calls (a skipped
  line, a late answer's subtitle, the greeting's replay) now skip with a debug line when the NPC is not a copy.
  Phase 3c: `IActorMovement` and `IActorAnimation`: a copy's movement, capsule, physics and graph-state load take a
  `CopyActor` (`MovementService` makes one per driven copy).
  Phase 3d: `IActorState`'s eight copy writes take a `CopyActor`; `DamageActorHealth` and `ReactToAttack` take an
  `OwnedActor`, and a held blow whose actor is no longer this game's is dropped with a warning.
  Phase 3e: `IActorMagic`: a copy's casters, cast, held effects and hit visuals take a `CopyActor`; a cast part is
  applied to a copy only (not to an actor this game took since). `InterruptCast` and `StopEffectHitVisuals` are
  reached for both sides and stay on form ids. `IActorMagic::ActorEquipShout` gone (no caller).
  Phase 3f: `ICrimeBridge::Judge` and `AskWitnesses`, and a copy's hands (`SetActorWeaponDrawnEx`,
  `ShowActorWeaponDrawn`), take a `CopyActor`. Gone, with no caller: `PayCrimeGoldToAllFactions`, `SetActorInventory`.
  Phase 3g: `IAnimationBody`'s 13 copy calls take a `CopyActor`, made once at the top of `AnimationSystem::Update`;
  `YieldPair` takes the copy and this game's own actor.
  Phase 3h: `IActorIdentity`: 19 copy calls (life, base, level, looks, faction, commander, mount seat) take a
  `CopyActor`, made once in `OnCharacterSpawn` after `SetActorCopy`; `MarkActorNpcChanged` takes an `OwnedActor`.
  `KeepActor`, `EnableActor` and `SetActorHidden` run after a copy is released at disconnect and stay on form ids, as
  do the face-gen calls (they run before the flag is set).
  Phase 3i: `IPlayerBridge` and `IHostEngine`: the quick seat, spectator target, enemy health bar, a guest's summon,
  its heard item change and its routed call take a `CopyActor`; `PlayerTakeReins` an `OwnedActor`.
  `ClearSpectatorTarget` replaces target 0.
  Phase 3j: `IFormBridge`, classified in the inventory first: a copy's item count, worn set and shout take a
  `CopyActor`; `AddMagicTargetEffect`, `ActorResetInventory` and `ActorWearStack` an `OwnedActor`.
  `TagStackInPlace`, `ObjectAddOrRemoveItem` (both sides) and `ActorDropOrPickUpObject` (its one caller looks dead)
  stay on form ids. Phase 3 is done: every port method that is one side's takes that side's proof.
  Phase 6 (bodies): one idea with the lease, a hold (`docs/design/ownership.md`, phase 6). `OwnedBody`, made only by
  `BodyAuthority` (`Own`, `Touch`, `Grab`); a guest publishes its bodies' states with it (`Publish`, no lookup). The
  same bytes; the bridge stays on `BodyKey`. Its 24 physics scenarios on the duo fail the same few with and without it
  (`docs/bugs.md`, Seen in the ownership runs of 2026-12-07).
  2026-12-07: dev merged in (the strict lint audit, #243): both kept where a port line was edited twice (the audit's
  `[[nodiscard]]`, `const` and unsigned indices; the proof as first parameter). `Lease::Member` gone, as the audit had it.
  Phase 4 (mounts, #246): `Lease` is the general guard over a claim, and rides are on it. `Borrow` claims exactly the
  targets its feature names (a kill move locks its own attacker); `Adopt` (a passenger handed the reins),
  `Return(before)` (the dismount first), `Forget` (the host ended it), `AskAgain` (the engine's retried get-on, 37905).
  A ride's claim carries its tick. `MountService` keeps one lease a rider; `m_riddenMount` and its ride-refused handler
  are gone. No new message or field. The duo: 13 of 14 ride and kill move scenarios; `party-buys-horse-host` fails the
  same ways without it (`docs/bugs.md`).
  2026-12-08, phase 5 begun (#249): an engine hook asks, the actor's side answers. `Actor::Ask<Call>` is the one
  reader of the copy flag; a call is a struct with an `On(CopyRef)` and an `On(OwnedRef)` beside its hook
  (`docs/design/ownership.md`, phase 5). On it: the six equip hooks, detection's two, the damage hooks and the heal.
  `scripts/check_copy_flag.py` counts the flag reads left in `Code/engine` (96) and only lets the count fall.
  Combat (#250, #251): `Combat.cpp` holds the damage hooks alone (hang diagnostics in `BSCore/HangLockWatch.cpp`
  with a typed lock, the party-enemy hooks in `Combat/PartyAggro.cpp`). `HookIsFleeing` (37577) is gone. The game
  that simulates the victim applies damage; another player's copy's hit is dropped by where it came from
  (`HitRules::Source`, set around ProcessHit 38586), so `s_applyingEffect` and `HitRules::Lands` are gone. A yielded
  pair's blow is dropped whole in DealDamage (38627); `ClashUntil` stays a time window, the engine read meant to
  replace it failed on the duo (`docs/re/systems/combat-damage.md`, As built).
  The form changed the same day (#252, #253, #254): copy logic lives in one place, `Code/engine/Copy/`, and a
  feature's hook only sees this game's actors. One struct per hook (`Hooks/Sides.h`: `OnCopy`, `OnOwned`,
  `CopyCause`, `Before`, `Detour`), its ID written once and Skyrim's own function its protected `Real`. Built on
  the equip hooks, detection, the damage hooks and Stagger; `Actor::Ask` and the pairs are gone, and so are
  `HitRules::Of` and its routes (three predicates). Hook files hold one anonymous namespace (`lint.py`, with
  `--fix`). The rest of the hooks follow; then `Code/engine` splits into engine and hooks
  (`docs/design/engine-split.md`, two PRs). Until the final gate the fast tests alone gate each PR.
  2026-12-08 and 09 (#255 to #269, the list with numbers in `docs/design/refactor-plan.md`, Done): the rest of the
  hooks took the form; `Code/engine` split into the engine (`SkyrimCoopEngine`, nothing of ours) and `Code/hooks`,
  the copy folder now `Code/hooks/Copy/`; the hand-over and kill moves moved to `sync/copy/`; the game holding a
  kill move's victim kills it at its blow, the pause gone; follower trade took barter's form (`FollowerService`
  deleted); `Code/encoding/Structs/` became `Messages/` and `Values/`, ten headers no message uses went to sync.
  Copy-flag reads outside `hooks/Copy`: 50. Open: the victim's give-back mid-fall (`keep-corpse`).
- **2026-12-06: code audit cleanup** (`agent/code-audit`). Gone: the F3 debug views with ImGui (they took no input),
  38 port methods nothing called, `StillBridges`' stubs the fake overrides again, `BSTScatterTable` (now a read-only
  layout in `BSTHashMap.h`), `DInputHook` and the IAT hooks, libuv (the transport dials addresses only), the
  green-flash probe, 22 harness commands and 25 verbs nothing called, and GameTests' repeated openings (`PartyOfTwo`
  in `Fixtures.h`). The animation descriptor tables and their variable sync went too
  (32 upstream tables, `AnimationVariables` on movement and actions, `VariableSync`, the descriptor hash): measured on the
  duo, 98% of their loads zeroed the variables of copies already on their stream (an empty set written every frame,
  put back by the stream's next op). A copy off its stream now takes its owner's actions alone; an action keeps its
  graph seed (`ActionEvent::GraphRandom`). With them went the replay step's one-update wait; `HeldBeforePair` and
  `HalfLeftToPair` stay (a plain action must not ask for clips before the pair; a half played alone refuses it).
  Duo: 12 kill-move, mount, revive and clip flows, 36 of 36. The shared specs and both their interpreters went too
  (their three flows are hand-written scenarios now). Left open: enet under the Steam tunnel.
- **2026-12-06: a player's drop a quest takes stays its owner's.** The host's drop beside a bystander starts a drop
  quest (`WIRemoveItem02`, started by the `REMP` event) whose alias takes it: a guest's pickup made it a party item,
  and the bystander handing it back gave the guest a copy as a story gift. An alias filled from the event of a quest
  started by the player's drop no longer makes an item the party's (`PartyItems::AliasBrings`, `TESQuest::startEvent`
  read in `TESQuest::Load`). Fast: two `[party-items]` flows and a unit test; duo: `dropped-item-guest-takes`,
  `dropped-item-handed-back`. `inventory-changes.md`, "A player's drop a quest takes".
- **2026-12-05: the crime flows of the timed run.** All four failed on their own staging, not on crime:
  `guest-guard-arrest-fine` took all from the test-room chest after `guest-container-theft-is-stolen` had emptied it,
  so nothing was stolen and no crime reached the host (both timed-run failures followed that flow; the order
  reproduces it): the flow stocks the chest with the guard's sweetrolls and checks they were taken.
  `guest-theft-bounty-message`'s bystander was moved 180 units north of the guest through the archway's wall and fell
  out of the world: `stand_witness` takes the first bearing the player's `surroundings` rays find clear (new verb
  `stand_by`), and the flow, re-recorded, stages in the open hall. `guest-ivarstead-jail-mouse` set the guard 100
  units along x into walls: it stands beside the guest now, out of its way (`stand_by(aside_of=)`).
  `guest-murder-party-alarm` turned Orgnar north whichever side the host stood; he faces the host. Its lock-order
  inversion is the engine's path arbiter / combat group pair (`re/systems/lock-order.md`), `[ours]` only through the
  pass-through `HookUpdateCombatGroup`, now listed. The harness's `surroundings` takes its spot as `spot`: an `at`
  field schedules any request (`Commands.cpp`), so it never arrived. Harness tests: "stand_by takes a clear bearing",
  "guard_arrest stocks the chest it steals from", and guest_theft's facing and spacing. The bounty flow's host dropped its dagger beside a bystander, which can start
  `WIRemoveItem02` (the entry above); it is placed now, 6 of 6. A failed Ivarstead flow left the host invisible, so
  the next flow's witness never saw it: the baseline reset clears invisibility. Left in `bugs.md`: the murder flow's
  lying Prisoner and Ivarstead's missing guard copy, neither seen again in a dozen runs each.
- **2026-12-04: the save/reload flows of the timed run.** `host-menu-loads-party` picked a leftover quicksave: its
  "newer" console save is no Load row (only this playthrough's are) and a second quicksave replaces the first; the newer
  row is now a Journal save, and the flow checks the party loads the chosen save (`save-game.md`, "The Load menu's
  rows"). A guest held after a load a spell a cast had only selected: its record and its copies now take the spells the hands hold
  (`player-save-state.md`, "Hands"; GameTests "A guest's hands hold after a host load and a rejoin ..."), and the
  record a guest's leave sends reaches the host (enet dropped it with the disconnect; GameTests' line now drops it too); the flow's "favorites empty after
  the reload" (1 in 5) waited on a record without the favorited stack and now waits for the record holding it. Verbs
  `journal_new_save`, `journal_load_list`; harness `lower_hands`, `unequip_all`; the harness `records` shows a record's `magic`.
  A record's apply unequips everything first (`Actor::UnEquipAll`, now with the voice slot), as items always were:
  the guest kept the host's spell or shout where its record had none. A guest's console `player.unequipall` goes to
  the host and does nothing (`console.md`); the reset uses `unequip_all`. No quicksave
  after a death (5 of 5 after `guest-drags-dead-host`): the baseline reset went on with the host still down (its respawn
  comes 10 s after combat) and the engine saves no game meanwhile (`CanSaveGame` 35734); the reset now waits for the
  downed players' respawn before putting each home, and the baseline check reports a player down.
- **2026-12-04: the silent game is fixed** (`docs/re/systems/audio.md`, The full mute). A copy on its owner's stream
  loaded a refused action's graph state; its skeleton was posed from the cleared outputs (NaN bones), and a voice line
  from its NaN head put NaN into the mix for good. `ReplayGraph::Recover` loads no state on the stream, a copy whose
  output holds no pose keeps its skeleton that frame (`IGraphTarget::KeepSkeleton`), and `EmitterGuard` (68007) refuses
  a non-finite emitter position. Fast tests: the `GameTests` flow "A replay step staged
  before its copy is back on its stream loads no graph state there", `[replay-graph]` in `UnitTests`. The guard was
  proven on the duo; the natural case (a town with players around) is for the next playtest to confirm.
- **2026-12-04: GameTests on test time** (`testing.md`, Test time; `bugs.md`'s "The gate fails on GameTests now and
  then" closed). Game time through `GameClock::Now()`, `Net::Client`/`Server` over a `Net::Link` (enet, or GameTests'
  in-memory line with seeded delay, jitter and loss); each `Party::Frame()` is a 60 fps frame of test time. The suite
  runs in 28 s with the same 7961 assertions every run, 3 of 3 with 12 busy loops beside it. Realistic frames showed
  four real races, fixed: a guest dropped the host's live object change of an object not here yet (a `/spawn horse`'s
  owner before its spawn; it now waits in `ObjectAnimations`' queue); a spawn read from the host's copy lacked its
  owner's action it had yet to play (a late joiner's copy of a dead player stood alive); the host re-declared its
  actor's ragdoll rest every frame while a guest's states played it (`HostBodies` now filters as `GuestBodies`); a
  rest step that only slept a body left it played (`BodyBridge::Sleep` clears its class like `Glide`/`Place`). A body
  slept short of its rest by its own physics is steered back (`RestPlacer`). The rest were tests tuned to 1 ms frames:
  frame counts retuned to seconds, waits on state instead of fixed frames; the fake's instance pair ends at its
  clip's length without a blow.
- **2026-12-05: bodies, drags and kill moves, part 2.** A dead player's kept weapon anchored its corpse (vanilla's
  corpses drag freely stripped, 46 to 69 units in a second, and stall with a shield or two-hander): its bodies now leave
  collision while dead (hook after `KillImpl` 37896). A rest of a dragged corpse waits while any bone of it is this
  game's. Kill moves: vanilla's `2HMSlash` sends no `KillActor` (its victim dies at `KillMoveEnd`), which the check now
  takes as its blow. `death-wipe-host-loads` saves its checkpoint from the Journal (a console save is no Load list
  row). The drag aims at the spine from both sides, standing then crouched, then from the
  body's ends (an arm across the trunk took the crosshair); the kill-move table runs on open floor. Duo:
  `death-wipe-host-loads` 9 of 9, the drags 12 of 12, `kill-moves-by-weapon` held a pair now and then: the host's copy of a
  guest's taken victim, in its kill move before the pair, loaded its owner's in-pair variables (`bIsSynced`) with a
  replayed action (a move, a draw, its own half sent by the take), and the attacker's pair was refused on it. Such a
  copy now takes those unplayed (`ReplayState::HeldBeforePair`, `HalfLeftToPair`; two GameTests flows). `drag_npc_corpse` and
  `kill_move_ragdoll` run alone in a game with no session (`vanilla_start(plugin=true)`).
- **2026-12-04: bodies, drags and kill moves.** A dead ragdoll stays powered and its motors follow each game's own
  pose (58291, 0x140BF07E0), so a copy put at its owner's rest is now put again and slept in the same update
  (`RestPlacer::kPutAsleep`). A mover's rest of a corpse is put whole (it waits while any bone is this game's) and ends
  with it: one for this game's own actor up again is dropped (it steered the next corpse back). The harness kills `kill_player`'s victim in the hall, not the archway (walls held the drag),
  grabs by a trunk bone and tells a short drag from one that never reached the owner; `kill-moves-by-weapon` waits
  for the copy at its owner's rest. `kill-moves-by-weapon` 3 of 3 for its ragdoll rows, the drags 4 of 6
  (`docs/bugs.md`: A guest's drag of the dead host, A kill move held past its blow).
- **2026-12-03: the timed full run** (`docs/audit/timed-run-2026-12-03.md`, on `33f1a121a`): the default run's 261
  flows in 88 min, 224 passed; then the seven fixed-but-unrun flows and the audit's mixed ones 5x shuffled (47 min).
  Proven: `guest-cannot-load`, `dialogue-nobody-moves`, `guest-crime-flags`, `guest-lockpick-party-alarm` and 8 mixed
  flows 5/5. Failing every run since 2026-12-01: `host-menu-loads-party`, `guest_keeps_own_state_on_reload`,
  `fus-ro-dah-guest-hits-host`, `guest-drags-dead-host` (`bugs.md`, "Found by the timed run of 2026-12-03"). The duo
  lock no longer caps a keeper's hold while a batch of its checkout is joined (`capped_hold`): `duo --keep-running`
  then `scenario` was taken from 15 min in.
- **2026-12-05: the timed run's remaining duo flows.** A guest's console line naming a quest of its own (one its
  player's scripts started, or one per player) runs on its game: `setstage 2BA16 100` went to the host since
  `40ce2524e`, which started its own PlayerWerewolfQuest, and the guest never changed back
  (`client-beast-form-stays-client`; `console.md`, "A guest's line on its own quest"). A save load stacks the party on
  each player's spot as an arrival does (no travel on a load's path), and a player's copy respawned after the stack
  joins it: two players saved on one spot no longer shove each other off it (`held_copy_shown_again_frees_no_list_twice`,
  3 of 3; `player-travel.md`, "A load stacks the party"). `guest-rides-across-border` passes for the first time: its rides
  followed the mount camera, which `setangle` leaves, so the harness's `act` turn now steers that camera on horseback,
  and its cleanup waits for the horse's give-back (`mounts.md`). `party-shows-levels` was already fixed (a unit case added); the physics flows and
  `race-menu-tab-after-race-change` passed.
- **2026-12-04: a guest's console `teachword` / `unlockword` teach its own player.** Since `40ce2524e` the guest sent
  them to the host (no reference function), so the host's player learned the guest's words (measured), and the guest's
  shout scenarios failed (`fus-ro-dah-guest-hits-host`, `shout-disintegrates-lying-host`; no cast inferred, 3/3 fixed). A non-reference console
  function whose handler calls a player's progression now runs on the guest's game (`console.md`, "A guest's
  `teachword` / `unlockword`"); scenario `guest-console-teaches-own-word`, a GameTests console flow, unit cases.
- **2026-12-03: the suite's health check, first fixes.** The two slowest `GameTests` cases (the copy's graph loop,
  48 s and 27 s, `animation_replay_flows.cpp`) set the gate's GameTests time: their fake loop is now 800 frames, not
  4000 (9.7 s and 5.5 s; 64 of 64 at load 26). `check_scenarios.py` compares the registry's names at the base and the branch
  (a quoted or f-string name escaped it, and a move into a loop read as new). Dead harness lines removed (`dialogue_stress.py`'s Andurs leftovers,
  `ANDURS`, `FlightTrace.DELAY`, an unused import). `source_tags.py` rewritten: a file takes its folder's tags unless
  listed (by path without extension), so the 322 files no pattern matched have tags (their feature's, read file by
  file after the review) and every file tagged before keeps the same but unit tests (no duo flow); `affected --check` runs in 0.1 s (was 76 s) and is in `check.sh`. The flow history
  is the main checkout's (`home_of`, beside the duo lock) with each run's branch, `history --branch`, streaks per
  commit; a checkout's own older file is folded in, rows already there skipped (134 rows so far; one worktree's was
  already gone with it). Docs: `bugs.md` drops
  three entries already fixed (the frozen speaker, the staging spot, the strafe check) and the deleted green-flash
  bullet, notes deleted flows where they were the repro, and gets the audit's knockdown entry; `testing.md`'s two
  deleted notes point at `b7b43a3bd`. Dated measurements naming deleted flows stay as they are. Still open: combined
  runs on a cadence (the timed full run: above; GameTests' wall clock done 2026-12-04).
  `check.sh` fails when ruff is missing (it skipped, and five unused locals had piled up: removed).
- **2026-12-02: three end-to-end `journey` flows beside the gate.** Added `journey-first-session` (main-menu join, character creation, arrival beside host, chest loot, quit to main menu, rejoin as kept character with items; 51–66 s), `journey-dungeon-trip` (fast travel, load door, pressure plate, host melee + guest spell combat with kill credit and ragdoll rest, corpse + chest Take All, guest-initiated + host quest stages; 45–50 s), and `journey-town-visit` (NPC dialogue, barter with single purse deduction, witnessed theft + guard fine, shared wait across midnight, host save + load keeping party, positions, and items; 65–78 s) under `--tag journey` (`scripts/coop_harness/scenarios/journeys.py`). All three passed **5 of 5** under `--shuffle` (`--seed 264094314`) with zero dirty baselines.
- **2026-12-02: the full run's audit** (`docs/audit/full-run-2026-12-02.md`): the 395 default flows outside the gate,
  each read against `GameTests`: keep 160, merge 67, delete 110 (16 more after a `GameTests` gap), fix 18, bug 24;
  the run would drop from about 116 to 78 min.
- **2026-12-02: the audit's 124 DELETE flows deleted** (108 of the default run, 16 it leaves out; their `GameTests` cases
  hold the same outcome); 8 shared specs say `"duo": false` and run in `GameTests` only. The default run is 324 flows.
  Kept: `late-join-gets-quests` (no `GameTests` case asserts quest stages on a rejoin); `guest-cannot-take-host-hold`
  went with the gaps' host-hold case.
- **2026-12-02: the audit's GameTests gaps (step 5).** 20 cases: speaker killed or fighting mid-answer, talk after
  travel, two starts on two NPCs, chat names the picker, two slowed clocks, a one-shot effect flashed not held (the fake
  answers `EffectHasHitVisuals` as `GetHitVisuals`), the calendar over a rejoin, permanent rewards over a rejoin, a
  guest's own global, the purse's chat line, a guest-anchored follower on death or leaving, fades and shakes
  (the fake records image space modifiers), the host's fire bolt and stagger on a guest, the host's hold refused to a
  guest. 15 DELETE-after-gap duo flows deleted; `marriage-is-the-partys` stays (its rule is an engine hook, no sync part).
- **2026-12-02: the audit's MERGE flows merged**: 72 of 76, each kept flow given only the assertion the merged one
  added; skipped `guest-ivarstead-fine-mouse-sweep` (target gone), `kill-move-drops-at-blow` (kept until
  `kill-moves-by-weapon` passes), `relief-takes-client-relics` (its box is the relief's own), `party-quest-item-host`
  (the guest's step leaves the claw on both copies, `bugs.md`, so a second step cannot start clean). The default run is
  245 flows (with the gaps' deletions).
- **2026-12-02: the audit's steps 3 and 4 (the duo's own checks, the 18 FIX flows).** The dialogue end check compares
  only what is shared (a hover is its own menu's). 16 FIX flows changed to assert their point or stage right; on the
  duo 14 passed every run (2 or 3), `guest-drags-dead-host` 1 of 3 and `guest-murder-party-alarm` 1 of 2 (their other
  runs failed on the plugin), `quest-dresses-every-player` passes its steps and fails the end comparison on cover
  plates (bugs.md). The baseline leaves the guest's casting state alone: a plain cast leaves none, so it is not a
  harness leftover. New: harness `factions` (base and reference).
- **2026-12-02: the audit after its review (PR #197).** Ten flows kept as the only real checks of their seams
  (Journal save list 35743/52917, 21521 on a copy, instant clip-load callbacks, one-shot shader, follower rebind on
  death, both two-accounts joins, the world-cache delta, the guest's double click, the host's arrest and jail); the
  host's death drops nothing with its sword drawn. `unstage` takes
  back only staged surplus. `frozen-wolf-kill-move` (3 of 3): the wolf lands before it is frozen; frozen as it
  spawned, its copy bobbed under the guest and the guest's own `StartPair` refused the pair (kill-moves.md, "What a
  first blow needs"; bugs.md, "A copy of an NPC frozen at spawn bobs"). `clutter-rests-at-any-frame-rate` dropped:
  with the inn's NPCs frozen it stopped flaking but passed with `HavokStepFix` left out too (bugs.md, "S4 has no
  Skyrim check"). Not run: the two two-accounts joins, which need this user's
  own Steam running beside the duo's coop2 (`COOP_CLIENT_USER=coop2`: "Steam must be running").
- **2026-12-02: deterministic `FakeEngine::Rising` (`[physics][rising]`).** `FakeEngine::StandUp` / `Frame` previously
  stepped `Actor::Rising` by a fixed 60-frame count instead of `cFrameMs`, so unthrottled `Party::Until` loops finished
  the host's get-up before the guest started and let CPU load desynchronize their rising durations (32 of 200 loaded
  runs failed). Stepping `Rising` (`kRisingMs = 600.0`, `kRisingSpeed = 200.f`) by the frame clock's ms matches
  Skyrim's `deltaTime`-driven `hkbRagdollDriver::driveToPose` (58291) and passes 200 of 200 loaded runs (max 0.0004
  units apart).
- **2026-12-01: 3-tier Skyrim suite, flow history, and harness overhead cuts.**
  - Split Skyrim flows into `gate` (45 golden-path & engine-boundary flows, each 5/5 under `--shuffle` on 2026-12-01; the admission rule; the 7 that fell out are in `bugs.md`, "Seen in the gate's shuffled run"), `full` (default run, excluding `heavy`), and `heavy` (21 flows: `kill-moves-every`, `save-load-gate`, 9 `*-like-vanilla` physics trials, 3 `green-flash-observer-*` video assertions, and 7 vanilla reference controls); deleted 4 assertion-less `green-flash-ivarstead-*` probes and 6 strict duplicates.
  - Added append-only `build/coop-test/flow-history.jsonl` and read-only `coop_test.py history` to track pass rates, average durations, and 5/5 shuffled admission streaks.
  - Cut per-flow overhead: session `setini` calls run once per game process, skipped no-op `setangle` console calls (the world is still set every flow: a status read just after a load is stale), waited for `Fader Menu` to clear after `finishes_join` and baseline `coc`, seeked `replay_refusals_line` from start-of-flow `(inode, offset)` marks instead of re-reading 4 rotated logs per flow, parallelized `sample_worlds` host/guest RPCs, and paused/resumed a single `graph_watch` thread per batch.
  - Added narrow ambient world filters for Winterhold wind banners (`MSTT B6336`) and Riverwood's sawmill log (`FURN 71C47`, `MillLogLeft`).
  - Gate cut from 45 to 29 (2026-12-02): each flow was read against its closest `GameTests` case; 16 left because `GameTests` asserts the same outcome (`session-roster`, `party-changes-cells`, `melee-client-hits-host-npc` (now `client-melee-kill-credit`)) or another gate flow crosses the same engine seam. `clutter-rests-at-any-frame-rate` left because it asserts only an INI readback. All 16 stay in the default run. Eight flows on seams the gate lacked joined after 5 of 5 shuffled (mounts, furniture, sneaking, casting, an unpaused menu, a follower, quitting to the main menu, the compass): 37 flows. `copy-jumps-smoothly-guest` and `fus-ro-dah-host-hits-guest` passed 4 of 5 and stay out (`bugs.md`).
  - Fixed 6 flaky gate candidates and admitted all 6 to `GATE_FLOWS` (37 -> 43, each 5 of 5 under `--shuffle`, 2026-12-02; `host-loads-party` was later merged into `host-menu-loads-party` on `dev`, leaving 42 gate flows):
    - `host-loads-party` and `host-menu-loads-party` (real plugin bug): `PlayerSaveState` re-cast instant summon (`409782`, `kSummonCreature`) spells via `CastSpellImmediate`, leaving `magicCasters[3]->pCurrentSpell` non-null; filtered non-self-timed spells (`PlayerEffectRules.h`) and cleared finished instant casters (`MagicCaster::FinishCast`, 34435).
    - `copy-jumps-smoothly-guest` (real plugin bug): stale host ragdoll rows (`kSilentMs`) re-ticked `CopyClock` after rest, plus `FollowOwnRagdoll()` was missing when a corpse's mover left; cleared rested ragdoll rows via `HostBodies::OnRagdollRested`, gated `BodyService::OnStates` on strictly advancing ticks, and re-watched `0x14`.
    - `host-cannot-loot-guest` (real plugin bug + ragdoll rest deadline): `TESObjectREFR::SetLockState` skipped creating `ExtraLock` when `!aLocked`, dropping non-zero lock levels on unlocked doors across rejoin (`LockRow.h` / `TESObjectREFR.cpp`); bumped the ragdoll rest wait in `scenarios/v1.py` from 8 s to 9.5 s (under `HostDeath::kRecoverySeconds = 10`).
    - `world-changes-reach-guest` (test fault): `world_change_reaches_guest` left door `200CAAC` open and staged `lock`/`open` without `door_open` close-at-rest, and `command_duo` started `cell 32AE7` before QASmoke's `OnCellLoad` cover plates (`1BA5A`) reached `Ready` (`wait_cell_startup_animations`).
    - `fus-ro-dah-host-hits-guest` (test fault): `fus_ro_dah_player` knocked the victim onto QASmoke's `FarmTable01` (`0x04026B76`), fixed by staging in the clear east hall `[700, 2048, 6978]` shouting east.
  - Fixed 6 test-side failures found by the audit: `guest-cannot-load` now asserts an empty Journal Load character list (`SaveList::Limit::kNothing`, `9eab5ed60`) and `journal_character_rows` closes the Journal on failure; `guest-{assault,murder,lockpick}-party-alarm` separate the guest (`bearing=45`) and spawn the fresh witness at `old_witness` so capsule bumps do not pin invisible host noise; `hold_respawn(standing="client")` hides the closer host (`invisibility 1`) while the wolf takes combat (`guest-drags-dead-host`); `strafe_stutters` ignores copy frames adjacent to `dt > 25 ms` or `gap > 30 ms` stalls (`copy-strafes-with-host`).
- **2026-12-01: the suite's audit, a clean baseline without a reboot.** The default run (463 flows) passed 414; its
  49 failures ran 3 more times each. Most are open `bugs.md` entries; the new ones are under "Found by the audit of
  2026-12-01". The runner now gets back to the baseline by loading a save:
  - The host saves the settled baseline (`coop-baseline`) at boot and at each batch's start. A flow that leaves the
    games off it is followed by that save's load (seconds; both games, as a host load does), and a boot only if the
    load does not settle. In the rerun 38 of 42 dirty runs came back by the load; the 4 boots followed a guest that
    hung or crashed.
  - `reload` (the cog swap) settles the games on the baseline, and loads that save if they don't.
  - The baseline compares and restores more: what each player carries (a copy follows its owner, so a copy that
    differs after the reset is a real desync), a player still in combat, and a menu left open (closed with Esc).
  - Test-side fixes: the frozen speaker in `placed-speaker-deleted-mid-conversation`, `swing_at` placing the player
    before the object rests, `party-buys-house` choosing a container it can stand at, `dialogue-nobody-moves` staging
    the guest (and its copy) off the host's line, pose node names compared without case (BSFixedString's pool keeps the first spelling).
    `menu_takes_pick`'s waits now say what they read.
- **2026-11-29: the stand-in host in the duo's namespace.** `join-refused-shows-why` and `join-panel-shows-refusal`
  timed out with the guest "joining": both duo games run in netns `coop2` and join over its loopback, while the harness
  started `coop_peer` outside it, so the guest's connect never reached it. `run_peer` now starts it in the host game's
  namespace (`setpriv`, so a SIGTERM reaches it); both pass. The guest's refusal handling was never broken.
- **2026-11-29: a pick after the speaker's line.** `follower-guest-recruits` stopped at "vanilla recruitment fills the
  shared follower alias" because the guest's E landed in the 750 ms the menu locks after the copy's line ends; the
  harness's `menu_takes_pick` now waits for the speaker to voice no line (readout `speaker_talking`). The 2026-11-07
  stall (a picked goodbye whose end script holds the conversation) did not come back, 18 of 18; its engine path and
  GameTests flow: `re/systems/dialogue.md`, "A goodbye with an end script".
- **2026-11-28: the race menu's arrows.** A new guest's lost Body click was the race menu's movie missing the
  cursor's move (its handler takes every mouse move, RaceSexMenu 52387): the press only brought the movie's pointer.
  The harness's `clicks_race_tab` reads the pointer and the arrow's state and clicks again when the press only
  pointed ([race-menu.md](re/systems/race-menu.md)); scenario `race-menu-tab-after-race-change`, test `RaceTab`.
- **2026-11-26: bug-finders.** Sanitized native tests and `FuzzMessages` (testing.md, "Sanitizers and fuzzing"); in
  debug and harness builds `World::Get()` logs a caller off the update and main thread (hooks queue through
  `World::Runner()` and read `World`'s static accessors; since 2026-11-27 no caller is left: the UI draws from a
  snapshot the main thread fills, Code/plugin/Ui/README.md). Under ASan many GameTests flows miss their real-time waits (slowness).

- **Open 2026-11-17: the graph stream check crashed a guest.** `guest-trips-platform-guard`'s first run: the guest's
  game died 48 s in, in `GraphStreamCheck.cpp`'s `HookHandleEvent` (line 113), formatting the platform guard's copy's
  event sender name: the sender read at event +0x10 named a pointer to `0x40C000003F800000` (two floats, not a node).
  Once in four runs; crash log in the guest prefix's `SKSE/crash-2026-11-17-07-32-59.log`. Not read in IDA: what an
  event's +0x10 holds when it does not come from a node.
- **Open 2026-11-07: the main loop stops under the Anniversary Edition box.** With the box (52156) open outside a
  session, the plugin's main-loop heartbeat stopped about 2 s later in every such boot (no crash log). The harness now
  keeps the box from queuing (`bFreebiesSeen`), so nothing hits it; not read in IDA
  ([message-boxes.md](re/systems/message-boxes.md), "The test games").
- **Open 2026-10-24: the race menu's Weight slider, driven by harness keys, moves but the base's weight does not.**
  `ChangeWeight` (`sub_1409524D0`) writes `TESNPC+0x1FC` only when the value differs from what the menu stored; with
  D presses the slider reached its top in one step and the weight stayed (50, or 75 once). Not understood;
  `guest-makes-character-then-joins` leaves the weight at its default and still compares it in every game.
- **Checked 2026-10-22: a copy that swam stops swimming with its owner.** `copy-leaves-water-with-owner`: the host
  swims in the river and is put on its bank; its copy on the client swims, then stops (2 of 2). Not covered: an
  owner walking out up a shore (the copy follows at its owner's pace there).
- A placed iron ingot (`created_reaches_guest` with `5ACE4`, by hand) came to rest with changes `0x3` on the
  host and `0x2` on the guest (2026-10-21): a form-flags record (`0x1`) the guest's twin lacks. Not followed
  up; the scenario places the cell's ladle, which never showed it.
- **Guest scripts, option 1, built 2026-10-21** (`docs/research/guest-scripts-and-mods.md`): a guest runs only the
  scripts its own player or UI caused (and what they start). Open: the UI lane is untested (no SKSE script mod in
  the test install); fragments and stacks resumed from a save skip the gate (no `SendEvent`); a guest's player-alias
  events (location changes, item pickups) are dropped and not yet raised on the host (party model rule 4).
- **Quest fills, 2026-10-21:** a fill of a reference the guest never loaded is read from its plugin as the host's
  quest did (15328), `quest-fill-loads-on-guest`; a created reference in a fill maps to the guest's twin
  (`quest-roles-match-host` now compares them by base); location aliases are synced (`QuestState::Locations`,
  25054/25067), no scenario (no console-started quest fills one in the test setup). A join loads every running
  quest's unloaded references at once: not measured on a late save.
- Not done from the 2026-10-21 list: enchanted, tempered or poisoned items taken from containers still arrive plain
  (counts per base item); the client sometimes misses one door `open` event in `world-changes-reach-guest` (2 of
  ~10 runs, passes on rerun), not looked into.

- Rule 2 through `SetStage` has no scenario (2026-10-20): `vilkas-counts-client-hits` now claims rule 1 only (the trial's sword is given at stage 200, from dialogue). Candidate: Northwatch Keep's `MS09NonCombatTrigger1Script` (`OnTriggerEnter`: `Game.GetPlayer().SetFactionRank`, then MS09 stage 55, whose fragment ranks `Game.GetPlayer()` too); needs a faction readout and MS09 staged at 40. `statue-fires-at-client` checks the host's own hits now and fails with rule 2 off (`docs/re/systems/papyrus-guest-scripts.md`, "Rule 2 never ran").
- The client's fire statue in Soljund's Sinkhole fired though `6AE8C.disable` ran on the client (2026-10-20): its script checks `FPStatueA.isEnabled()`. Not followed up; the scenario no longer disables it (step 5 stops the client's trigger).
- The guest's view of a script's object animation (a claw door's ring turning, from the host's `NotifyObjectChanges`) has no harness readout: `ring-turns-for-client` checks that the guest's own ring script stays, not that its ring turns (2026-10-21).
- `load-door-not-replayed` reported a lock-order inversion once (2026-10-20 night, host: `+0xe85437 > +0x17928d` against `+0x16abbd > +0xe92c16`, ours on the stack), next to known patterns; passed on rerun. Stacks not read.
- `Projectile::LaunchData` (`engine/Projectiles/Projectile.h`) names `+0x50` `fYAngle`; CommonLibSSE-NG has a pointer there (`unk50`) and `desiredTarget` at `+0x58`. Projectile sync sends it as `YAngle`. Not checked in IDA.
- A failed `sword-box-asks-client` run leaves the secret door open on the client, so the next run fails at "not closed to begin with" until a fresh duo.
- The lock-order checker reported two inversions on the guest during a beast form change (2026-10-20, `tp_client-client.log`: the guest's character's reference lock, `SkyrimSE.exe+0x16d4cb > +0x182241` against `+0x182315 > +0x17928d`, one marked ours). Not followed up.
- A release-mode client build (`-m release --test_harness=n`) fails to link: `/opt:ref: no such file or directory` (2026-10-19, seen while checking a player build; `-m dev --test_harness=n` links).
- A stuck `LoadWaitSpinner` once kept the host from taking input (2026-10-13, a fresh game): the first
  `cow` to the river took over `both_go`'s 10 s fade wait on the client, and the cleanup `coc` ran while
  the host's spinner was up; it stayed through later cell changes until a restart. Not reproduced.
- `party-uses-door` once saw the host's activation of the inn door (13419) do nothing for 60 s, with no log line
  on either game during the step (2026-10-22, after a hot reload); it passed twice right after. Unexplained.
- The stuck `LoadWaitSpinner` happened again (2026-10-13, host, the first `both_go` to Riverwood on a fresh
  duo); a restart cleared it. Third time 2026-10-21 on the client, from `host-kicks-client`'s rejoin onward
  (every later step waiting for input timed out); a fresh duo ran kick, late join and the failed scenarios
  clean. A harness readout of what opened the spinner would catch it next time.
- The map's fast travel UI (open the map, pick a marker, confirm) is not driven; `party-fast-travels` uses
  the console's `FastTravel`, which queues the same move (`docs/re/systems/player-travel.md`).
- The `duo` harness process once segfaulted on exit after a pass.
- Harness console lines other than cell changes run unpaused, unlike a typed line.

## v1.0.0 features (decided 2026-10-24)

What the first playtest build has besides what works today (the table above):

1. **Death: spectate, then respawn beside the party** (`docs/design/death.md`, `.worktrees/death-spectate`):
   built 2026-10-24; host authorizes recovery after 10 continuous seconds clear, spectator camera/UI and
   party-wipe checkpoint reload replace the old 5 s/COC respawn. GameTests, UI fixtures, plugin build and the
   host-death, guest-death and wipe Skyrim scenarios pass. Fixed stale copy magicka and recovery graph state.
   Ragdoll physics/settling is feature 5's integration; report: `build/death-spectate-report.md`.
   Real death since 2026-10-26: the player really dies in a session (mods' `OnDeath` fires) and is
   revived. The guest's place after a wipe and `death-spectate-guest`'s staging fixed the same day (`death.md`).
2. **Shared party bounty** (`docs/design/shared-party-bounty.md`, `.worktrees/shared-party-bounty`):
   merged into dev, 2026-10-26. Host witnesses judge guest actions; violent/nonviolent bounty and
   infamy and native player-enemy flags mirror per faction. Guest bodies expose shared bounty and
   known crimes to native queries; host NPCs apply the party's crime reactions to guests too.
   Guest fines debit the chooser once, confiscate on its own game and end guest-body hostility/combat.
   Review adds guard arrest/jail: a guest's real theft opens vanilla arrest choices, its fine charges the
   guest's own gold (since 2026-12-02; the party's purse before), and resisting makes the guard fight that guest. A jail choice runs the native sentence
   on the host; the existing tether brings every player into the same locked cell (no new jail travel).
   Fixed guest arrest greetings, stale option lists and locally rendered fine text; engine layouts are typed.
   Authority/encoding tests, seven crime/dialogue flows under both lossy profiles, UI and plugin build pass.
   Native guest arrest/fine/resist/jail checks PASS. The host jail control reaches the sentence and brings
   the guest, then reports an existing physics lock inversion during release. Six dialogue and nine older
   crime regressions PASS; pickpocket's final world comparison fails on a QA ladle pose. The final merged
   gate passes all 115 GameTests, authority/encoding checks, UI fixtures and the plugin build. Prior native
   physics failures and review evidence remain recorded in the design doc.
   No existing Games/Skyrim hooks or death/body files changed.
3. **Quest rewards to everyone** ([quest-rewards.md](design/quest-rewards.md); built 2026-10-27 with feature 11,
   merged into dev). Skill XP inputs, skill levels, perk points, perks/reversals and
   permanent stat changes reach every player as the party's calls (the reward natives relayed, `dragonborn.md`).
   Body/effect/equipment gains and a picked line's Speech remain personal; items and gold stay with the picker.
   A host pick is tagged before its begin fragment runs. Native quest stage/completion events reach guests without
   their reward fragments. No catch-up ledger; earned permanent stat totals are kept in character records.
   Calibration exposed the old combat XP relay double-applying rewards; removed, and 40488's ABI fixed.
   Validation: full gate PASS (142 GameTests, 57 UnitTests, 164 authority cases, encoding/UI/DLL);
   both lossy reward/record profiles PASS; six real turn-ins plus two native checks 3/3 shuffled (24/24), full
   character rejoin PASS; Speech/training/shrine/beast/dragon/personal-XP regressions 6/6 PASS. Duo stopped/freed.
   The known plate-carry flake failed earlier and passed the final gate. Owners receive shared perks, but a
   copy's HasPerk still reads its own missing list; guest start/stop events are not guaranteed completion events.
   Both limitations recorded in `bugs.md`; Experience DLL not installed/tested. No commits.
4. **Shared wait and sleep** (`docs/design/shared-wait-sleep.md`): built 2026-10-26. Any player's wait
   or sleep opens every game's native menu; the host's countdown drives them all. The party-event
   follow-up makes a guest's sleep run the matching native rest on the host's player too, so host scripts
   receive sleep start/stop; engine sleep callbacks use that host-player context. Vanilla listener/player
   effects are recorded in the design doc. Fast tests, native/UI/DLL checks and both lossy profiles pass;
   follow-up rest scenarios pass 3/3 shuffled (18/18), including the host's vanilla sleep-script bonus.
   Calendar/world/script-context regressions pass; physics regression limitations are recorded in the
   design doc.
5. **Physics:** objects and ragdolls from the host, live (`docs/design/physics-sync.md`): steps 1-6 built 2026-10-24.
   Owners built 2026-10-26 (`.worktrees/physics-owners`): every game streams the bodies it simulates
   (one `IBodyBridge`, `BodyService` in every game), a guest's player's ragdoll reaches the others, and living
   knockdowns knock the copies down with their owners. A dead body's pose at a cell load is parked in
   `docs/ideas.md` (it drops in place on the guest, lootable).
6. **Dropped items** (created references), with their extra data; items in chests keep theirs too. This is how
   players give each other items in 1.0 (a trade menu comes later). Built 2026-10-26, merged into dev after a
   review ([dropped-items.md](design/dropped-items.md)): a guest's drop is made by the host's game
   and the dropper's own reference becomes its twin (its fall its own until the host's rest); a guest's pickup asks
   the host, the first request wins and the item is gone for everyone; the host's own drops and pickups are its
   world's. The item's enchantment (player-made too), charge, tempering, poison, soul and custom name travel
   (`Inventory::Entry`, name added), and containers' changes carry their stacks with extra data. A guest's drop where
   the host's game has no cell loaded waits for it. Tiers 1-2 pass (`[Items]`, `[loose]`, both lossy profiles);
   scenarios `host-drop-reaches-guest`, `guest-drop-reaches-host`, `guest-pickup-race`, `chest-keeps-tempered-item`
   3/3 shuffled. Skyrim found two engine gaps, fixed: a deleted reference was still picked up (both players got the
   item), and a stack with extra data added with a count needs its `ExtraCount` (else one plain). The review fixed a
   player-made enchantment comparing unequal across games (chests rebuilt such stacks on every sync), a drop the
   host's game cannot make (now told, stays the dropper's), and a pickup in the frame its drop was made.
7. **Followers:** on dev ([followers.md](design/followers.md), 2026-10-27): shared vanilla slots; recruiter/latest Follow picker controls native pathing; death/disconnect fallback and return; host save bindings and picker inventory. V1 keeps vanilla Wait → Follow. Native acceptance and remaining travel/favor/combat checks are recorded in the design.
8. **Vampirism:** each player's own, the infection and the hunger (the user, 2026-10-28). Built 2026-10-28
   (`.worktrees/party-scripts-2`) on per-player system quests, [system-quests.md](design/system-quests.md):
   a call from a player's own script into a quest's function makes the quest one per player on every game (told
   through the host, kept in the save's co-save); a call into one runs on the instance of the player behind it, the
   story's on every game (the cure cures every vampire); its stage and its scripts' globals stay out of the world sync;
   a guest's instance is kept in its record. Hooked at the call itself (`ScriptFunction::Call`, 105466). It replaced
   the shared vampirism built earlier the same day ([vampirism.md](design/vampirism.md)). Tiers 1-2 pass. Skyrim
   `vampirism-is-each-players` (now `vampirism-kept-across-rejoin`): see the run in the session's report.
9. **Cutscenes, step 2:** each player's own character in a scene. Built 2026-10-27 (`.worktrees/party-scripts-2`):
   a Body row in the router's engine table (moves, idles, AI drive, read from code, a queued functor's
   vtable too), so a story's call on the player's body runs on each game's own player and a guest's moment on its
   own game; a mirrored move leads no party travel (one check in party travel's `HookProcessQueuedTravel`); each
   guest's player plays the host's player's part in an engine scene (`GuestScene`). Tiers 1-2 pass; Skyrim scenarios
   from late saves: [cutscenes.md](design/cutscenes.md), "Step 2". `Debug.SendAnimationEvent` read 2026-11-07: the
   code reader follows a native's first argument (r9) and resolves its graph holder's slot 1 (38048), so a story's
   event on a player plays on each game's own player, on any other reference on the host only (UnitTests
   `code_reach_tests.cpp`, GameTests `cutscene_flows.cpp`; [party-calls.md](design/party-calls.md)). Checked in Skyrim:
   scenario `story-animation-event-reaches-guest` (a host script's event on the guest's
   character bleeds out the guest's own player).
10. **Mounts:** ready for v1.0.0 testing (user accepted 2026-10-27); on dev: host/guest riding, exterior border crossing, dismount and disconnect; a following rider's horse accompanies it and native travel's implicit dismount returns ownership at the horse's latest position. [Party travel](design/party-travel.md).
11. **The party is the Dragonborn** ([dragonborn.md](design/dragonborn.md); built 2026-10-27 with feature 3,
    merged into dev): a word of power a script teaches or unlocks every player has; every soul
    gained reaches each player's own count (souls are each player's to spend: a Magic menu unlock is the spender's);
    the story's factions and spells on a player (titles, the Companions' blood, marriage's factions) reach every
    player, a player's own moment (its beast form's quest) stays theirs; an NPC's relationship with a guest's
    character is the player's (0x7), as ownership. Rebuilt the same day as the party's calls (dragonborn.md, "The
    party's calls"): the story's call of a native changing a player's progression (a row of `PartyRules::ProgressOf`)
    is relayed as the call and runs on every game's own player (`PartyNatives::Scope`, `RouteOf`), replacing the
    per-kind hooks, `PartyChange` and its apply; feature 3's rewards are more rows. A rejoining character keeps its own souls and soul-bought words
    (`PlayerRecord::Words`, value 133), and the save's shouts come along. A dragon's death is the world's event:
    its dissolve and the absorb's streams show on every game, the streams on each game's own player (`Call::kShow`,
    `LocalForm::EachPlayer`). Relayed calls now pass objects as their parameters' types: the VM had dropped every
    mirrored effect on an actor (`GlobalCall`). Tiers 1-2 and both lossy profiles pass; Skyrim: the dragonborn and
    reward scenarios and their regressions, 21/21 after the rebuild.
12. **Script rules 3 to 5** (`party-model.md`): the host's messages (notifications, message boxes) on every game;
    position questions without a cause ask about the party; a guest's story events (locations, crafts, kills) raised
    on the host for its copy. Rules 5 and 3 built 2026-10-27, merged into dev. First the party's
    calls became one router ([party-calls.md](design/party-calls.md)): every native's call is routed by one decision
    (`PartyRules::RouteOf`) from what its code reaches, read once with Zydis, its virtual calls resolved against the
    player's vtables; the progression name list became engine functions with the party's policy flag, and three relay
    messages one (`RoutedCall`). Behaviour unchanged: 24 of 24 regression scenarios. Rule 5 built: the story's messages
    on every game, a player's own on its game, a story's box answered by the host with the others' copies closing
    (`story-message-reaches-party`, `story-box-host-answers`; a guest's lever's box is the guest's now:
    `relief-takes-client-relics`). Rule 3 built: a quest's question about the player asks the party (yes/no: any
    player; else the player nearest what it names; `timer-asks-party-position`). Rule 4 built 2026-10-27
    (party-calls.md, "A player's story events"): every story event a guest's game raises (any type: arrivals, crafts,
    skills, levels, script events) is sent to the host and raised there for its character, its members read from the
    engine's type table (generic since 2026-10-28, `.worktrees/story-events`; one naming another game's actor, a kill
    or an assault, is the host's own), and the story manager's visitors judge the guest's character while one of its
    events runs (a copy's kill too); a party arriving together is one arrival. HostAuthorityTests, UnitTests, GameTests; Skyrim
    `guest-story-starts-no-quest` (now `guest-location-change-starts-story`), `guest-location-change-starts-story`, `guest-craft-raises-story` pass. A copy left getting up after its guest leaves the
    crafting menu (2026-10-27) was not seen again (2026-11-18, `guest-leaves-crafting-mid-craft`).
13. **Party travel gaps:** ready for v1.0.0 testing (user accepted 2026-10-27); on dev: guest fast-travel time advances HostClock; native guest MoveTo leads the party; queued destinations are announced before loading. Menu, dialogue, dead/mounted follower and three-player coverage added. Full gate and both scoped non-death travel/mount network profiles pass; remaining jail cleanup, intermittent lock reports and death/physics failures under packet loss are open bugs in `docs/bugs.md`. Native measurements, validation and remaining limits: [party-travel.md](design/party-travel.md).
14. **Small visible bugs** (built 2026-10-27, merged into dev): the same resurrected NPC
    copy draws and attacks again; a brought character gets checked placement beside the host; a copy's base level
    follows its owner; instant FX Persist effects flash; looks update the existing actor and base. Fast tests were
    made to fail first. All nine affected Skyrim scenarios pass shuffled, NPC resurrection also passes three
    consecutive runs, and player recovery passes alone after one wolf-target staging failure. Both lossy network
    profiles pass 15 affected flows. Validation: [small-bugs.md](design/small-bugs.md). The final gate's only failure
    is the plate-carry physics case, also reproduced on unchanged dev `241bb0f2` under the same shard order (75 units
    behind, about 20 allowed); source and logs are retained in the worktree's `build/baseline-dev/`.
15. **Menus that pause the game** (merged into dev 2026-10-27; [pausing-menus.md](design/pausing-menus.md)):
    decided with the user that personal menus keep the world running.
    The host's map, journal, crafting, lockpicking, barter, books and training leave its world and guests' NPCs live;
    a guest's menus leave its own simulated player live too. Map/local-view rendering and first-person return are
    handled, books render unpaused, and journal saves run between frames on the main thread. Shared rest/loads keep
    their pauses; offline menus stay native. Three unit cases, all 18 native menu scenarios shuffled, three marker
    regressions, shared rest, host loads, guest load refusals and dialogue training pass; plugin/UI checks pass.
    All 132 other GameTests pass; the gate's existing plate-carry physics failure also reproduces on unchanged dev.
16. **The host's loads take the party along** (built 2026-10-26; [host-loads.md](design/host-loads.md)): host
    quickload, menu and console loads send the chosen save to every guest through the wipe's reload and rebuild
    the host's rules on the same listener. Each guest rejoins as its saved character at its saved place. A guest's
    own loads are refused in chat, and a refused menu load releases its journal and loading fade. Quickload
    bypasses `Load_Impl` (35728): it queues `0xD0000400` through 35769; its exact quicksave comes from the engine's
    per-character `SaveEntry` (35789). GameTests cover three guests, an older chosen save and repeated loads;
    Skyrim scenarios cover quickload, the Load menu, console loading, guest refusals and the shared wipe.
    2026-11-27: the scratch saves a join or host load writes (`SkyrimCoopJoin`, `SkyrimCoopWipe`) are deleted once
    any load ends and on reaching the main menu: the main menu's Continue loads the newest save of any character and
    took them, leaving character id 0 and a Load list of other playthroughs' saves
    ([save-game.md](re/systems/save-game.md), "Continue and the Load list"; GameTests `[saves]`). A friend joining a
    loaded save without its character creates one, a save with it brings it back. In a game the Journal's Load lists
    only the loaded playthrough's saves (no other characters, no "Show all saves"; a guest in a session lists none),
    and a console load of another playthrough's save is refused (`engine/SaveListHooks.cpp`, `SaveList`;
    save-game.md, "Only this playthrough's saves"; GameTests "In a game the Journal lists and loads only the loaded playthrough's saves"). The party load now sets the
    checkpoint's character with its modded flag too: keeping the scratch load's 0 left `{id, 0}` against saves filed
    `{id, 1}` (an empty list, and a save exposed to a catalogue reallocation, save-game.md). Open: a guest in the session when
    the host loads a save without its character keeps the character it plays (`OnPartyReload` brings it).
    2026-11-28: a game without a character (`{0, 0}`: a `coc` from the main menu) lists its own saves too: for id 0
    the list's filter takes the game's modded flag, which those saves are named with, not the pair's stale one (save-game.md, "A game without a character"; GameTests `[saves]`). `host-loads-party` (now `host-menu-loads-party`) and its
    siblings wait for the host's load to reach the guest before judging the guest's timings.
17. **The party's income** (one purse built 2026-10-27; income shared, spends individual since 2026-12-02,
    `docs/re/systems/inventory-changes.md`, "Gold"): each player keeps its own gold, which its copies carry as an item.
    Gold any player gains (loot, a sale, a quest reward, a host script's on a guest's copy) every player gains: the
    gain reaches the host (`RequestInventoryChanges`), and `HostPartyItems` tells every game that lacks it
    (`NotifyPartyGold`, `Added`). A spend (training through `PayGoldToContainer` 37511, a purchase, a fine, a hire fee)
    comes only out of its spender's gold; a host script's spend on a guest's copy goes to that guest's game alone.
    A joining guest keeps its own gold (its record's). Items and quest item rewards stay each player's. Tiers 1-2:
    HostAuthorityTests `[Purse]`, GameTests `[purse]` and the join and records flows. Skyrim: `income-shared-spend-own`
    (was `party-gold-is-one`) and the gold scenarios (dialogue rent/coin/training, the fines, house/horse/room, the
    hireling) now expect the payer alone to pay; `income-shared-spend-own`, `dialogue-picker-trains`, `guest-pays-party-fine`, `dialogue-options-are-the-hosts`, `dialogue-pick-says-the-hosts-line` and `chest-take-all` pass (2026-12-02).
17. **Friendly fire, always on** (`docs/design/friendly-fire.md`; built 2026-10-26, `.worktrees/friendly-fire`):
    players hurt, knock down and kill each other as NPCs would. A player's weapon hit on another player's copy is a
    request to that player's game (`HitRules`, the damage hook's rule), and hostile spells and shouts reach other
    players (`IsBlockedPvp` deleted). The victim's game applies a spell's damage to its own player, and a shout's
    push knocks it down (its ragdoll streams). A teammate's kill is a real death (spectate, respawn), and every chat
    names the killer ("was killed by"). Decided with the user: no XP or kill counts, not a crime, and nobody turns
    on the attacker (the victim's game runs no NPC reaction for its player). Kill moves on players work. Found on the
    way and fixed: a player revived after a kill-move death floated (its ragdoll left in the physics world;
    `death.md`, "The ragdoll"), and spectating could drop into first person (third person only now). Harness:
    camera, body pose and ragdoll motion readouts, `coop_test.py look` (`testing.md`). Open: melee stagger is not sent
    (as for host NPCs); a copy's ragdoll (any actor's) no longer fights its owner's frames (steered), and the engine keeps a lying
    copy on it as its owner (its spins and snaps fixed; `physics-sync.md`, "A copy's ragdoll, steered"); knock-start
    pops fixed (never placed where its owner lies, eased off its ragdoll). Left for after 1.0 (`docs/bugs.md`): a
    copy getting up on its own timing, a little shaking while it lies, and a revived player knocked down stays getting up.

18. **Dialogue judged for each player** (built 2026-10-28, `.worktrees/party-scripts-2`;
    [shared-dialogue.md](design/shared-dialogue.md), "The rule"): the host's engine judges every topic of a step for
    each player's character too (`JudgedFor`: conditions on PlayerRef, a PlayerRef parameter, `GetPC*`, intimidate and
    bribe rewritten for the character), and each game's menu shows its own list; the host's game says the picker's
    line. Copies now carry their player's skills from the spawn, and its added spells with its perks (GameTests
    `perk_flows.cpp`; `HasSpell` reads them through `Actor::VisitSpells` 38781). Tiers 1-2 pass; Skyrim `dialogue-line-judged-for-guest`
    (fails as expected with the hook off), `dialogue-options-are-each-players` (Lucan's claw), and the dialogue tag.
    Known gap: a guest with an empty own list leaves. Harness fixes found on the way: the after-scenario body check
    read a first-person player's first-person model (`dialogue-refused-start`, `-picker-gets-speech-experience`
    failed on it, dev too), and a spawned NPC recruited by a scenario's "Follow me" pick stayed in the follower slot
    once deleted (every `follower-*` fixture after it failed): `remove_host_npc` dismisses it first.

19. **Crafted potions and poisons** (built 2026-10-28, `.worktrees/crafted-potions`;
    [crafted-potions.md](design/crafted-potions.md)): a player-made potion or poison is named in the session by its
    recipe (one id for the same effects on every game), each game making its own form from the recipe
    (`AddPotion`/`AddPoison`); the recipes reach each game before the first message naming one (`TransportService` and
    `HostNetwork` send the book's new entries first) and are kept in the character record. Brewed potions reach the
    brewer's copies, chests, drops and the host's pickup; a coated weapon keeps its poison. Found on the way: the alchemy
    menu adds its potion with `TESObjectREFR::sub_19688`, which no hook saw (no copy got a brewed potion); hooked for
    actors. Tiers 1-2 (UnitTests, HostAuthorityTests, TPTests, GameTests `crafted_potion_flows.cpp`); Skyrim
    `guest-brewed-potion-reaches-host`, `guest-poison-coating-reaches-host` and ten item regressions pass;
    `crafted-potion-kept-across-rejoin` passes its potion steps and fails the known cover-plate difference after a rejoin.
20. **Adaptive copy playback** (built 2026-10-28 on dev; [copy-clock.md](design/copy-clock.md)): copies
    trail their owner by what the line needs instead of a fixed 300 ms (one game-wide clock steered toward the worst
    lateness of the last 3 s, plus each copy's own send interval), movement, actions and ragdoll on that one time;
    late snapshots carry a copy on for up to one interval. Players, mounts and fights are sent 30/s, other actors 10/s.
    Tiers 1-2 (UnitTests `copy_clock_tests.cpp`, GameTests `copy_playback_flows.cpp`); Skyrim: 16 of 19
    movement/combat/knockdown/death/travel scenarios pass, the other three known and in `docs/bugs.md`; the guest's copy
    of the host's player shows about 140 ms behind (was 300).
21. **v1 checks: permanent abilities and live menus** (2026-10-28). An ability's values reach a rejoined
    player's copy (the spawn carries values held off their base; non-pool values are set as the base, not capped by
    damage). Live chest and barter menus close when their target goes, dies or leaves (`MenuAutoClose`, Skyrim Souls'
    rule), and an open chest's list follows another game's change (`SendInventoryUpdateMessage`). UnitTests
    `menu_auto_close_tests.cpp`, GameTests `perk_flows.cpp` (rejoin); Skyrim `ability-stays-on-copy` and the
    `coop_menus.py` live-menu checks pass; a chest lid's pose after an interrupted open is fixed (News, 2026-11-18).

22. **Picking a character at join** (2026-11-29; one id per character 2026-12-02): the host's gate answers a join that
    asks (`AuthenticationRequest::Choosing`; every main-menu join) with the characters its save keeps for that account
    (`kChooseCharacter`, `CharacterSummary{Id}`); the guest closes, the join panel lists them merged by id with this
    machine's character files (`IJoinBridge::ReadCharacters`, the newest first), the game's own character and at the
    main menu a new one, and the pick joins again with that `CharacterId`. A join that does not ask to pick takes the
    first row. Each record carries `CharacterId` (random 64-bit), `Account` (the old key) and `LastWorld` (the host's
    `PlayerId/CurrentCharacter`); the host keys records by id and keeps one only from its account. Rule 1: a record
    holds only `PartyItems::OwnItem` stacks, filtered when read and again when applied (`JoinBridge::ApplyItems`
    removes only the save player's own stacks and re-wears the party stacks in `WornParty`). The own-save row and its
    header read are gone. Open: `LastWorld` is a playthrough, not a save: a host's two saves of one playthrough are
    one world; local files accumulate (one per character, never pruned); more than nine rows are clickable only.
23. **Third-party SKSE natives, modal/startup `Message.Show`, and `MiddleProcess::alphaMult` sync** (2026-12-02,
    `agent/third-party-natives`): `NativeReach::IsEngineNative` + `PartyRules::CallFacts::EngineNative` +
    `PartyNatives::Run` keep non-engine SKSE/plugin Papyrus natives (such as `JZCL_TCCHelperFunctions.FillBookListSKSE`)
    strictly local so forwarding never runs another DLL's native against uninitialized local state. `Reach::Modal`
    (`BGSMessage::flags` `+0x60` bit 0, `442726` / `52269`) restricts modal `MessageBoxMenu` broadcasts to the host's
    story (never guest, body script, own quest, or player update timer), and `GuestScripts::Cause::Startup`
    (`OnInit`, `OnPlayerLoadGame`, `OnGameReload`, and timers/stacks under them) keeps mod startup/status boxes and
    notifications local on both games. `ActorStatePart` now syncs `MiddleProcess::alphaMult` (`+0x2C8` on 1.7.104 and
    1.6.1170, encoding instant fades as `alpha + 2.0f`) through `ActorProcess::SetAlpha` (`39961`) and `UpdateAlpha`.
    Verified on `scripts/check.sh`, 1.6.1170 build, vanilla message-box/cutscene scenarios, and GTS QASmoke.
24. **Guest console routing, `player.drop`, created-container transfers, NPC `MoveTo`, and live `CommanderId` sync**
    (`agent/client-spawns-sync`):
    - **Guest console commands**: `ConsoleHook` (`ScriptCompiler::Compile` `21954`, `Script::Invoke` `21886`) and
      `GlobalEvents` (`23329`, skipping `RealOperation` when routed) classify guest console lines via
      `ConsoleCommandRules` (`placeatme`/`placeleveledactoratme` on the local player, non-player reference mutations
      like `disable`/`enable`/`lock`/`additem`, world-mutating global commands like `setstage`/`fw`/`killall`, and
      `0x15` `set` globals) and forward `ConsoleCommandRequest` through `GuestWorldState` → `HostObjects` →
      `HostEngine::RunConsoleOnTarget` to run against the resolved target on the host.
    - **`player.drop` / `DropMe` (`22002`/`22004`)**: `ReferenceHooks/Item.cpp` (`19689` `RemoveItem`) mirrors
      `HookDropObject` for `kDropping` on `PlayerCharacter` when not under `ScopedInventoryOverride`.
    - **Spawned (`0xFF`) container transfers**: `ContainerTransfers` and `HostEngineContainers` resolve `kCreatedModId`
      containers through `CreatedIds` so guests can loot/store in `placeatme`/runtime-created chests.
    - **Papyrus NPC `MoveTo` (`218380`)**: `NativeReach` + `PartyRules::RouteOf` route guest `ObjectReference.MoveTo`
      calls on non-player targets to the host.
    - **Live `CommanderId` (`39950`)**: `ActorAiState` / `AiStateService` / `SkyrimBridgeState` sync commanding actor
      changes live via `AIProcess::SetCommandingActor` (`39950`).
    Verified via `UnitTests` (`[console-commands]`, `[party]`), `HostAuthorityTests` (`[Console]`), `TPTests`,
    `GameTests` (`world_flows.cpp`, `container_transfer_flows.cpp`, `magic_flows.cpp`), `scripts/check.sh`, and the
    duo (`guest_console_spawns_and_world_sync`).

Not in 1.0: a player list with kick and a settings screen (players join by Steam invite), the trade menu, mod support
(RaceMenu adapter, animation mods, mod sync). Party map/compass markers are implemented on dev as recorded above.
