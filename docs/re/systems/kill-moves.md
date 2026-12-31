# Kill moves, end to end

Reviewed and reproduced 2026-11-04 on 1.7.104. Scenarios `kill-move-runs-full-length`, `kill-moves-cross`,
`kill-move-drops-at-blow`, `kill-moves-by-weapon`; GameTests
`[kill-move]`, UnitTests `[replay-state]`.

## Busy pairs (2026-12-10; moved off holds onto Busy)

A kill move any game's own actor starts (whoever owns the victim) uses **Busy** (`HostLocks`, `LockService`,
`KillMoveService`; `docs/design/sync-kinds.md`): the host sets both actors busy in `kKillMove` for every game, carrying
the pair's `ActionEvent`, and nothing changes hands. The victim's own game starts its half directly from `Busy(kKillMove)`
at its tick on the copy's playback clock; watching games read `Busy(kKillMove)` in `ActorStateService` as the sole
source for `InKillMove` and killer; the attacker's game kills a copy victim at its own clip's blow ("The attacker
kills", below).

```
attacker's game                       host                          victim's game (an NPC's: the host's)
its actor's pa_Kill... accepted
(38949: StartPair 32803 began it)
  LockRequest{kKillMove, attacker, --> neither actor busy/held,
    victim, tick, actionId}            KillMoveRules (NPC CanPair)
  the pair plays on meanwhile          NotifyLock{Set=true} -------> the attacker's copy starts pa_Kill...:
  its action sent, with its target                                   32803 with this game's own actor, which
                                                                     plays its half
busy: its copy of the victim dies by
  its own clip here (AllowKillMoveDeath)
its clip's KillActor (42838): the
  copy dies a frame later (37896)
  ActorKillRequest{victim, killer} --> from its starter alone ------> NotifyActorKill: in its kill move, ended by
  its ragdoll is this game's physics'  (HostValues / HostBodies)      its recorded killer (38614); else KillImpl
  (BodyService::ClaimRagdoll)        <-- its death, as an owner's <--- its death sent (KillerId)
its own actor out of its kill move:
  LockEndRequest{kKillMove, attacker} -> NotifyLock{Set=false} -----> cleared on every game
refused (NotifyLockRefused, to the asker alone): the attacker yields its pair;
  kLocked (either actor already busy or in a hold: crossed kill moves): its blow dropped
  kCannotPair (an NPC dead or kProcessMe clear): tries ActorPerformPlainly once (42350's second try)
  kNotOwner (sender does not own Starter): no plain swing
  other games never receive the refusal: they skip a pair start not marked Busy (remembering it once in case
    NotifyLock arrives after the replay reaches that tick)
a kill move's blow on the victim's copy (by its recorded killer): dropped at its source (hooks/Copy/Hits.cpp, CopyHits)
```

- **Why nothing is taken (2026-12-08).** From 2026-11-20 an NPC victim was the holder's game's for the pair, so it
  died on the attacker's screen at once. That only moved the wait for the death to the other games (the host's copy
  held its pose 0.1 to 0.3 s for the guest's death), and the hand-back cost its own faults: the victim back mid-fall,
  the host's later kill played over the holder's, a death lost in the race with the take-back, a corpse kept until it
  rested. A player's character was never taken, and its path served both. The take stays for rides (`mounts.md`).
- **Read in IDA (2026-11-20).**
  - `KillActorHandler` 42838 kills through `Actor::QueueKill` 37316 with the pair's other participant as killer
    (null when its lookup finds none), after ending a non-scripted deferred kill only.
  - The victim's `Character::EndKillMove` 38614 (`KillMoveEndHandler` 42871) also queues a kill, by its recorded
    killer (+0x108), with no `KillActor` event. Under a held kill either only counts: `DeferKill` 38617 raises
    `MiddleHigh +0x2F8` above 1 (`MiddleProcess::deferredKill`, 0 none, 1 held), and 40036 queues the count for
    `g_thePlayer` as the hold ends (`Actor::EndCopyKillHold`: kept for a hold, dropped for a take-back).
  - Every engine caller of `Actor::EndDeferredKill` 38618 passes scripted 0 (`Set3D`, `MoveToLow`, `MoveToMiddleLow`,
    `Revert`, 37947, 37972, 42838, `FlightLandEndHandler`, 42907, `Actor::SetGettingOnOffMount` 37462: a rider's non-scripted hold through a get-on); only Papyrus passes 1, and 40036
    acts only on a matching flag. So a copy's scripted hold (`UpdateCopyAI`) outlives the copy: `TakeOwnership`
    ends it (`Actor::EndCopyKillHold`, its count dropped). Inferred, not read: the hold goes with
    the middle-high process data when that is dropped.
  - `KillImpl` 37896, after the deferred-kill test: `IsDead` (vfunc 0x99) returns at once.
  - 38949: `started = StartPair(32803) && the graph event sent`; our hook sends only accepted actions, so an accepted
    action with a target event is a pair begun. (32803 also returns 1 for two actors already in one instance, but the
    selection checks 39002 refuse an unforced action of an actor in an instance first.)
  - **The engine's fallback for a refused pair** is in the player's controls, not the idle tree:
    `PlayerControls` 42350 (from `AttackBlockHandler` 42435, action 45) performs the action with the swing target
    (`Func5` 41557); refused with a target, it clears the event names and the target (`BGSActionData_SetTarget` null)
    and performs it again in the same call: the tree then picks a plain swing. `coop_PickIdleForAction` (from 37147)
    makes one pick per perform, no retry. `Actor::PerformPlainly` is that second try.
- **The kill is the attacker's game's, not the forwarded hit:** a hit on a copy in its kill move by its recorded killer
  is dropped at its source (`hooks/Copy/Hits.cpp`, `CopyHits::IsKillMoveBlow`), and the starter's word kills (`ActorValueService::OnActorKill`).
- **Watching games** start a local-partner kill move directly from `Busy(kKillMove)` (which carries the `ActionEvent`)
  at its tick on the copy's playback clock, yielding a losing local pair if crossed. A refused kill move never sets
  `Busy`, so watching games have nothing to skip or remember; the queued action applies state flags only.
  `ActorStateService` reads `Busy(kKillMove)` as the one source for a watching copy's `InKillMove` flag and killer.
- **Learned on the duo (2026-11-20), each now a GameTests flow that failed first:**
  - *The plain swing bypassed our hook.* `ActorMediator::PerformAction` calls the trampoline: the swing was not sent and
    the yield's blow guard (`ClashUntil`) dropped its blow ("14's blow on FF00080D dropped"). `PerformPlainly` enters
    38949 at its own address, as 42350's `Func5` does. Then (`frozen-wolf-kill-move`, 5 of 5): refused `kCannotPair`,
    the yield, `attackStart` taken, its blow forwarded, the wolf dead.
  - *A short winner's blow came first* (bugs.md's entry, now closed): the guest's refusal at 04.451, the host's
    `ShortD` hit applied at 04.812 as a plain death, the host's pair reaching the guest at 04.895 behind the yield's wait.
    The kill move's blow on the victim's copy is dropped at its source (`hooks/Copy/Hits.cpp`, `CopyHits::IsKillMoveBlow`):
    a kill move's hit is never forwarded to its victim.
- The kill move's judgement is `KillMoveRules::Judge` (registered on `HostLocks` by `HostCombat`): players always
  allowed; an NPC must be able to pair (`HostGame::CanPair`).
- Seen, not read: a frozen wolf (AI off) at -24 health after two plain hits, not dead.

## The attacker kills, and owns the fall (2026-12-09; on Busy 2026-12-10)

A copy killed on the attacker's game while `Busy(kKillMove)` is dead on every game, and its ragdoll is that game's.
The attacker's game decides the death and the victim's game obeys (`KillMoveService`); `HostLocks` only locks the two.

- **What it replaced.** The victim's copy held its pose at its clip's `KillActor` (`PoseHeldUntil`, 1.5 s) until its
  owner's death arrived. Measured on the duo (`kill-move-on`): 22 frozen frames, 347 to 363 ms, on the attacker's
  screen: the host's clip runs about 0.2 s behind the guest's, and its death takes about 0.15 s to come back.
- **Why a copy could not die by its clip.** `UpdateCopyAI` holds a scripted deferred kill on every copy each update
  (`StartDeferredKill` 38616), so 42838's and 38614's `QueueKill` 37316 only count (`DeferKill` 38617,
  `MiddleHigh +0x2F8` above 1). 42838 ends a non-scripted hold only, so the copy's stays.
- **Now.** While `Busy(kKillMove)` is set for the attacker, `KillMoveService` enables `AllowKillMoveDeath` on the
  victim's copy, so `UpdateCopyAI` runs that counted kill instead of renewing the hold (`ReplayState::ClipKills`,
  `DeathCalls::KillByClip`: the hold ended, `KillImpl` 37896 with the copy's killer). The copy dies the frame after
  its clip's blow, as Skyrim's own victim does. A game that did not start the move still holds the pose.
- **Its owner's game** dies by the starter's word (`ActorKillRequest`, which `HostValues::OnActorKill` passes on only
  from `HostLocks::PartnerOf(victim, kKillMove)`), at once: in its kill move, `Character::EndKillMove` 38614 (its
  recorded killer); out of it, `KillImpl` 37896 by the attacker, so a copy dead on the attacker's game never has
  a living owner.
- **The blow.** A hit on a copy in its kill move by its recorded killer is dropped at its source
  (`hooks/Copy/Hits.cpp`, `CopyHits::IsKillMoveBlow`), never forwarded, kept or applied later.
- **The fall.** The attacker's game takes the dead copy's ragdoll (`BodyService::ClaimRagdoll`, the path a dragged
  corpse takes; `HostBodies::MayClaim` accepts `HostLocks::PartnerOf(victim, kKillMove)`), so every other game plays
  the attacker's frames. The busy entry ends when the attacker leaves its clip (`LockEndRequest`); the host accepts
  the starter's frames while busy and anyone's for a corpse after. The death's report (`ActorKillRequest`) and the
  ragdoll's take are `KillMoveService::OnBlow`'s (on `CopyKilledByClipEvent` from `DeathCalls::KillByClip`).
- **Measured after (one `pa_KillMoveI`):** no frozen frames; the guest's victim dead at 3196 ms, the host's at 3230 ms;
  no ragdoll jumps on either game.
- **Open.** The starter's rest of a taken ragdoll was not heard as a rest by the host (it called the authority silent
  after 2 s and took the body back, already at its rest place). The host as starter takes no ragdoll (no keeper).

## A copy in a kill move before its pair (2026-12-05, `kill-moves-by-weapon`)

Found while an NPC victim was taken (both halves copies on the host); the rule stays for any game where the victim is
a copy. Plain actions are no longer replayed on copies (stream-only), and the victim's half is left to the attacker's
pair (`CopyAnimation`'s `RunPair`: played alone, it refuses that pair). Measured, not read: why the engine refuses a
pair on a target whose `bIsSynced` is already on.

## A victim half cut short (2026-11-28, playtest "the guest's model stuck somewhere he was not")

Crossed kill moves left the winner's copy on the loser's game with its skeleton frozen where the pair was, for good,
while the copy (its reference, capsule and name) walked on with its owner. Scenario `kill-moves-cross-frozen-copy` (now `kill-moves-cross`)
(every crossed exchange: 3 of 3 on the duo); GameTests "Crossed kill moves: the winner's copy on the loser's
game walks with its skeleton"; UnitTests `[copy-ragdoll]`.

```
loser's game: its player's own pair on the winner's copy
  the copy plays the victim half: AddRagdollToWorld 42873 (graphs' ragdolls reset, the 3D in the world, layer 8)
    its bones' blend strength 0 in that frame (measured; the writer inside 42873 not read)
    driveToPose 58291, the next frame: bodies not keyframed set dynamic (hkpRigidBody::setMotionType 60908, read)
  the host refuses the loser's hold (kHeld): the yield (EndPairsOf) cuts the victim half short, nobody dies
  out of its kill move, the copy mirrors its owner's layer 0 (SetCopyPhysics -> Actor::SetBodiesLayer: was 36924 only)
    bodies out of the world, still dynamic: nothing moves them
  each node update: bhkBlendCollisionObject::UpdateBoneFromBody 78910, blend 0 -> each bone = its body (78382,
    local too): the skeleton stays at the cut, the COM's local recomputed each frame to keep it there
```

- **Read in IDA.** `bhkBlendCollisionObject` (vtable ID 239339): `SetMotionType` 78912 (slot 0x2E) sets blend strength
  (+0x28) 0 for a dynamic motion type, 1 otherwise; `UpdateBoneFromBody` 78910 (slot 0x2B) blends the bone's world
  between its animation and its body by it, with no test that the body is in a world. `driveToPose` 58291 sets each
  body's motion straight on Havok (60908 at `0x140AC79FE`), not through 78912.
- **Read in IDA and the behaviours (`behavior_dump.py`).** `1hm_behavior`'s `VictimState` leaves on `PairEnd` for
  `1HM_Ready_State` and sends nothing; only `0_master` sends `RemoveRagdollFromWorld`. So a living vanilla victim keeps
  its ragdoll in the world, where `driveToPose` 58291 runs each step and sets each body keyframed or dynamic by its
  bone's track (the 4/1 loop at `0x140AC79AC`). What vanilla does with a victim whose pair is cut was not played. The
  only engine end of a living actor's ragdoll read is `AIProcess::EndKnockState` 39897: every graph's
  `RemoveRagdollFromWorld`, then the 3D keyframed (`SetMotionType` 4).
- **Measured (duo, the trace's `blend` and `body_motion`).** The copy's COM blend 1, body motion 4 until
  `AddRagdollToWorld`; blend 0 in its frame, the first body dynamic (motion 2) the next; then our mirror took the bodies
  out (layer 0) and they stayed dynamic.
- **Measured (duo, harness `skeleton`, `ragdoll`).** The graph's `rootNode` is the drawn 3D, and the four nodes read
  (NPC Root, COM, Pelvis, L Foot) are among its 99 `boneNodes`, which `WritePoseToBoneNodes` 63856 writes;
  world-from-model on the copy. COM's world identical to the decimal across reads while the copy moved 300 units, its
  local changing; the foot's local fixed. Resetting the ragdoll driver (BSIRagdollDriver vfunc 5) changed nothing, and
  63564 said the graph was not eligible for the physics step's list at each read (a sample, not the listener's record:
  physics.md); `reset_3d` (fresh collision objects, blend 1) freed the skeleton at once.
- `StartPair` 32803 also calls `Actor::EnterPairedSim` 32847 on both actors (boolFlags 0x800000, controller `kNoSim`,
  filter bit 0x8000), undone by `Deactivate` 32797: not involved here.
- **Where we diverge.** Two engine removals are read: `EndKnockState` 39897 (a knocked actor's: every graph's
  `RemoveRagdollFromWorld`, then the 3D keyframed) and the graph event's `RemoveRagdollHandler` 42877 (36924, or 77864
  at once, with no motion type change; `0_master` sends it, from which states was not traced). What vanilla does with a
  victim whose pair is cut is inferred, not traced: its `VictimState` exit sends nothing. Our mirror took a living
  copy's dynamic ragdoll out with 36924 alone, where nothing moves it again: that is the bug, wherever the bodies came
  from.
- **Fix.** `Actor::SetBodiesLayer` runs `BodiesLayer::For`'s steps (shared with the fake): out (layer 0), removed then
  keyframed, 39897's order; a layer, keyframed, set, added; bodies out of the world but one still dynamic count as not
  done. So one call at the change, no polling. The copy's bodies stay its own (no mirror) while it lies, gets up (knock
  state 5 or 6: 37491 leaves 6 out of "lying", while 58291 still simulates its limbs), is in its kill move, or is dying
  (`ReplayState::TakesOwnerBodies`): dead, or holding its pose for its owner's death. That last matters: a person's victim clip sends `KillMoveEnd` with
  `KillActor`, so its copy is out of its kill move and alive until its owner's death, and keyframing then made that
  death's fall flicker (`kill-move-kills-guest`, once, under an earlier version of this fix).
- **After** (duo, the shared-steps build): `kill-moves-cross-frozen-copy` (now `kill-moves-cross`) 3 of 3 (2 of 2 red, 342 units off, on a build
  whose layer 0 did not keyframe), `kill-move-kills-guest`, `kill-moves-cross`, `knockdown-lies-as-host`,
  `guest-knockdown-lies-on-host` (now `revived-guest-gets-up`) 1 of 1, `furniture-client-player` and `guest-rides-host-horse` 3 of 3 each after one
  guest crash in a graph stream replay (bugs.md, "Seen once in the run of 2026-11-22"; nothing of this change on its
  stack).
- **The race itself works.** Both orders (host first, guest first) ended with one winner and every copy at its owner's
  place once the skeleton is set aside (`kill_move_exchange`, now with `first`): the host's hold wins a simultaneous
  pair (its own hold is in-process), the loser yields and plays the winner's pair.
- **The sword of freezing.** A vanilla "of Freezing" enchantment slows its victim (the guest's `SpeedMult` 100 to 75
  after three hits) and does not paralyze; plain hits with it left the copy on its owner (13 units). Not involved: the
  frozen skeleton needs only the cut-short victim half.
- The playtest's logs (2026-11-26 bug reports) hold no kill move line; the session it happened in was not among them.

## A victim's death and its killer (step 0 read 2026-12-08)

- **An owned actor's death.** The owner's game sees it die (`ActorValueService::RunDeathStateUpdates`) and sends
  `DeathStateChangeRequest` (dead, the death action's tick, reanimated, `KillerId`: the owner's +0x108 by session
  id); the host relays it from the owner (`HostValues`). A copy's game keeps it (`OnDeathStateChange`), sets the killer
  on the copy (`CopyFollowKiller`) and, once the copy replayed the owner's death action (`DeathActionReplayedEvent`),
  kills the copy (`ApplyDeathState` -> `KillActor`): `Actor::Kill` ends the copy's scripted deferred kill
  (`EndDeferredKill` 38618) and calls `KillImpl` 37896 with that killer (`Actor::CopyKiller`). `KillImpl` is the whole
  kill on that game: dead flag, `TESDeathEvent` (OnDying/OnDeath), `ActorKill`, the story manager kill event.
- **The killer.** Passed null, `akKiller` was None, the story event had no killer, and the invalid handle went over
  the +0x108 the copy's own clip recorded (0x6aa99c, 0x6aad14, 0x6ab6e5). A game's own player is not credited for a
  copy's death (perk entry 9 `AddLeveledListOnDeath` and the VATS count run only for `g_thePlayer`, 0x6aa6e1); its
  kill credit is the host's (`HostDeath`).
- **A copy's hold.** A copy holds a scripted deferred kill (`UpdateCopyAI`, `StartDeferredKill` 40033: one hold per
  actor, its scripted flag OR'd); a kill under it only counts (`DeferKill` 38617, `MiddleHigh +0x2F8` above 1). An
  actor this game takes (a horse) ends the hold with the count dropped (`Actor::EndCopyKillHold`).

### A blow and its clip's end in one update (2026-11-22)

A person's victim clip sends `PairEnd`, `KillMoveEnd` and `KillActor` in one update (12 of 12 measured; a wolf's sends
`KillActor` first). `QueueKill` 37316 only records the killer and queues task 10 (`ActorProcess::IsKillQueued` 40011,
`+0x331`); `KillImpl` clears it (`SetKillQueued` 40012) when the task runs, a frame later on the duo.
- **A clip without `KillActor`** (measured 2026-12-05 in one game with no session).
  `pa_KillMove2HMSlash` (greatsword `1359D` on a bandit `3DE53`), 2 of 2: the victim's clip sends `PairEnd` and
  `KillMoveEnd` 0.63 s into the pair and never `KillActor`; it dies by `KillMoveEnd`'s handler (38614, `QueueKill`).
  The host in a session does the same (0.58 s). Its other kill moves (`2HMStabA`, `2HMUnderSwingLeg`) send
  `KillActor`. So the harness takes a victim's blow as its `KillActor`, else its `KillMoveEnd` (`kill_blow`).

### Each game's victim half ends by its own clip (2026-12-17, `friendly-fire-guest-lands-once`)

The duo's guest, the victim, failed one back stab in three: its own clip never sent `KillActor`. Measured over 18
traced back stabs: the guest's victim clip reaches its blow -75 to +29 ms from the host's. When the host's clip ran
ahead, the host's pair reached `Finishing` (and its blow, `NotifyPairDeath`) while the guest's clip was a frame or two
short of its blow. The guest then stopped its halves (`KillMoves::Restore`: the attacker copy's `pairedStop`, then
the victim's `PairEnd`) and ran the starter's death (`KillImpl` 37896, whose death action ends a pair). The guest saw
`DeathAnim` instead of its `KillActor`.
- **Read** (`EndKillMove` 38614, comment at `0x1406cc8b0`): `QueueKill`, `EndDeferredKill`, then the kill flag
  (`flags2 0x4000`) cleared. A person's victim clip sends `PairEnd`, `KillMoveEnd` and `KillActor` in one update
  (above), so the flag is off in the update of its blow.
- **Now.** A game that follows the starter keeps its halves while its victim is in the instance with its kill flag
  (`HoldsForClip`), and the starter's death waits for the same (`DecideDeathPlayback`). A pair the starter retires
  without a blow (attacker staggered, dead, gone) stops at once, as before; so does a run whose own pair ended.
  dc4d621a2 never stopped a game's pair on another game's word: each game's clips ended themselves.
- **The blow is `KillActor`, not the flag (2026-12-19, `native-pairs`).** A wolf's clip sends `KillActor` about 1 s
  before `KillMoveEnd`. Waiting for the flag, the host's wolf died 1.09 to 1.50 s after the guest's in 3 of 3 runs
  (0.04 to 0.06 s in the 3 before the hold). Read: `KillActorHandler` 42838 always calls `QueueKill` 37316, also
  under a copy's scripted hold, and leaves the flag alone. The adapter notes that call on the victim's pair
  (`PairActor::struck`), and it ends the wait. It counts only while that pair plays and the killer 42838 names is the
  attacker of the same instance (`ReachesBlow`), and a new pair starts unmarked. A clip without `KillActor` still
  ends the wait by its flag.
- **Kill before teardown so `ActionDeath` sees `IsInInstance` (2026-12-21, `kill-moves-every` giant ragdoll).**
  In `20261221-162032-kill-moves-every` (guest attacker), 5 of 5 giant kill moves ended with all 20 corpse bodies awake
  on both games; in `20261221-165910-kill-moves-every-host` (host attacker), 7 of 7 slept cleanly. Read in `Skyrim.esm`
  and IDA (1.7.104):
  - Under `ActionDeath` (`0x5DD59`), `GiantDeathWaitRoot` (`0xC868F`) has two children in order:
    `GiantDeathWait` (`0xC8690`, event `DeathAnimation`, conditions `GetPairedAnimation() == 0` [cond 313,
    `GameFunc::native::GetPairedAnimation` 21580, calling `BGSSynchronizedAnimationManager::IsInInstance`] and
    `IsBleedingOut() == 0` [cond 580]) and `GiantBleedOutDeathWait` (`0xD3D5A`, event `Ragdoll`, unconditional).
    `GiantDeathRoot` (`0x51429` -> `0x5142A` / `0xD3D59`), Bear (`0x452CD` / `0x102076`) and Spriggan
    (`0xEAA49` / `0xEAA4A`) follow the same pattern.
  - A giant's victim clip raises `PairEnd`, `KillMoveEnd` and `KillActor` while its `BGSSynchronizedAnimationInstance`
    is still live. On the attacker's game (12 of 12 traces), `KillActorHandler` (42838) ran `KillImpl` (37896) while
    `IsInInstance` was 1, so `ActionDeath` skipped `0xC8690` and picked `0xD3D5A` (`Ragdoll`): `GiantProject` accepted
    `Ragdoll`, raised `RemoveCharacterControllerFromWorld` and deactivated the instance.
  - On the non-attacking game (12 of 12 traces: host in `162032`, guest in `165910`), `KillMoves::BetweenFrames` ran
    `Restore` (`StopHalf` -> `EndPairsOf` 32809) 0.5 to 1.1 ms before `ApplyDeaths` (`Pairs::Die` -> `KillImpl`). That
    flipped `IsInInstance` to 0 first, so `ActionDeath` picked `0xC8690` (`DeathAnimation`), which `GiantProject`
    refused (`INPUT DeathAnimation (not taken)` in 12 of 12): `RemoveCharacterControllerFromWorld` never fired (0 of 5
    on host in `162032`, 0 of 7 on client in `165910`). When the host owned the giant (`162032`), its character
    controller stayed in the world inside the 20-body dynamic ragdoll, keeping all 20 bodies awake on the host and
    streamed awake to the guest.
  - Now `HoldsFinish` keeps the non-attacking game's synchronized instance live while the starter is still
    `Finishing` (until `NotifyPairDeath` or `NotifyPair(Retired)`) and `ApplyDeaths` runs ahead
    of `Restore` (`StopHalf`) once both the clip's blow and the starter's blow have landed, matching the attacker's
    `KillImpl` -> `Deactivate` -> `Restore` order. Tested in `GameTests` `[giant-ragdoll]` and `UnitTests`
    `HoldsFinish`.

## Every kill move (2026-11-23, `kill-moves-every`)

The kill moves are idles (IDLE records) in the action idle tree, not engine code: a normal swing's pick walks
`AttackRightRoot > NonMountedCombatRight` (a power attack `PowerAttackRoot > NonMountedCombatRightPower`, the same
kill moves as twins without the `00` suffix), children in their `ANAM` sibling order, the first whose conditions
pass. `scripts/re/kill_moves.py <Data>` lists every one (145 `pa_Kill...` events in the base game and DLC, 344 idles
naming one); `--rows` walks the tree's conditions per victim race, weapon and side and writes the table
`scripts/coop_harness/kill_moves.json`: 112 rows, 84 kill moves a player's normal swing can pick. The 84 are
candidates: the walk's first-passing-child order and its fallback to the next sibling are inferred from the records, not
read at `TESIdleForm` 24570 (the pick, 37147 -> 24602 -> 24570, traced in `agent-piece-4b.tsv`).

```
NonMountedCombatRight (children in order)
  sprint attacks
  KillingMoveSneakBackA00   sneaking, undetected
  KillMoveFrontSideRoot00   GetRelativeAngle 90..270, GetTargetHeight -35..35, ShouldAttackKill (38559), KillMove global,
                            the player only on target.IsLastHostileActor, weapon drawn, not blocking or staggered
    <race roots>            target.GetIsRace (draugr, falmer, wolf, troll, sabre cat, bear, spider, spriggan, hagraven,
                            giant, centurion, dragon, DLC races), then by GetEquippedItemType
    KillMoveShortRoot00     target ActorTypeNPC: by weapon (blade, axe/mace, 2HM, 2HW, H2H, dual wield, decap perks)
  KillMoveBackSideRoot00    target ActorTypeNPC, GetTargetHeight -35..35: back stabs, 2HM/2HW from behind, suplex
  plain attacks
```

- Siblings carry `GetRandomPercent`: a row's swing picks one of its kill moves at random, so `kill-moves-every` swings a
  row until each played (twelve tries per kill move), the rows with perks last: half of their swings pick a decapitation.
  A group whose children all fail is taken to pass on to its next sibling: inferred from the tree's shape, the pick
  (37147) not read for it.
- The decapitations need `SavageStrike` (1H) or `DevastatingBlow` (2H): the rows with perks add them.
- Not in the table: dual wield (the verb equips one hand), bleeding-out victims, sneak kills, power attacks (the same
  kill moves), creature and NPC attackers (`KillMoveRootDragon` and the creatures' own trees), dragons as victims (`KillMoveDragonRoot00`:
  `pa_KillMove2HWDragonRodeoSlash` and others; the harness cannot stage a dragon).

## Slopes (2026-11-23)

Not settled. Playtest item 16. What limits a kill move here may be the idles' height window, the pair's start, or both.

- **Read in IDA.** `GetTargetHeight` 21551 (condition 720): `param.z - subject.z`, 0 when either is null. Every kill
  move root needs -35..35 (the suplex -20..20), and the records name no reference (CTDA parameter 1 is 0). Not read:
  what the condition item passes for an empty reference, so whether the window acts at all.
- **Read in IDA.** `LayoutParticipants` 32792 gives a support's mark the lead's height; `TryMoveTo` 78260 sweeps it
  there, `MoveCheckCountsLayer` 78300 picking layers (`0x01010000`: terrain, static, ground). What a contact's value
  means to its depth test is not read. The sweep only asks: 78260 puts the controller back after its cast, and the pair
  itself slides the actor to its mark in its first 0.2 s (alike in both games, 2026-12-28).
- **Measured** (duo, Riverwood's hillside, 24 degrees, a restrained bandit, a sword). The attacker moved to the victim's
  height: 25 below, raised 34; above, lowered 17 to 28 (so here the victim leads). Attacker above its victim by 18.4:
  no kill move; 23.2, 24.4, 24.5, 25.6, 40.2 and one unread: paired; 35.3, 35.6 and 43: none. The height is read before the
  swing. 40.2 pairing contradicts a strict window.
- The refused swings at 18.4 and 35.6 logged `PairEnd`/`pairedStop` inputs before the plain `attackStart`, those at 35.3
  and 43 none. Inferred: a pair begun and refused in the first two, never picked in the others. Which check refused is not read.

## A sabre cat staged at the melee gap (2026-12-21, `kill-moves-every` 20261218-092042)

Every sabre cat row swung a plain attack. The predicted state was right in all six (`attack_target` the cat,
`should_attack_kill` and killable) and `attackStart` carried the cat as its target, so the pick ran. The sabre cat
subtree adds only race and weapon conditions (`scripts/re/kill_moves.py`), so the shared root's `GetTargetHeight
-35..35` refused it. `stage_pair` places the player `MELEE_GAP` (90) from the cat's origin, on the side it faces. That
spot is inside a cat's head, and the harness's floor ray hit its body, so the placement put the player on top. Every
failed swing left from 38-91 units above the cat, 91-100 units away. Every paired swing was level (dz 0): troll 97,
bear 131, and the one cat that paired, 093907, at 140 once the player had slid off. Vanilla refuses the same blow. The
harness's placement now refuses a spot on an actor's body and takes the nearest clear side at the same 90 units. From
there the sabre cat, the bear and the giant played their kill moves.

## What a first blow needs (2026-12-02, `frozen-wolf-kill-move`)

A blow is a kill move only if all of these hold for the attacker's game, in this order:

1. **The pick** (the idle tree, "Every kill move"): `ShouldAttackKill` = `Actor::WouldAttackKill` 38559: the target alive
   and `CanBeKilledBy` (37229), then a predicted hit's `kFatal`, set in `HitData::coop_SetFatalFlags` (`0x1407F1CC0`,
   from `HitData::Populate` 44001) when the target's health plus the hit's `GetDifficultyDamage` 37506 is at or below
   0, and never for an invulnerable target (`MagicTarget` vfunc 4, 37725: the base's flag, a ghost, or vfunc 0x5E);
   false too when the attacker's `doNoDamage` (middle-high `+0x324`, 39996) is set and it is not in combat. No random
   number; `IsLastHostileActor` 21743, the facing (90..270), `GetTargetHeight` -35..35 and the weapon type. The
   harness's `idle_conditions` on the kill move idle (a wolf's `0x100ECB`) lists each.
2. **The pair's start** (`StartPair` 32803): `AddParticipant` 32782 for each half, `LayoutParticipants` 32792 (the
   support swept to its mark at the lead's height), the victim's half (`Func5` 41557). Any failing deactivates both
   halves (`0x14054FD2C`): `PairEnd`/`pairedStop` inputs from `StartPair`, no `pa_` action, a plain `attackStart`.
   Measured: the guest 22 to 32 units above a wolf's copy, every idle condition true, refused that way (3 runs); once
   `GetTargetHeight` itself failed (the copy over 35 below), and a run before these showed no `PairEnd` at all (not
   picked, fits the same). The copy level with the guest (within 10): the pair started, 3 of 3. Which of the layout and
   the victim's half refused is not read; the layout's sweep into the floor fits "Slopes".
3. **The hold** (a guest's blow on a host NPC): the host's word, "Held pairs".

A copy of an NPC frozen as it spawned bobs 10 to 30 units under its owner (`docs/bugs.md`, "A copy of an NPC frozen at
spawn bobs"), which is what broke step 2 in the scenario: it now lets the wolf land thawed and freezes it there.

## What a wound does to the victim (2026-12-21)

`kill-moves-every` 20261221-131624 brought each restrained victim to 3 health and swung about 2 to 5 s later.

| victim (base) | at 3 health | the swing |
|---|---|---|
| draugr `1FB8F` | `BleedOutEnter`, life state 8 on its owner; it slides up to 100 units back | the draugr root needs `IsBleedingOut() != 1`: a plain blow; a dagger finds no target in reach |
| giant `23AAE` | `BleedOut_Idle`, 95 units back | no target in reach |
| hagraven `23AB0` | about 105 health 5 s later | not a fatal blow, no kill move; it then killed both players |
| spriggan `23AB9` | 107 health at the swing | not a fatal blow |

Bandit, falmer, wolf, troll, sabre cat, bear, spider and centurion stay up at 3 health and pair. Read in 1.7.104:
`Character::sub_38631` (called by `Actor::HandleHealthDamage` 38606) skips only the player, dead, essential, deferred-kill,
sitting/sleeping, reanimated (life 4) and ragdolled actors — not life 6 (`kLifeRestrained`). Its threshold `T` (26389) is
`TESActorBaseData::bleedoutOverride` when `kBleedoutOverride` (`0x40000`) is set, else permanent Health ×
`TESClass::bleedoutDefault` (or `fBleedoutDefault` 0.2). When `0 < health < T`, it computes
`bleedoutTimer = ((T - health) / T) * fBleedoutRate (15.0)`; at `>= fBleedoutMin (5.0)` (i.e. `health <= 2/3 * T`, with
`fBleedoutCheck = 1.0`), `Actor::SetLifeState(8)` overwrites life 6 (un-restraining the actor so `BleedOutEnter` slides it
back) and stores `bleedoutRate = T / 15.0`, `bleedoutTimer` and `bleedoutThreshold = T`. In `Skyrim.esm`: draugr `1FB8F`
(health 50, `bleedoutDefault` 0.1 -> `T = 5.0`, timer 6.0 s, rate 0.333 hp/s) and giant `23AAE` (health 591, `T = 59.1`,
timer 14.24 s) kneel at 3 health; bandit `3DE53` (`kBleedoutOverride` 0), spider `23AAA` (`bleedoutDefault` 0) and wolf
`23ABE` (health 22, `T = 2.2`) stay up. Still not read: what heals the hagraven and spriggan (their races' health
regeneration is 0). None of this is ours. `ShouldAttackKill` only asks for a fatal blow, so `kill_move_on(healthy=True)`
leaves the victim its health and adds 200 to the attacker's `attackDamageMult`: all four paired on the first swing, on
either player.

A kneeling draugr's copy previously lost life state 8 because `38631` never runs on copies (deferred kill), leaving
`bleedoutTimer` and `bleedoutThreshold` at 0: `Character::UpdateMagicAndRegen` (38785) -> `Actor::sub_38632` cleared life
8 -> 0 on the next frame (and `38492 -> 38633` on any positive health delta), so `IsBleedingOut` was false on the copy
and a guest's sword played the draugr's kill move 3 of 3 times where the host refused 2 of 2. Holding
`Actor::kNoBleedoutRecovery` (`flags2 & 0x20`) on a copy while `down == 8` (cleared on stand-up, death or release, and
never cleared if already set on the NPC's own record) stops `38632`, `38633` and local bleedout regen (`38460`).

## By weapon (measured 2026-11-22, `kill-moves-by-weapon`)

A restrained bandit (`3DE53`) or wolf, one hit from death, `KillMoveRandom` 100. Each paired on both games, the
victim dead on both, nobody left in the kill move, the attacker walking after. The bodies at rest: alike in 10 of
14 rows, then 13 of 14 (`docs/bugs.md`, "A kill move's dead copy awake or lying apart").

- Guest: sword `KillMoveI`, `KillMoveD`, `ShortD`, `1HMStabDownChest`; from behind `1HMBackStab`; dagger
  `1HMGrappleStab`, `1HMStabUpFace`; greatsword `2HM3Slash`; battleaxe `2HWChopKick`; warhammer `2HWB`; mace and
  war axe `ShortC`; unarmed `H2HBodySlam`; a wolf `1HMWolfB`.
- Host: sword `ShortB`; mace `ShortA`; greatsword `2HMStabA`; unarmed `H2HSlamA`; a wolf `1HMWolfA`.
- Lydia (a follower) gets no kill move: `kill_move_check` says no, and a plain swing at 3 health does not kill her.

`KillImpl` 37896 with a ragdoll (read 2026-11-22): any graph's driver holding a ragdoll instance
(`IAnimationGraphManagerHolder::HasRagdoll` 38085, vfunc 1) means no animated death: every graph's ragdoll into the
world, motion type dynamic, then the death action again with type 2 (flags2 `0x20000000`; cleared if refused), or
`Character::PlayRagdollInstant` 37186 when told to ragdoll at once. An actor already knocked (states 1-5, 7) skips
that part. It also clears the kill move flag (flags2 `0x4000`) itself: a dead actor is in no kill move.

## The path (what each game does for its half)

```
attacker's game                            victim's game
attack press: the idle tree picks
pa_KillMove... (ShouldAttackKill 38559)
PerformAction 38949
  -> 32803 starts the pair:
     32782 add each half
     32792 lay out, sweep support to mark
     Func5 plays the victim's half
         on the victim's copy
  action sent, with its target ----------> copy of the attacker replays pa_...
                                           (CopyAnimation::Update, game thread)
                                           -> 32803: the real victim plays its half
HitFrame on the attacker: a forwarded ---> DamageActorHealth: refused while the
hit                                        kill move holds the victim
                                           2_KillActor on the victim's clip:
                                           real death, credited to its partner
copy dies with its owner's <-------------- death action
death action
```

- Both directions work the same; an NPC victim's owner is always the host.
- A copy's half counts as at its mark (`ActorAnimation::Scene`), so its clip starts at once and nothing native slides it
  there. In a game that did not start the pair, movement takes the living attacker's copy to the mark with its owner's
  samples (`KillMoves::Sliding`). Until 2026-12-19 it stood still and made the whole move in one frame at `PairEnd`: 35
  units for 1HMDecap, 42 for 2HMDecap, 25 for KillMoveI. A victim, a player's too, keeps its mark, and the game that
  started the pair drives neither half. A goal published before the pair cannot move a paired body (`KeepsToClip`).
- The victim's own half comes back to the attacker's game as an action. That copy is already in the pair: skipped.
- A pair whose partner is a copy makes no instance here: each copy takes its half from its owner's graph stream, and
  `ActorStateService` sets `InKillMove` on both from `Busy(kKillMove)`. Only a pair whose partner is this game's own
  actor leaves the stream and calls `IAnimationBody::StartPair` (32803). Only the attacker's and the victim's own games
  hold an instance.
- An owner in an instance is recorded on but gives no sync point (`GraphStreams::HoldPointsWhile`): its synchronized
  clip waits for the mark on its instance (about 150 ms on the host, `KillMove1HMWolfA/B`, 2026-11-09), and its copies'
  clips take that wait as a pick (`HookUpdateSynchronizedClip`). A copy leaves the stream at the half's action only when
  its partner here is this game's own actor, and is back from a sync point after the pair (graph-input-stream.md, The
  one exception). Until 2026-11-11 every owner in an instance was off the stream.
- The instance ends at the victim's `PairEnd`; the attacker stays in its kill move (`IsInKillMove`, its clip running)
  until its own `KillMoveEnd`: 1820 against 3112 ms after the swing for `pa_KillMove1HMWolfB` (2026-11-10). A sync
  point restored inside a synchronized clip starts the clip over, so the owner gives none until it has left the kill
  move.
- A copy in a pair takes no plain action of its owner.

## Engine facts

- **A synchronized clip's scene (read 2026-11-11).** `BSSynchronizedClipGenerator::Update` (63050) asks its scene
  (`+0x70`) each update: slot 4 (`+0x20`) "every actor at its mark" into `+0x12C`, slot 3 (`+0x18`) "all in scene" into
  `+0x12B`; the inner clip updates only while `+0x12C` is set. `Activate` (63048) gives a generator with no scene a
  `hkbDefaultSynchronizedScene` (vtable `0x141a02da0`), whose two answers are always yes: a clip outside a pair's
  instance runs at once. These answers are a copy's pick on the graph input stream (graph-input-stream.md).
- **The kill move flag comes from the action, not the graph.** 39004 (the action's effects beside the graph), for an
  event starting "pa_Kill" (strnicmp 7) with an actor target: attack state 1, then `EnterKillMove` (38613) on the actor
  (no killer) and on the target (killer: the actor). 38613: a deferred kill, the flag (`Actor+0x204` 0x4000), the
  killer's handle.

- **32803 (the pair's start).** If either actor is already in an instance, it does not start one: when both are in the
  same instance it returns true, as if this were that pair. Replaying a second pair there plays a second clip into the
  first, which ends both clips.
- **What a pair's instance gives a real actor that a lone clip does not (read 2026-12-09).** A half plays alone
  outside an instance (the default scene, above): two copies take a pair that way. In an instance:
  - `StartPair` (32803) lays both out at their marks (32792), calls `Actor::EnterPairedSim` (32847) on each
    (`Actor+0x204` 0x800000, the controller's `+0x218` 0x20000, bit 0x8000 on a layer-0x1E collision filter), binds
    both generators to the instance's scene (32783), then plays the target's half (41557).
  - An action's state check (39002) refuses every other action for an actor that is in an instance with its graph's
    synced bool set: its own AI or input cannot break the pair. A lone clip has no such guard.
  - The player's lockout is keyed on `IsInInstance`, not on the clip or the kill move flag: controls
    (`PlayerControls::ProcessEvent`, 42367), menus (52714, 52719), saving (`BGSSaveLoadManager::Save_Impl`), fast travel
    (40444), the kill camera (`VATS::UpdateKillCam`), `PlayerCharacter::Update`.
  - So on the game that owns one of the two actors the pair is a real instance, started by one call. That is the one
    case a copy leaves its stream for; it needs no general action replay.
- **32782** refuses an actor in ragdoll, knocked down, or a player under VATS slowdown, and one whose graph has no such
  synchronized clip.
- **32792** sweeps each supporting actor to its mark (`bhkCharacterController::TryMoveTo` 78260, a linear cast) and
  refuses the pair if one is blocked. Each game judges this on its own positions. A refused pair falls to the next idle.
- **38614** (`KillMoveEndHandler` 42871 calls it) clears the kill move flag (`flags2` 0x4000). If the actor has a recorded
  killer it queues the kill too. Nothing else clears the flag soon: without the `KillMoveEnd` event it stayed set for 10 s.
- **`2_` triggers** on a paired clip go to the partner's graph.
- **Why a copy never dies by its clip (read 2026-11-19, for piece 4b).** Every copy holds a *scripted* deferred kill
  (`UpdateCopyAI` each frame). `KillImpl` (37896) checks a deferred kill first and only counts the kill
  (`Actor::DeferKill` 38617, MiddleHigh `+0x2F8` += 1). `KillActorHandler` (42838) ends only a non-scripted one:
  `ActorProcess::EndDeferredKill` (40036) acts only when its argument matches the scripted flag (`+0x332`). Ending a
  scripted one later (`EndDeferredKill(true)`) queues the counted kill credited to `g_thePlayer`, so a game that ends it
  must kill with the real killer right after. A killer with `+0xE8` 0x4000000 is credited to `g_thePlayer` too
  (37896, inferred: the player's team; not read further).

## Names given in IDA (1.7.104)

`BGSSynchronizedAnimationManager::StartPair` 32803, `::EndPairsOf` 32809, `::IsInInstance`, `::GetParticipants`,
`g_BGSSynchronizedAnimationManager` 401100; `BGSSynchronizedAnimationInstance::AddParticipant` 32782, `::LayoutParticipants` 32792,
`::AllAtMark` 32794, `::Activate` 32796, `::Deactivate` 32797 (ends the instance once any half deactivates),
`::BindGenerators` 32783, `::HasParticipant` 32784; `BSSynchronizedClipGenerator::Update` 63050, `::Activate` 63048,
`::RemapClipEvents` 63060 (`2_` events to the partner), `::GetClipRootTransform` 63058;
`BSRagdollContactListenerModifier::contactPointCallback` 63092, `::Modify` 63091, `::AddListeners` 63093, `::Activate` 63088,
`::Deactivate` 63089;
`Character::EndKillMove` 38614. Each has a comment in the database. Added 2026-12-09: `ActorMayPerformAction_39002`,
`BGSSynchronizedAnimationManager::PrintInstances` 32807, `OpenPauseMenuIfAllowed_52714`, `CanOpenPauseMenu_52719`; comments on 42367 and 40444. Added 2026-11-28: `Actor::EnterPairedSim` 32847,
`bhkBlendCollisionObject::SetMotionType` 78912, `::UpdateBoneFromBody` 78910, `BShkbAnimationGraph::WritePoseToBoneNodes`. Added 2026-11-22: `ActorProcess::IsKillQueued` 40011,
`ActorProcess::SetKillQueued` 40012, `Actor::DeferKill` 38617, `Character::PlayRagdollInstant` 37186,
`IAnimationGraphManagerHolder::HasRagdoll` 38085, `::SetRagdollMotionType` 38084, and their visitors.

## The clip's own timing

`KillActor` comes from the victim's clip (`1hm_behavior.hkx`). Read with the behaviour files' `hkbClipTriggerArray`
(`hkbClipGenerator` 0x50, `hkbClipTrigger` 0x20 long: time 0, event id 8):

- `Paired_2HMKillMoveSlash` 0.339 s, `Paired_1HMKillMoveShortC` 0.372 s, `Paired_1HMKillMove_Short_A` 0.933 s,
  `Paired_1HMKillMoveDecapBleedOut` 0.967 s
- most others 1.2 to 3.1 s (`BackStab` 2.26 s, `GrappleStab` 3.07 s)

So `2HMSlash` dropping its victim at about 0.46 s from the action is the clip (the pair starts about 0.12 s in). A kill cam
can slow the clock, so wall times can run longer than the clip's. An early death on a long clip is a bug: see below.

## What broke kill moves

Four faults, all from each game running its half of one pair. The first three are fixed by `ReplayState` rules, used by
`CopyAnimation` and the fake's replay; the fourth by the hook on 78260.

**1. The pair's other half came back.** The victim's game sends its half as an action, and the attacker's game replayed it
on a copy already in that pair: by 32803 a second pair on two paired actors looks accepted and its graph event still goes out.
`SettlePairedReplay` now skips it. Earlier this was blamed for victims dying early; that was wrong (next section).

**2. A copy's owner moved as the pair began.** The owner's `moveStart`, sent before its game heard of the pair, took the
copy out of the clip. `PairEnd` came at 0.28 s, the blow never landed, and with no `KillMoveEnd` both actors stayed flagged
for 10 s. `HeldByPair` keeps a copy in a pair from taking a plain action, checked where the action plays
(`PlayReplayedAction`): one staged before the pair began gets there too.

**3. Two players on each other.** Each started a pair on its own game, then each game replayed the other's onto the same
two actors. By 32803 that is "the same pair": both clips ended and a player dropped with a plain death. Now the host's first hold wins (`HostPairs`; until 2026-11-20 both games compared the two swings' ticks): the loser's
hold is refused and its game yields, then plays the winner's pair as its victim (`SettlePairedReplay`).

Yielding has to stop a playing pair, which took four things, each measured:

- Clearing the flags (38614) is not enough: the clips run on and the first blow lands as a plain hit (PR #15 found this).
- `EndPairsOf` 32809 ends the instance, as the engine does when graphs change (`Actor::EndPairs`). `Deactivate` sends each
  half `PairEnd`, and `PairedStop` only if that went unanswered. The victim's state leaves on `PairEnd`; the attacker's
  `KillMoveState` only on `pairedStop`, so that is sent too.
- Entry transitions to `pa_KillMoveI` and `pa_KillMoveD` carry flags 0xd04: `FLAG_UNINTERRUPTIBLE_WHILE_PLAYING`. A
  `pairedStop` during that blend is dropped, so it is sent again for up to 30 updates while that clip plays
  (`ResendPairStop`), and the winner's pair waits for the local player's clip to leave. There is no engine event for a blend ending.
- The loser's own clip can still land its blow (`ShortD` at 0.34 s). Its game drops that blow at the source (`CancelledBlow`,
  `HookDamageActor`) until its player starts a new attack (`StartsAttack`).
  Where that blow comes from (read 2026-12-07, combat-damage.md, Q3): the clip's `HitFrame` -> `HitFrameHandler` 42828 ->
  `SpendAttackStaminaAndHit` 38603 -> `DealDamage` 38627, so it can be dropped there; the event names no clip, and
  the only state left on the attacker after the yield that marks it is the graph's `bIsSynced` (not yet measured).
- The loser's own kill cam ends at the yield (`VATS::End`, `SetMode` 44282). Left running, its end at 1.24 s cut the winner's
  `KillMoveI` clip short, 2 of 2 rounds, and nobody died. Why only that clip was not settled: the graph path was not reversed.

**4. The victim's game refused the pair.** 32792's sweep runs on each game's own positions, so it could fail on the victim's
after passing on the attacker's: the attacker's kill move ran 5 s alone and the victim fell to the plain forwarded blow at
1.4 s. 4 of 10 rounds in one layout (victim facing east, attacker to its south-west). Now a replayed pair passes the sweep
(`Pairs::SweepClear`, on 78260): the attacker's game judged it. Same layout: 4 sweeps blocked, 0 refused, 10 of 10 halves
played. An early counter read 0 here only because those rounds never used this layout.

The swept actor is the clip's supporting one, which can be the attacker: `pa_KillMoveBearA` and `pa_KillMove2HWSprigganA`
slide the attacker about 165 units around the victim. While a replay passed only at the victim's own place, the host refused
2 of 52 pairs a guest had started and showed neither half (2026-12-28, `kill-moves-every`). Since then both have played
alike in every round. A pair the starter's own game has no room for becomes a plain swing in every game, as without the mod.

## Early deaths: the victim touched a wall

A victim dying 0.4 to 1.4 s into a 2.4 s backstab is not its clip. Only two things send `KillActor`: the paired clips'
`2_KillActor` triggers and one node, `VictimState_RagdollListener` in `1hm_behavior.hkx` (a
`BSRagdollContactListenerModifier`: event 0x4A, ragdoll bones 0, 3, 6, 9). While the victim state is active its keyframed
ragdoll reports contacts (collidable quality 9), and 63092 fires on any penetrating contact with a body it does not watch.
The victim dies on the spot, crediting its partner (`KillActorHandler` 42838).

Measured with a contact hook: the guest's player touched static `402152B` 15 ms before its `KillActor` at 0.71 s, with
the clip at its normal time. A later death at 0.36 s had the same signature: `KillActor` alone, no `PairEnd`, the clip near
0.24 s against its trigger at 2.26 s, the victim beside that wall. Rare: 1 in 40 or so rounds on this stage.

Vanilla checks room for the supporting actor only. Across games the attacker's game judges the pair on its positions, and
the clip then carries the victim from wherever its own game has it. So with a copy in the pair the contact kill is held
back (`ContactKills`, `HookContactPoint`) and the clip's own `KillActor` kills it. Pairs of two actors of one game stay vanilla.
A real NPC standing at that wall got no kill move at all (10 of 10 normal swings): the room check refused the pair first.

## A copy's death at the end of its clip

The copy of a victim fired its clip's `PairEnd` and `KillActor` like its owner, but does not die from them (scripted deferred
kill): it waits for its owner's death action, about 115 ms later. Traced on `kill-move-kills-guest`:

1. `PairEnd` took its graph out of the victim state toward `1HM_PickIdle`: it blended to standing, pelvis rising, a body 10 units off.
2. The death action started its ragdoll from there: its reference jumped 51 units.
3. The next frame's owner data pulled every body back, up to 65 units: the flickers, on the copy only.

Now it holds that pose: `KillActorHandler` 42838 starts the hold, `HookUpdateAnimationGraphs` gives its graph no update until
the death action (or 1.5 s, `cPoseHoldMs`). Nothing drives a ragdoll with no graph update, and limbs free-fell 45 units in the
hold, so its bodies' velocities are zeroed each update (`HoldCopyRagdollStill`). Before: 0 of 3, up to 81-unit flickers.
After: 6 of 6, 0 flickers, no bone over 25 units off. Its first frames were then steered body by body unless 16+ units
off (`PlaceDistance`, replaced 2026-11-23: next section). This also explains the note in `progress.md` about a wolf's copy holding its pose after its blow:
that hold is now deliberate.

Its ragdoll is its own through the clip (2026-11-18): the victim state's `AddRagdollToWorld` puts it in the world on
the copy before its owner's stream does, and mirroring the owner's body layer had taken it out again until the death
(`docs/re/systems/physics.md`, "A kill move's victim copy keeps its ragdoll").

## A copy's ragdoll starts whole (2026-11-23)

The host's battleaxe kill moves seen on the guest (10 falls): up to 32 flickers, 4 to 23 units of pelvis jump (the host's
own screen 0.4 to 4.6). The log showed the first frames split the ragdoll: limbs 16+ units off were placed (`PlaceDistance`),
the rest steered, and (inferred: the trace shows the mixed placements and a burst in the same falls) the joints between
them threw the bodies about. That showed in 3 of 6 falls, all HeadButts, each at
its burst.

`RagdollStart` (`Code/sync/physics/RagdollStart.h`) plans the whole ragdoll at once: each body's gap at its first frame is
blended out over 0.2 s, and one body 64+ units off (`BodyTolerances::kPlaceFar`) puts them all on their frames. After: 0
flickers in 9 of 9 falls, and in 16 more on the authority scheme's base. Tests: GameTests and UnitTests `[ragdoll-start]`.

Not fixed by it: the host's HeadButts on the guest still jump about 18 units (4 of 5, 2026-11-23). The trace: every body of
the copy's ragdoll drops about 22 units in one frame at its death (the host's rises), while its frame is 100 ms behind;
`RagdollStart` then takes that as its gap and blends it out. Nothing of ours logged a placement there, and `KillImpl` 37896's
ragdoll part sets no body's position (`SetRagdollMotionType`: 63627 skips the ragdoll's own bodies; vfunc 12, 63631, sets its
constraints' motors). A probe around 58291 (duo, 2 HeadButt-free rounds of 5 with a death jump) showed the move inside
the engine's own `hkbRagdollDriver::driveToPose` on the copy's first update after its death: body 0 moved 10 and 9.6 units
in that one call, our steer after it nothing. Its callees read so far set no position (IDA comments at 58291); whether its
keyframed-to-dynamic `setMotionType` puts a body back to its swept transform's start is not read yet.
Left as it is (the user, 2026-11-23): watched in play, the kill moves look right; the death's drop is the engine's.

## `client-kill-move` timing

Misses were 2 in about 10 runs (blow 1737 ms against 2143, start lag 611 ms against 600). The blow miss fits an early contact
`KillActor` on one game, which the contact rule removed, but it was not traced. Since that rule: 11 of 11 `client-kill-move` runs within limits,
blows about 40 ms apart, lag about 160 ms. The lag miss by 11 ms was during a loaded batch and is unexplained.

## Attacker's own refusals

The sweep still judges the attacker's own pair, as in vanilla: with no room at the mark, the engine tries another idle and
then swings normally. Measured: 3 of 13 sweeps failed in the layout above, 2 of 12 rounds ended in a normal swing. Likely the
missed kill moves of S8. Sneak kill moves were refused only because the test's mark sat in a wall: with room behind the
victim, `KillMoveSneakBackA` played 4 of 4.

At 80 degrees off a back stab is still the pick but is refused (measured 2026-12-17, `friendly-fire-guest-lands-once`
and a probe, guest at (-168, 2003) facing 13.5 in QASmoke): `KillMoveBackSideRoot00` has no angle condition (only the
front root has `GetRelativeAngle` 90..270), and the instance ends in the frame it began, for the swing and again for the
power attack. With the victim turned to face away from the same attacker spot the pair started. The clip and spot
were the same, so not a missing root: the sweep in 32792 (inferred; the sweep's answer was not read). The harness's
`place` had put the attacker there: it steps 20 degrees from a blocked bearing.

By weapon, on a player: sword, dagger, greatsword and battleaxe pair; unarmed plays `pa_KillMoveH2HSuplex` 3 of 3; a mace from
the front plays `ShortA` and `ShortC`. A mace or war axe from behind picks `pa_KillingBlow`, which the engine refuses, and
swings normally (6 of 6). A real NPC gets the normal swing too (mace, 4 of 4, where a sword paired 7 of 7), so this does not
come from copies. Bows were not tried.

Not settled: whether a copy's capsule blocks a sweep a real NPC's would not. A real NPC in open floor paired 7 of 7, but the
same-spot control never started a kill move, so it says nothing.

## A partner whose graph stops

Read in IDA and measured on the duo, 2026-11-18 (`frozen-wolf-kill-move`). A guest's kill move on a host NPC whose AI is
off (`kProcessMe` clear: `Actor::EnableAI(false)` 37504, a quest script's `EnableAI`, the harness's `freeze`) stuck: the
NPC stayed in its kill move and refused every forwarded hit after it (`IsHeldByKillMove`) for over 50 s.

```
guest: its copy of the NPC (processed, copies are) takes the victim's half: pair starts, sent
host:  the guest's copy replays pa_KillMove... with the host's own NPC as partner (ForceAction)
       StartPair 32803: the victim's half, an unforced action (Func5 41557), taken
       39004 with started: EnterKillMove 38613 on both (flag +0x204 0x4000, a deferred kill)
       the NPC's graph never updates (kProcessMe gates the graph job, 41466) -> no KillMoveEnd 38614 -> flag stays
```

- Read: `PerformAction` 38949 tests the graph holder (32877) first, forced or not; action flag 2 (`ForceAction`) then
  skips the selection checks, 39002 (`coop_ActionSelectionChecks`: ragdoll, already in an instance, per-action state)
  and `coop_ActionAttackStaminaCheck` 39003. None of them reads a partner, and the victim's half is a new unforced action either
  way, so forcing is not what let the pair start.
- Read: 39004 sets attack state and the `pa_Kill` kill move flags only for a started action (its third argument); its
  graph-variable writes run either way.
- Measured: the host's own pick on a frozen wolf was refused (the wolf's half `KillMove1HMWolfB` first, then the player's
  `pa_KillMove1HMWolfB`; the player swung normally), while the replayed pair on another frozen wolf was taken. What
  refused the wolf's half in the first case is not read.
- Measured: an unfrozen wolf under the same blow: the pair ran and the wolf died.
- So the fix rests on the part read: a pair whose partner's graph does not run can never reach `KillMoveEnd`. The host
  refuses the hold on an NPC without `kProcessMe` (`HostGame::CanPair`, `kCannotPair`; until 2026-11-20 the host's game
  skipped the replay, `PartnerAnimates`): no game plays the pair on it, and the guest swings plainly.

## The `host-kill-move` timeout

The scenario, not a kill move: the wolf is unrestrained and fighting, and in the captured failure it stood 113 units away and
about 60 degrees off the player's facing, so each swing missed. The scenario now waits for `kill_move_check`, as
`client-kill-move` does.

## Open

- **`ai_state.head_track`.** `host-kill-move`, `client-kill-move`, `spectator-watches-kill-move` and sometimes
  `kill-moves-cross` stop at the end comparison on a copy looking at a player: `bugs.md`, "Headtracking left over", deferred
  past v1.
- **A dead copy's bodies never sleep:** `docs/bugs.md`, "A dead copy's ragdoll never sleeps".
