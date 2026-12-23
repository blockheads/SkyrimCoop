# Combat targets: how an NPC picks and keeps one

Read in IDA on 1.7.104 and measured on the duo, 2026-11-04 and 11-05 (the "host died, NPCs half-stop" bug, `docs/bugs.md`).

## Selection

```
CombatTargetSelectorStandard::SelectTarget (47191, vfunc 6)
  cached target still good? (CombatGroup__IsTargetStillValid, 0x14081CCE0, no Address Library name)
    actor exists, not deleted or disabled, not dead (vfunc 0x99), in the group's targets (CombatGroup__HasTarget 0x140818C50)
  no, or the re-pick timer ran out:
    pick (47195) -> cached handle, timer reset
```

- Read in IDA (47191, 47195, 2026-11-04/05): a dead cached target fails the check, so the selector re-picks at once, not at the timer.
- **47195** walks the combat group's targets (`CombatTarget`, 0xA8 each). One counts if `detectLevel > 0`,
  `stealthPoints <= 0` and not `LOST`, or if it is the current target and `KNOWN`.
- It scores distance, recent hits and attackers. A dead target only loses points there, it is not excluded, and with a
  single target no score is computed at all.
- If nothing counts, it falls back to the group's other targets, by how long since each was seen.
- **Validity (47196)** tests only the encounter zone and the child flag. Nothing on this path tests for a
  `PlayerCharacter`, so the guest's copy, a plain `Character`, is an ordinary candidate.

## Measured with the host dead (duo, one bandit)

- The target moves to the guest's copy, the dead host leaves the group's targets, and the NPC chases and hits.
- This held in QASmoke, and outdoors with the corpse about 9,500 units away (an attack about every 6 s, staggers on the
  guest). The NPCs stayed at `process_level` 0 there, so distance from the host's body did not lower it at that range.

## Nobody qualifies: Skyrim's pick stands

Measured in the Sleeping Giant Inn (2026-12-18, `host-dies-guest-still-fought`, two runs): Orgnar had lost both players in
plain sight (`LOST`, not `KNOWN`, detection 1 or -1, stealth points 98 to 99). With the host alive our rule kept him, the current
target. At the first pick after his death (29 and 81 ms later) 47195 fell back to the guest's copy, 91 and 111 units away.
Our rule found no player that counts and wrote nobody over it, so he stopped fighting.

`ChooseTarget` now takes Skyrim's pick and keeps it when no player counts, unless that player is invisible or sneaking
undetected.

With it he goes on with the guest for the scenario's 12 s (5 of 5 runs). Delphine joins him 0.4 and 1.9 s after the host's
death (two recorded runs) and still fought the guest 60 s later, after Orgnar's own fight was ended.

### The pick can be the player who just died (2026-12-22)

Read in the 1.7.104 executable (disassembly):

```
the host dies, still listed by the NPC's group
next Actor::UpdateCombat (38565):
  47191: the cached target is dead -> pick (47195)
    nobody counts -> the group's targets sorted by time since seen; the first that resolves and is
    allowed (zone, child) wins. This path has no test for dead: the host can win.
  ShouldStop (33234): stops on a target handle that resolves to nothing. A dead target still resolves.
next CombatGroup__Update (44703): RemoveStaleTargets (44803) drops the dead (IsTargetStale 0x140821560)
next pick: the guest
```

So Skyrim alone holds the dead target for a moment and fights on. We did not: the dead are no candidates, and with an unhurt
guest `LOST` and undetected `ChooseTarget` answered nobody. `Fighting::Select` wrote a null target, `ShouldStop` queued
`StopCombat` (38566, target +0x104 := 0) and the fight was over before the group had dropped the host. `ChooseTarget` now
leaves a pick that is no candidate alone. A hidden pick still gives nobody.

What it took: Skyrim's pick is the dead host, and the guest neither detected nor in the memory of a recent hit. A guest who
had hit the NPC within 30 s was chosen in plain sight, so the scenario strikes nobody.

This fits the failing `host-dies-guest-still-fought` (nobody had struck, both `LOST`, and the host was coming back 10.1 s
after its death, so the fight had ended with it). That run holds no reading of the pick itself, so the link is inferred.
A lost target's own timeouts (`fCombatDetectionLostRemoveTime`, 30 s) are too long to be the cause.

## A copy past the host's loaded cells

Outdoors, a guest walking on past the host's loaded cells (about 10,700 units from a dead host's body): the copy leaves
what the host's player sees nearby, its `CombatTarget` reads detection -1000, then `LOST` with `combat_state` 2 (search),
and the NPCs walk about searching. The respawn came late, after at least 60 s and within the next 30 s, once the
watching player had lost its spectate target. What ended the wait was not measured.

This is not the 2026-11-04 playtest's case: that fight was in an interior.

## Closing on a target

The combat tree runs in threads of named nodes; the harness's `combat_targets` prints them (`behavior`). Close movement:

```
Root - CloseMovement > Close Movement Context > Movement Selector
  Out of Range Movement Selector > Advance | Surround | ...      closes in
  Out of Position Movement Selector > Reposition | ...
  In Range Movement Selector > Close Movement Idle | Fallback/Circle
```

`CombatBehaviorContextCloseMovement::CheckOutOfRange` (0x140882350) picks the branch:

```
R = CombatInventory+0x19C (own extents + equipment range) + margin (50643)
out of range = (no target location, or real distance >= R, or outside its arc)
               and predicted distance at 0.5 s (47321, read) > R
```

- **Predicted place** (read in IDA: `Actor::GetPredictedPosition`, our name, 47309): the path follower's answer if it gives one, else
  position + velocity x t. At t <= 0 the real position.
- **The path follower's answer** (`IMovementQueryPathFollowing`, 90724, slot 9, through the controller at +0x150): only
  while its state (+240 from that interface) is 1-8 or 13 and it holds a path with points; then a place along that path.
- **Margin** (read in IDA: `CombatUtilities__GetCloseRangeMargin`, 50643): from the combat style (defensive minus offensive); dropped when the target's reach (`CombatUtilities__GetActorReach` 47336, read) is
  far from the fighter's own, or 10 s after `CombatState+0x28`, the last attack on it (`Actor::DoDamage`, the attacked
  handler). Measured 0 for Delphine and Orgnar, also 1.6 s after a hit.

Measured: R is 174 for Orgnar, 121 for Delphine with a blade, and they stop inside it (vanilla's Delphine stopped about
105 from a real player). Stopping at 150 units is correct: read the tree and R, not the distance. NPCs also pause in
`Close Movement Idle` for some seconds in a normal chase. With a ranged weapon the tree is `Ranged Movement`, and
Delphine's R read 4,123: standing 970 units off and shooting is the engine's fight, not the half-stop.

## A copy's combat (2026-11-25)

Supersedes the refusal below: a copy holds a **real** controller and group, filled from its owner's fight, and nothing
on its own game decides for it (the copy pattern: state mirrored, deciders off, as for packages). Read in IDA 1.7.104
and measured on the duo (spike, 2026-11-25).

```
owner's game                                  copy's game: CopyCombatGroups::Hold (SetCopyCombat)
AI state: Combat, CombatTarget,               fights, no controller:
  CombatGroup (player session << 32 | id),      owner's group here? JoinCombatGroup (46874) : StartCombatGroup (46873)
  GroupTargets (session actors)                 the controller stored on the actor, as StartCombat does (0x1406C9755)
CombatGroup__Update (44703) hooked:           group targets := the owner's (AddTarget 44704, RemoveTarget 44705)
  targets changed -> members' state sent      controller target := the owner's (SetTarget 33235)
                                              group searchState := set while the owner searches (GetCombatState 2)
                                              fight over: StopCombat (38566)
```

The deciders, each read and gated for copies:

- `Actor::UpdateCombat` (38565, per member from `CombatUpdateJob` 46902): `CombatController__UpdateTarget`
  (0x1405617A0, picks and sets the target), `CombatController__ShouldStop` (0x140561330, queues `StopCombat`), the
  combat head-track slot, and the only route to `CombatBehaviorController::Update` (through 0x1405609E0 /
  0x140560820). Skipped for a copy. The tree is built once by `CombatController__StartBehaviorTree` (0x140563850) and
  never stepped: measured, no equip attempt or path from a fighting copy.
- Its tail, `Actor::UpdateCombatSearchState` (37273), is bookkeeping and still runs for a copy (read): `+0x104` := the
  controller's target, boolBits (`+0xE8`) `kSearchingInCombat` := the group searching (0x140561310). Measured
  (duo, 2026-11-25, `kill-moves-by-weapon`, fresh boots, builds checked by hash): with the tail 56 kill moves of 56
  swings, without it 42 of 42, dev 42 of 42 (four boots planned each; one of the latter two's refused at the baseline by a
  false alarm in a check since removed); so kill moves do not need it. Earlier that day none played in some boots and
  all in others on one build; not seen since, not explained.
- `CombatGroup__Update` (44703, on the combat job through 46869): detection of the targets, and
  `CombatGroup__RemoveStaleTargets` (44803) drops a target LOST past its timeouts on this game's detection. Not run
  for a group whose members are all copies (`HeldByOwners`): its targets stay its owners'.
- `CombatManager__StartCombatGroup` (46873) / `__JoinCombatGroup` (46874): refused for a copy unless `Hold` calls
  them. Measured: with only `StartCombat` refused, a player's copy got a controller another way. The route was not
  traced. It is not 46878, as once noted here: that one only serves a spectator (39753, below).
- `Actor::StartCombat` (38561) stays refused for a copy: it also ends packages, equips and leaves the scene.
- `CanAttackActor` (37532) reads the actor's cached knowledge (`ShouldAttack` 37534), which a copy (no AI) lacks:
  measured, 46873 refused every copy. Inside `Hold` it answers yes; the owner's fight decided it.

Rules from the PR #130 review (read in IDA 1.7.104):

- **The engine's lock.** `StartCombat` holds a spinlock (403935, cmpxchg 0 -> 1 at 0x1406C9505, released at 0x1406C9808)
  around 46873/46874 and storing the controller. `Hold` takes it the same way. A copy group is found through a member
  copy's controller, never the manager's array: the combat job grows that without its +0x18 lock (46899 -> 0x140854A60),
  and a group's id is the slot it took, reused.
- **Membership follows the owner's group, not its combat state.** 41240 lists a member out of combat too. A copy stays
  in its owner's group while it has one; its controller's `inactive` byte (+0x43, what `IsInCombat` 38562 reads)
  mirrors the owner's state 0.
- **Ownership changes.** A copy whose controller holds another key (a fight it had while this game's, a key change) is
  stopped and rejoins its owner's group. A member taken for a kill move (`KillHeld`) still counts as its owners', so
  44703 does not prune the rest of the group meanwhile.
- **38565's guard.** CommonLib's `void UpdateCombat()`; for a form flagged 0x200000 it returns before its 37273 tail
  (0x1406C990F), and so does a copy's.

### A player's copy (read in IDA 1.7.104, 2026-11-29)

A player's copy holds its player's own group (`PlayerCharacter::combatGroup`, +0x9E0 on 1.7.104, the enemies 41261
adds): the player has no controller, so its copy reads in combat as its player does (the regen rate, conditions).

The player's flag and its own group are not the same thing:

```
CombatManager__UpdateGroups (46869, combat job): each group's 44703, then
PlayerCharacter::UpdateInCombat (41238)
  own group (+0x9E0) with no targets -> CombatGroup__RemoveMember (44712), +0x9E0 := null
  CountGroupsTargetingPlayer (41261), per group with the player among its targets (44706):
    count += its members                          -> the flag
    group not searching (+0xD8 0), member in combat (38562) with +0x104 = the player:
      attacked lately and 47337 yes                    -> a recent attacker (low dword)
      the player detects it (RequestDetectionLevel 37764 > 0) -> AddTarget (44704) to the own group (made by 46899)
  flag (+0xBEB 0x20, read by 41024) := count > 0 or own group has targets
  cleared: a health (av 24) regen delay (39536)
```

So a player is in combat with no group of its own when an enemy's group lists it but the enemy fights someone else
(a bystander to a fight with the other player), searches, or is not detected. `Actor::IsInCombat` (38562) on its copy
asks a controller, so the copy read out of combat (measured, `bystander-player-copy-in-combat` (now `copy-regen-rate-in-combat`): in_combat false,
regen 5.0 against 1.75). Our 41238 hook walks the groups as 41261 does, on the combat job, under StartCombat's lock (403935;
`CopyCombatGroups::Hold` grows the array through 46873 -> 46899 and writes the copies' keys under it), and keeps the members of the groups targeting the player; with no own group the player's state
sends them as its group under id `0xFFFFFFFF` (`CopyCombat::PlayerGroup`; ids are slots), so its copy holds a
controller in a group targeting them. A change of that set raises the player's AI state, as the flag's change does.

A group whose member is a copy holding another player's foes is left out: its targets are that player's attackers,
and counting it held both players in combat through each other once a guest had hit the host's player (GameTests
"A standing guest's combat holds a downed host"; 41261 still counts it for the flag, which ends a few updates after
the real fight). A disabled fighter stops counting (measured on the duo 2026-11-29: the player out of combat within
10 s of the wolf's `disable`, 19801); the fake follows that.

`ShouldAttack` (37534) in mode `0xFF` has one term for a target that is not the player: the target's group targets this
actor (`IsCombatTarget(target, actor)` 38571, at 0x14068C480) and the target is not fleeing (37577, 0x14068C48C) ->
attack unless ally or friend. The player's own group never counts there. Its copy holds that group, so an NPC whose copy on the guest's game
fought the guest went on attacking the guest's copy after a fine: the NPC's reaction neutral, its group's target
dropped (41340), yet ShouldAttack true through the copy's group, which targeted it because the guest's copy of that NPC
still did. Measured 2026-11-29 (`guest-crime-flags`, readout `reaction`, after the paid fighters left the party rule):
`should_attack` true at reaction 0, not angry, no enemy faction, and `combat_target` (the NPC's own group, the forward
direction) true. The reverse direction, the copy's group targeting the NPC, is inferred from that and from the scenario
passing once the term was skipped; the readout's `targets_me` reads it directly. `HookShouldAttack` asks with a player's copy as target in mode 0 (`CopyCombat::ShouldAttackMode`): the same
aggression and reaction test without that term or the knowledge cache.

Copies of one owner group share one group (the key), so readers counting members see the owner's numbers.

Kept: the stealth eye's hooks (41408, 46877, stealth.md) answer the host's detection of a guest, which a guest's
own game does not compute; they never stood in for a missing controller.

What reads the real state now, with no hook of ours: `IsInCombat` (38562) and `GetCombatState` (38556) for every
caller, the player's in-combat flag (41238 through 41261), the compass (41240, compass.md), the regen rate (38460),
the swing target (`+0x104`, actor-state.md), Papyrus, conditions and plugins (PapyrusExtender, Acheron read groups).

### Foes left behind, and a warp (read in IDA 1.7.104, 2026-12-05)

`copy-in-combat-foe-left-behind`: a wolf fights the host's player, the party goes into the inn. The host's player
stays in combat a while (its own group still lists the wolf, 41238), its copy on the guest read out of combat. Two
causes, each enough (read in IDA, the stop's caller measured with a probe):

```
the party travel moves the copy: MoveActorTo -> MoveTo_Impl (56626)
  -> Actor::WarpTo (37313) with resetAI = 1 (always, 0x140A5D514)
     -> queue task 43 (36960) -> BSTaskPool_HandleTask: StopCombat (vfunc 0xE5, 38566)
  the copy's controller is freed when the task pool runs it (measured: 31 ms after the move, about a frame; the
  frame itself inferred); its owner's state did not change, so nothing put it back
Hold again with no foe here: CopyCombat::Next said kNone, so no group
  (CombatManager__StartCombatGroup 46873, no controller: CanAttackActor 37532 on the target first, which reads it
   and may fault on null; only then 46899, AddMember, the controller, AddTarget 44704)
```

So `HookStopCombat` posts `CopyCombatStoppedEvent` when the engine (not `Hold`) stops a copy's held fight;
`AiStateService` puts its owner's record on it again (`CopyRecords::ApplyAgain`). And a copy whose owner is in combat
with none of this game's actors holds a group with no target (`CopyCombat::Step::kStartEmpty`: 46899 for the group,
then 46874), as the player's own group does until 41238 removes it. `GarbageCollector::Add` (36459) stops a collected
copy's fight too; `SetCopyCombat` holds none for a copy out of its cell. GameTests "A player's copy stays in combat
with its player whose foes are left behind" (the fake's `MoveActorTo` stops a copy's fight and posts it).

## A copy's own combat: closed (2026-11-05, superseded 2026-11-25)

An attack on an actor runs `ActorProcess::unk_Assault_39359` then `AIProcess__StartAssault` (0x14072EB90), which calls
`Actor::StartCombat(victim, attacker)` (38561). 38561 refuses the real player at its top and nothing else, so a copy took a
real controller and group, and `CombatUpdateJob` (46902) ran its tree: the copy contract's "never given to a copy" had nothing
enforcing it.

- Measured (duo, 2026-11-05, probe on 38561): `StartCombat on copy ... from 14072EE52`, then `combat_targets` on the copy
  reads `Root - Combat`, `controller_target` Orgnar, its own candidates, `Equip weapon`, `Advance`, `Reposition`.
- That tree's `Equip weapon` is the "Copy ... equip 12EB6: the engine's, refused" line, about once a second. The 2026-11-04
  playtest's host log has it from 00:07:54 to 00:11:08, the whole wait, so its copy ran this tree all through.
- `CombatPath__StopMovingOwner` (0x1408D91D0, from 0x14085ED10, a `CombatPathT` dtor) ran `Actor::StopMoving` (37817) on the
  copy: its tree starts paths on its movement controller. A copy's `ApplyMovement` (37356) is cut, so it never walks them.
- `HookStartCombat` (`CopyAiState.cpp`, rule `CopyCombat::MayStart`) refuses copies. With it `combat_targets` on the copy
  reads no tree and no controller, and the equip line stops. Measured: a hit, the host's death and the chase still work.
  `AIProcess__StartAssault` still runs on the copy before that call (a combat package, `EndInterruptPackage`,
  `ClearMovementStopped`): read, not measured to matter; the copy's package reads `3EAB9` after a hit.

## The half-stop (2026-11-04 report): what is known

**Not proved closed, but not a copy's.** Measured on the duo, 2026-11-05, Sleeping Giant Inn, melee NPC Orgnar (R 174):

| Case | Result |
|---|---|
| host dead, target | `controller_target` becomes the copy (report suspects 1 and 3: out) |
| guest walks back by key, copy with its own tree | closes within 300, 5 of 5 |
| same, the refusal on | closes within 300, 5 of 5 |
| guest at (-127, 374), either build | `Advance` / `Circle Distant`, gap stuck at 350-470 |
| same spot, **the real host player** as target | the same, gap 389 for 20 s |
| scenario `host-dies-guest-still-fought` with the chase check, fix / control | 2 of 3 each; the failing fix run: combat over (state 0) during the walk back |

The failures come from detection. `combat_targets` now reads, per candidate, `Actor::RequestDetectionLevel` (37764),
`Actor::GetLightLevel` (37775) and the process light (39509; written by `ActorProcess__SetLightLevel` 0x1406FF490 from
0x140726250 in `ProcessActorAnimSG`'s per-actor update, not `UpdateAI`, so a copy gets it). With Orgnar fighting both
players at once, 80 units apart: light 31 (copy) and 33 (host), detection -7 and -7, then 33 and -10 as he turns: the copy
is seen as the player is. In one boot he started a fight 41 units from the copy at detection -5, `LOST`, `combat_state` 2,
and ended it in about 10 s with the host alive. `Actor::CalculateDetection` (37774) reads the target's light, line of sight
(37768), movement noise and equipped weight; in this dim inn a still or retreating target is lost, real player or copy.

Correction (2026-11-06): the light figures above came from 37775/39509; the console's `GetDetected` reads another
scale, and its floor in this inn is 60 for everyone (host, Delphine and copy alike in one spot). The copy is not darker.

### Measured 2026-11-06: vanilla, and three clean host deaths

Vanilla (`vanilla_start`, `console_watch`, the inn, god mode, `startcombat player`): Orgnar holds combat state 1 for 40 s.
Each hit pushes the player back 3-5 units. Orgnar stands while the gap is inside R (174) and steps in when it nears R, so
the gap runs a sawtooth from 135 to 174. The host's own player on the duo does the same (pushed 145 to 168, Orgnar
standing). Standing at 150-170 while a still target is inside R is the engine's fight, not a stall.

Three clean runs on the duo (both players by Orgnar, both his targets, then `player.kill` on the host): he stays in combat
with the copy, detects it (`GetDetected` 18-21) and hits it. With the guest's god mode off, health fell 13 a hit at 134
units. One run ran vanilla's sawtooth; one held 134 with the guest not moving back further; one held 150 (not explained).

What a copy changes (read and measured):

- **Hits on the guest are judged on the guest's game.** `HitRules`: an NPC copy's swing on the local player is applied
  there. `HitFrameHandler::Handle` (42828) -> 38603 -> `Actor_GetTarget` (38608) takes a forced target
  (`ExtraForcedTarget`, 0x9D, only UseWeapon procedures set it), else `Actor::sub_47272`: the actor's combat target
  (+0x104) if it is in the swing's cone and within `GetAttackReach` (38538) after both bodies (47273); with no combat
  target, the nearest actor in the cone within reach. With no combat target its swing would hit whoever is nearest in
  front; a copy has its owner's (`SetCopyAiFields`, kept past 37273). Measured 2026-11-06: the pick was the host's copy
  while the host's Orgnar fought the guest's copy. **Corrected 2026-11-18** (actor-state.md, read in IDA and measured):
  with `+0x104` set, 47272 takes only that actor or none, and on the duo a wolf fighting the guest's copy, with the
  host's copy in front of it and nearer (gap -37), picked the guest; its copy's `+0x104` was the guest. The 11-06
  reading is not explained (a target switch on the host at that moment is one candidate).
- **Reach**: 145 (mace reach x 141 x scale 1.03) on both games; once 98.9 on the copy, `fCombatBashReach` (96) x scale,
  which 38538 uses while the attack state (actorState1 bits 28-31) reads bash. Vanilla does the same during a bash.
- **Advance's speed** (`CombatBehaviorAdvance__Enter` 0x140882AB0, `CombatApproachTargetSpeedController__Update`
  0x1408EDF60): inside R + `fCombatApproachTargetSlowdownDistance` (96) the speed is lerped by squared distance from
  0 to the target's own speed (`Actor::GetLinearVelocity`) when the target is in front. A still target just outside R gives
  almost no speed: Orgnar sat 175-176 from the copy on `Advance` for 20 s once. A copy's linear velocity is not measured.

Seen but caused by the setup: Orgnar searched (state 2) and walked up to 825 units off for 16 s when re-aimed at a copy
that had been out of sight. A guest unseen when the host dies would get the same.

**The frozen prediction.** PR #21 saw once `target_predicted` frozen 1,300 units off, the NPC "in range". The prediction has one
source that can hold a place: the copy's path follower (47309 -> 90724, state 1-8 or 13 with a path). The copy's own tree is
what was seen starting paths on a copy, so the refusal should remove that source, but the state did not come back: the
follower read state 0 on every sample here (`target_path_state`, `combat_watch`), the copy's tree running. So the link is
inferred.

Also seen: `Actor__OnBumpedByActor` (0x1406A8620) -> `Actor__StartBumpPackage` (0x140680B40) ran `StopMoving` on the copy
about 90 times in 0.7 s (both players `moveto` one NPC, first session) and not on later tries. Only the host's player
bumps (`g_thePlayer` check). What it leaves on a copy's follower is not measured, and it is not refused.

### The melee swing start (read 2026-11-06)

`CombatBehaviorContextMelee__TryStartAttack` (49170, 0x1408B7D60; kaputt's AttackActionHook, SCAR hooks its SE caller):

1. No swing within `fCombatAttackAnimationDrivenDelayTime` of the last one while the NPC is pathing.
2. Centre distance < weapon reach + the longest root motion of its attack clips (`...UpdateAttackMotionReach` 49177)
   + a combat-state value + `fCombatAttackCheckTargetRangeDistance`.
3. Per attack data: chance, stamina, the strike cone (47297), then `...CheckAttackInRange` (0x1408B8390): the distance
   to the target's predicted place at the strike time (`Actor::GetPredictedPosition` 47309) within reach, the cone
   from the attacker's end place, a clear line (0x1408689E0). Then PerformAction.

So a stale prediction for the copy (the frozen prediction below) blocks every swing, not only close movement.

**A/B at 196 units (duo, one run each, 2026-11-06).** With the guest standing still after the host's death, Orgnar sat
196 from the copy for 20 s: detected, line of sight true, prediction exact, `Advance` reselected every ~0.5 s, no
movement. The host's player pushed to 175-196 the same way: Orgnar closed back to 115-136 within seconds. A still copy
600 off: closed to 136, fell back to 256, closed to 143. So a still copy is approachable; what held the 196 stall is
not known (the spot, or the state left by the search before it). `tdetect` is no way to leave the host out: it turns off
all AI detection.

**Host-death rounds (duo, 2026-11-06, `host_death_watch`, 5 each way, the survivor still).** Host dies: the target moves
to the copy and the state goes to search at once every time (2.5-7 s, 44-67 units off), twice walking 440-490 units
away first. Guest dies: the host's player is fought on, never searched for. While both live, the copy's candidate reads
line of sight false and detection about -6, the host's 42 with line of sight. Read and measured 2026-11-21 (stealth.md,
"Line of sight" and "A player's noise"): no ray to the copy was blocked; it was out of the NPC's view cone, and it made
none of its owner's noise (the host's player's bump noise is most of its 42). Its noise is its owner's since: no search.

## A fight with one player is the party's (2026-11-17)

Read in IDA (1.7.104) for the Solitude playtest (2026-11-16): Josh, a guest, stepped onto the execution platform; the
guards killed him and the host was never their target.

```
OpeningSceneInterruptTrigger (DAB6C) -> SolitudeOpening (B2FD9) stage 29, Fragment_16 (vanilla Papyrus source):
    PlatformGuard.StartCombat(Game.GetPlayer())     inferred: a guest's trigger makes that its copy (party-model.md)
papyrus Actor.StartCombat (54768) -> BSTaskPool -> Actor::StartCombat (38561)            read: no crime, no faction
CombatManager__StartCombatGroup (46873): CanAttackActor (37532), a group, AddTarget(target)  read
CombatGroup__AddTarget (44704): refused unless every member CanAttackActor it (44708)        read
    CanAttackActor -> ShouldAttack (37534) -> the reaction (cached 37666, computed 37667)
```

How a fight already running takes another target (read in IDA): the NPC's detection listener.

```
StandardDetectionListener__ReactToDetection (39765): the detecting NPC reacts to a detected actor
  Character__ShouldAssaultDetected (39747): not a player teammate, target alive, not already its combat
      target, ShouldAttackAtOwnAggression (37534)
  -> assault (39359): a guard with an alarm package on the real player and no hostile crime faction raises
     the alarm instead; else AIProcess__StartAssault (40079) -> Actor::StartCombat (38561)
     -> CombatController__AddTarget (33228) -> CombatGroup__AddTarget (44704)
     a real-player target also sets kAngryWithPlayer on the NPC (37463)
  39751: joins the detected actor's fight -> assault (39359) with no target and that actor's group
  39753 -> 46878 (0x1408524D0): only watches a fight (a SpectatorPackage); it joins nothing
```

39751 (`0x14071D920`) says yes when the other is in combat, alive and in another group, and the NPC helps it (37536:
assistance and faction reaction) but helps none of that group's targets. 39517 (`0x1406FFA90`) asks the same questions
about every high actor, only to arm the listener on its `ActorKnowledge` (42700). The fight starts in the listener, and
its callback (39761) reacts only to a detection level of 0 or more. So an ally in the same room joins once it detects the
fighter, and not before.

Measured with Orgnar and Delphine (2026-12-18, `host-dies-guest-still-fought`, 39751 and 39753 logged): in five runs the
listener asked about Orgnar within 1.6 s of his fight and she joined his group. In one run 39751 answered yes to 39517 for
12 s, the listener never asked about him, and she walked to her room. Vanilla, three fights: she joined each time, once
from 1,100 units away.

So the guard's group held the guest's copy only. To a Solitude guard the host's player is a friend: 39747 and 44704
both said no. `HostAggro` counted a fight as the party's only for damage or a crime (`crime.md`), so the guard kept
Skyrim's pick, the copy. Every hostility the engine keeps for "the player" (crime, `kAngryWithPlayer`, faction enemy)
lives on the host's player and reached copies through `CrimeBridge`; hostility aimed at a copy (a script's
`StartCombat`, a friendly hit's anger) never reached the other players.

The party rule (`party-model.md`, Crime): an NPC whose combat target is a player is fighting the party.

- `HostAggro` counts every such NPC (`PartyThreat::State::PartyFights`), so `PartyThreat` gives the nearest player
  it sees, first pick at once.
- `PartyAggroNative::IsPartyEnemy`: the four reaction hooks in `Actor.cpp` (`IsHostileToActor` 37537,
  `GetFactionReaction` 37666, `ShouldAttack` 37534, `ComputeReaction` 37667) answer "enemy" for every player's body,
  for an NPC fighting a player or angry with one (the anger below, kept in `PartyAggro.cpp`). Then 39747 and 44704 let the detection listener add the host (above). When the NPC leaves combat it
  is no foe again.
- A guest's friendly-hit anger (`SkyrimBridge::ReactToAttack`: past the engine's friendly hits, `MarkAngryWithRemotePlayer`)
  is the party's too (2026-11-17, `PartyThreat::AngerCovers`): the angry NPC reads every player's body as an enemy,
  as `kAngryWithPlayer` already did for the host's over-hits through `CrimeBridge`, and the anger ends after a fight
  with any player. Before, it covered the one guest until the NPC's combat target was a player. Measured on the duo
  (`guest-angers-ally-party-enemy`, Lydia staged as an ally): after the guest's second punch Lydia went into combat on
  the copy before the anger was marked (the third hit read her no longer an ally), so the party-fight rule made the host
  her enemy (reaction 1, the host among her candidates). That run did not exercise the anger slot itself;
  UnitTests `[party-aggro]` hold its rule.
- Read, not measured: the host's admission through 39359 sets `kAngryWithPlayer` on the NPC, which `CrimeBridge` reads
  as a party grudge (`crime.md`, Who an NPC fights for a party crime). Whether vanilla clears it when the fight ends
  was not read.

Measured on the duo (`guest-trips-platform-guard`): before, the guard's candidates were the guest's copy only, the host
beside it; after, `Party aggro: NPC 0002E1D1 switches from FF000833 to 00000014` once the guest walked off, and Captain
Aldis (`41FB9`) went from the host to the guest's copy when the guest was the nearer one. That the host entered through
39765 was read, not traced in that run.

### A bystander's flag, wait and travel (2026-12-17, IDA 1.7.104, read and measured)

The player an NPC is not after is in its fight only once the NPC detects it (39765, 39747, 44704 above) or it
attacks; its flag (41238/41261) counts the groups that list it. Measured on the duo (`party-aggro-host-first`, round
2): a wolf after the guest, detection of the host -7 (no line of sight), the host's flag false on its own game and on
its copy, for as long as it watched. dc4d621a2 passed that check only in runs where the wolf saw the host.

R7 holds for that player through the gates:

- Wait (T): `SleepWaitMenu::ToggleOpenMenu` (52490) asks only `Actor::CanSleepWait` (40443), which refuses ("You
  cannot wait when enemies are nearby.") for `ProcessLists::AreHostileActorsNear` (41402): an actor within
  `fHostileActorInteriorDistance` (2000; exterior 3000) whose combat group lists the player (`IsCombatTarget` 38571)
  or that `ShouldAttackAtOwnAggression` (37533 -> 37534). The player's own flag is not read. On the host's game the
  NPC is the owner, and `Fighting::Attack` answers 37534 yes for every player, so every player near it is refused
  there. On a guest's game the NPC is a copy (`Fighting::Hostile` answers only for `CombatSide::Npc`), so only a
  guest its fight lists is refused natively. An unlisted guest gets the menu, and the party's gate (`DecideRest`)
  refuses the confirmed hour with "You cannot wait while the party is in combat." Measured: both cases.
- Fast travel: the console's `FastTravel` reaches the host's party gate (`DecideFastTravel`, any fighting player
  refuses it), whose refusal every game shows. The map's own check (40444) also asks 41402.

## Who counts as attacked, and the friendly-hit count (2026-12-11, IDA 1.7.104, read)

- **A spell's attack comes from the actor's own `AddTarget`.** `Actor`'s override of `MagicTarget::AddTarget`
  (38786) calls the base 34526, which sends `TESMagicEffectApplyEvent` at 0x1405d1f01 before
  `magichit` decides success. After success 38786 sends `TESHitEvent` at 0x1406d7e2b and, for a spell with
  hostile effects (`MagicItem`+0x70 above 0) from a caster of another base, queues task 0x62 (36988), which runs
  `fUnk_Attacked` 38626 with the target's aggression. Spell types 1, 4 and 10 (7 too for the task) and an effect
  setting with flag 0x10 are left out of the hit. 34526 alone sends the apply event but does not send the hit
  or queue the task. See [the Firebolt trace](rewrite-magic.md).
- **The friendly-hit count is the player's alone.** 38626 counts hits only when the attacker is `g_thePlayer` (and
  the victim's combat group does not hold it yet) and the victim is its ally or friend (reaction 2 or 3) or commanded
  by it: an allowance of 1000 with form flag 0x100000, else one of four settings (370673, 370670, 370679, 370676;
  the combat pair when the victim has a combat controller). The hit is counted in the victim's extra list; at or
  under the allowance the victim says its line and 38626 returns (`0x1406CCDD2`).
- **Any other attacker is judged at once.** No count: the assault (39359) needs `Actor::CanAttackActor` (37532, which
  past its shortcuts asks `ShouldAttack` 37534) or the attacker doing a favour.
- Anger (37463) is not set in 38626 itself: 37425 sets it for an attacker that is `g_thePlayer` (read), and 39359
  (above).
- **The enemy meter refuses a calm actor at full health.** The meter's message (type 8 with the actor's handle,
  posted by 52844) is judged in `EnemyHealth` 51672: the actor is shown when its combat group has the player among
  its targets (`Actor::IsCombatTarget` 38571), or when its Health (actor value 0x18) is damaged; otherwise the
  message changes nothing. When a handle the player holds at `+0x9CC` (1.7.104; not identified) names a
  reference, that one is judged instead and shown whatever its health (`0x140939184` to `0x1409391AD`).

## The real player's chase, for comparison

Vanilla (the stand-in, no plugin, same inn, god mode): Delphine followed a teleporting player within a second before her
bleedout, got up after about 18 s, and closed 285 units within a second after it, twice. With the plugin loaded, the same
on the host's player (329 to 107 units in 4 s). The spot `coc` leaves the players, (-264, -340), took vanilla's Delphine
more than 20 s to reach, if at all: not a place to measure a chase.

## An essential NPC's recovery

`Character::UpdateAI` (0x140679D50): when `AIProcess`'s essential down timer runs out (0x14067A642) it calls vfunc 0xE5
(`StopCombat`), sets life state 0 and restores health. She gets up at full health, so damage cannot end her fight, and
console `stopcombat` lasts about 25 ms. A guest in a fight with an essential NPC has no way to end it but to leave or die.

Measured: the host stayed dead over two minutes on this fight, status `Party in combat`: the design (`docs/design/death.md`),
only the guest's death or leaving ends it.

A host with only townsfolk fighting it: they clear combat when it dies and it respawns in 10 s, as the playtest's first
death did (a copy is no candidate of theirs until it attacks them).

## Not yet known

- Whether the bare game's NPC loses a single player in this inn the same way (the stand-in, `vanilla_start`).
- Why detection of the same target in the same spot was -5 in one boot and 29-117 in others.
- What sets an actor's process level. `ProcessLists__RebuildNearbyActorList` (0x14077E220, on a timer from the player's
  update 0x14075FA50) builds a nearby-actor list, not levels.
- Why console `stopcombat` on an NPC fighting a copy is undone at once, and whether vanilla does the same.
