# The player's horse

What makes a horse "the player's" in the engine and in vanilla scripts. Read in IDA (1.7.104, 2026-11-17) unless
marked otherwise.

## The engine: one slot, `lastRiddenMount`

| Step | ID | What |
|---|---|---|
| The slot | `PlayerCharacter+0x924` | `lastRiddenMount`, an actor handle. Set by vfunc 0x113 `SetLastRiddenMount` (41131), read by 0x114 `QLastRiddenMount` (41076). Written in the player's save (`PlayerCharacter::SaveGame` 40538 / `LoadGame` 40540, vtable slots 0xE/0xF). Only `PlayerCharacter` has it: a copy (a `Character`) answers none |
| Getting on | 40359 `MountInteraction__OnRiderMounted` | Mounted weapon anim variables; a horse the rider does not own (`IsAnOwner` 20210, unless the race has flag 0x80) raises `StealAlarm` (horse theft). The player then calls 40725 |
| The player got on | 40725 `PlayerCharacter::OnMountStarted` | An owned horse (`IsAnOwner`): the previous `lastRiddenMount` demoted from dynamic persistence, this one promoted, `SetLastRiddenMount`. A stolen horse never becomes the last ridden |
| Fast travel | 40445 `Actor::FastTravel` (our `HookFastTravel`) | Keeps `lastRiddenMount` only while the player is an owner and it is alive (else clears it), then places it beside the destination: the horse comes along |
| Conditions, Papyrus | `IsPlayersLastRiddenMount`, `Actor.IsPlayersLastRiddenHorse`, `Game.GetPlayersLastRiddenHorse` | All read the slot through vfunc 0x114 |

`IsAnOwner` on an actor reads its own `ExtraOwnership` (crime.md); `PlayerFaction` as the owner means every game's
own player, so a party horse is "owned" on every game, and each game's engine keeps its own player's last ridden.

## Vanilla scripts (Papyrus sources, read 2026-11-17)

- Each stable (`Stables` quest 0x68D73) has one horse for sale (`Alias_<City>Horse`) and one `PlayersHorse` alias.
  The purchase (`TIF__00068CF4` and its four siblings) takes the gold, puts the horse in `PlayerHorseFaction` rank 1,
  `SetFactionOwner(PlayerFaction)`, and `PlayersHorse.ForceRefTo` it: a second purchase anywhere replaces the alias.
- `PlayerHorseScript` (on `PlayersHorse`): when that horse dies and unloads, it is deleted and a fresh
  `LvlHorseSaddled` placed at the stable, owned by the stable, for sale again. Only the aliased horse is replaced.
- Hearthfire (`BYOHHouseHorseScript`): one horse per house, enabled on cell attach after `bBoughtHorse`.
- Inferred, not read (the topic conditions are in the ESM): a stable stops offering its horse once sold.

## `/spawn horse`: a party horse (read in IDA, 2026-11-24)

`/spawn horse` (dev-commands.md) makes a horse the party's as the sale above does, in the frame it is placed:

- Placed by `ModManager::Place`: `CreateReferenceAtLocation` (13723) through our hook, so the host's created-reference
  watcher logs it as the console's would. That is the console's path for a base that is no leveled list: `PlaceAtMe`
  (22104) calls `coop_PlaceAtMeImpl` (22511, named here), which rolls a leveled list at the target's calc level
  (`TESLeveledList::CalculateCurrentFormList`) and places each pick through 13723 at a random offset. 109E3D is an
  `NPC_` (Skyrim.esm record header), so nothing rolls.
- Owned as the sale: `Actor::SetFactionRank` (37677, what Papyrus `AddToFaction` reaches) `PlayerHorseFaction` 1, and
  `TESObjectREFR::SetOwner` (20198) `PlayerFaction`: `ExtraDataList::SetOwnerForm` then `AddChange(0x40)`, the
  ownership change the host sends as a row (`FormChangeRows`). Not done: `PlayersHorse.ForceRefTo`, which only
  matters when that horse dies.
- Why not console lines: `placeatme` names no new reference to own. The console's `addtofaction` (22456: on an actor,
  form type 0x3E, `Actor::AddToFaction`) and `setownership` (22372: its argument, or the player's own NPC base when
  none, which is not what a sale sets) do the same writes. Hex-Rays drops the calls after `ObScript_ExtractArgs` in
  22456, 22372 and `SetFactionRank` (22189): read their disassembly.

## Two riders on one horse (read in IDA and probed on the duo, 2026-11-17)

- A horse holds one interaction. `RefrInteraction::AttachTo` (41532 calls it) replaces only the rider's own
  `ExtraInteraction`; `MountInteraction` vfunc 0x30 (40355) then calls `ExtraDataList::SetInteractionData` (12074) on
  the mount, which adds one only when it has none. So a second `Actor::PutOnMount` leaves the first rider riding and
  the horse still naming the first. A later `Detach` (41539) of either rider removes the horse's slot, whichever rider
  it names.
- Both ways onto a ridden horse refuse: `Character::ActivateMount` (37864, the activation) and `Character::CanRide`
  (38706, `InitiateMountPackage` 37905's gate) each ask `Actor::IsMountBeingRidden` (38303), which is only whether the
  mount's `ExtraInteraction` exists.
- Measured (Riverwood, the host riding its horse, harness `put_on_mount` for the guest's player on the guest's game
  and its copy on the host's): the interaction alone makes `riding` true and turns the guest's camera to the horse,
  but places nothing. The guest's player stayed on the ground (sit state 0) and its copy on the host sat on the ground.
  The host's rider stayed seated. `sae HorseEnter` / `HorseEnterInstant` on the guest's player afterwards: "not
  processed by the graph". Activating the ridden horse copy with real input: refused.
- The seat comes from the mount path, not the interaction: the get-on animation's end sets sit state 3
  (`HorseEnterInstant` does it at once: `Actor::SetSitSleepStateFromGraph` 39000, from 39004). Each update
  `MountInteraction::Update` (40356, vfunc 0x8) ends the ride of a rider not seated (sit state not 3 or 7) and seats
  one that is: `MountInteraction::SeatRider` puts the interaction on the mount (if it has none), sets the rider's
  collision layer 33, attaches the rider to the mount's node and adds graph channels feeding the mount's variables
  into the rider's graph.
- Measured, second probe (harness `board_ridden`: the horse copy's `ExtraInteraction` removed on the guest's game,
  then the engine's own `InitiateMountPackage` 37905 for the guest's player, not our hook): the guest's player played
  `HorseEnter` and sat on the horse copy (sit state 3, standing on the horse, pelvis -40 / head 12 like the host's
  rider) and moved with it; the host stayed seated as driver. On the host, the guest's copy replayed `HorseEnter`
  with no interaction (the probe sent no mount message) and hung beside the horse at saddle height; a
  `put_on_mount` afterwards left it at sit state 2, never seated. Meanwhile the host's horse drifted about 1,500
  units with no input: inferred, not checked, the unseated copy's capsule pushing it.
- Why the copy never seated: a copy's get-on ends at `PairedStopHandler` (42868, sit state 2 to 3, then
  `Actor::OnInteractionSeated` 41533) when its paired clip plays out. A copy's `HorseEnter` replays without the
  mount's half (`AnimationSystem`: the mount's owner plays it), and a passenger's horse is driven by another rider,
  so nobody plays that half and the clip never ends. `HorseEnter` itself only sets sit state 2 (39004); 3 also comes
  from `HorseEnterInstant`.
- Measured, third probe (2026-11-17): the guest boarded as before; the host's horse began drifting at once (about
  470 units in seconds, no input) while the guest's copy stood at sit state 2 beside it. Harness `seat_on_mount` on
  the host (`PutOnMount`, sit state 3, `OnInteractionSeated`): the copy stood on the horse (pelvis -41 / head 11, as
  every rider), the drift stopped, and when the host drove 2.5 s forward both riders went with the horse on both
  games, 0 units apart once it stopped. So the drift was the unseated copy's capsule against the horse.
- Measured, fourth probe (2026-11-17, Riverwood, after dev's `agent/horse-riding` merge; harness `board_ridden`,
  `seat_on_mount`, `take_reins`):
  - a. The passenger's W (the guest, on the host's horse): neither game's horse moved, the guest stayed seated.
    Nothing to block.
  - d. The passenger gets off (real Activate): the host kept riding and steering. On the host its horse still read
    ridden; on the guest the horse copy read not ridden while the host's copy sat on it (the guest's own Detach cleared
    it: `RefrInteraction::Detach` 41539 calls `MountInteraction` vfunc 0x30 with null, which removes the horse's slot
    whichever rider it names). `take_reins` for the host's copy there put it back. Why the host's slot survived its
    copy's Detach is not read (`MountInteraction::Update` 40356 re-seats only from its own caller, not traced).
  - b. The driver gets off with a passenger on: the passenger stays seated on both games; the horse goes back to the
    host as now.
  - c. A passenger left alone on a horse its own game owns (the guest drove, the host boarded, the guest got off, the
    horse the host's again): the host's W does nothing, its horse's slot empty. Setting the slot and running
    `PlayerCharacter::OnMountStarted` (40725: camera, controls, the mount's `MovementControllerNPC::EnablePlayerControl`
    41710) still does nothing. Adding an `evp` on the horse (`Actor::EvaluatePackage`) steers it: 1,000 units on flat
    ground, the guest's copy following. A real ride shows the same: the horse's running package changes when the
    player gets on (FF0009A3 -> FF0010A0); the handed horse kept its old one.
  - The replayed `HorseEnter` of a copy seated before it arrived put it back at sit state 2 (the host's copy on the
    guest, seated at once by `seat_on_mount`), and the horse drifted again: a seated copy's `HorseEnter` must not replay.
- `MovementControllerNPC::EnablePlayerControl` (41710, vfunc 0x68) sets +0x1C5: the player rider's input moves the
  mount. `DisablePlayerControl` (41709, vfunc 0x60) clears it, from `MountInteraction__OnRiderMounted` (40359) for a
  rider that is not the player: a copy's get-on hands its horse to AI.

## Passengers (built 2026-11-17)

```
our player's Activate on a ridden horse (37864 does nothing)
  HookActivateMount -> BoardEvent -> CharacterService: a party player drives it -> BoardRequest
host: OnBoard -> Passengers.push, NotifyBoard to the asker (refused: NotifyMountRefused, nothing to undo)
the asker's game: PlayerSitOnMountQuick (PutOnMount, vfunc 0xAC: "Sitting at once") -> its Ride part
other games: the Ride part -> SeatOnMount (sit state 3, 41533), once the horse is here (R5)
driver's Detach -> DismountRequest, its hold dropped -> the ride over: NotifyDismount to all
  a passenger's game: its player gets off too (no hold is passed on, 2026-12-09; until then the first passenger
  drove on: TakeOwnership + PlayerTakeReins)
  the others: NotifyUnboard for each passenger (its forced stop may give its copy no exit to replay)
passenger's Detach -> UnboardRequest -> NotifyUnboard to the others
NotifyUnboard: the rider's copy still on that horse -> ActorEndRide (its owner's ride may end with no exit clip,
  38705/40352: mounts.md); a pending board dropped
any Detach -> the driver still on holds the slot again (KeepDriverOn)
```

**A passenger's copy left on a deleted horse (host crash, duo 2026-12-09, read in IDA).** `SeatRider` (40358) has
the mount's graph manager attach the rider's (`AttachSyncedManager` 63365) with the mount's own bound channels (Speed
and the rest, each holding the mount's `Actor*` raw) and two copy channels: the rider's graph update (63358) polls
them every frame. Only `MountInteraction::UnbindGraphs` (40354, vfunc 0x48, from `Detach` 41539) undoes it, and it
needs the mount by its handle. A deleted horse ends only the interaction its own `ExtraInteraction` names
(`EndMountInteraction` 41535 from Predestroy): its one slot, the first rider's. A passenger's `MountInteraction` lives
only on the passenger. The passenger's own game takes its player off with `StopRidingQuick` (38705 mode 2), whose
`ActionActivate` its copy may never replay (no `ActorFinishDismount` for it in the host's last 10 s), so the host's
copy stayed linked; the horse deleted, its update read the freed horse in `ActorSpeedChannel::Read` (42767 ->
37933, `[Actor+0xF8]` the quarantine's poison). Built: the host's ride end sends `NotifyUnboard` for each passenger
to the other games (`HostRides::EndRide`), which ends a copy still on it (`ActorEndRide`). Flow: "The driver gets
off, the passenger's exit unseen" (the fake's `RefuseForcedExit`). Measured with it (duo, 4 passing runs of 5): at each `NotifyUnboard` the host's copy was still on the horse at sit state 3, so every such ride end left it linked, not only some. Not read: why the copy misses the exit action.

Not built: passengers carried by a party travel (only the driver's horse is, `CarryMountTo`).

## Riders on one horse don't hit each other (read in IDA 2026-11-27, `riders-pass-through-each-other` (now `riders-hit-through-each-other`))

The playtest: the host swung a sword from the saddle and killed the guest riding along. The engine has no rule for
this: there are never two riders in vanilla.

```
HitFrameHandler::Handle -> SpendAttackStaminaAndHit 38603
  target = VATS / Actor_GetTarget 38608, else the reach sweep (38628, CalculateCurrentHitTargetForWeaponSwing)
  -> DealDamage 38627 (attacker, target, arrow, left hand)       <- our hook: dropped for riders together
       attack spells, HitData::Populate, XP, impact (BGSImpactManager)
       ProcessHit 38586: the reaction (stagger 37710) and the damage (DoDamage 37335)
ArrowProjectile 44218 -> DealDamage 38627 (an arrow's hit)
kill move: the idle tree's ShouldAttackKill (21744 -> WouldAttackKill 38559)
```

- **Read in IDA.** The sweep (38628) skips one collision group: a mounted player's comes from a bone's body (fixed
  string +0x228), else the attacker's own. That this is what spares a rider's own horse, and that the second rider's
  own group is why the sweep takes it, is inferred (Havok's filter not read). Which of 38608 or 38628 picked the
  passenger in the playtest is not traced either: either gives 38627 the passenger as the target.
- **Read in IDA.** DealDamage 38627 is the whole hit on the chosen target (Precision's `DealDamage`, whose `void*`
  return the engine never sets: its early returns leave RAX as it was, so ours is `void`). Dropping it, nothing of
  that hit happens: no damage, reaction, impact, poison or XP. The swing still plays.
- **Pass-through (built 2026-11-28, `riders-hit-through-each-other`).** Dropping the hit alone left the co-rider
  taking the blow's place. The co-rider is now skipped where the engine picks what a blow meets, as it skips a rider's
  own mount:
  - **Read in IDA.** `PickSwingTarget` (47272) walks the high-process actors and keeps the one in reach with the
    smallest angle that `IsInAttackCone` (47297: attacker, target, both positions, attack data, cone mult, out angle,
    flag) passes; it skips itself and its own mount (`GetMount`), nothing else. Ours: 47297 false for riders together
    (it is also the sweep perk's loop in 38603 and AI range checks; two players are never each other's AI target).
  - **Read in IDA.** 47297's target is any reference, not only an actor: it reads it as one only at form type 62
    (Character). The UseWeapon procedure passes its package's target: `UseWeapon_FaceTargetInCone` (39519, called at
    29383+0xD92) turns the actor toward it and, for a melee weapon, asks 47297; 29383 also calls 47297 itself, and the
    magic caster's pick (34458) passes any reference in range.
  - **Seen in a crash log** (host, `crash-2026-11-28-05-25-43.log`, returns 39519+0x22C and 29383+0xD97): Harrald
    (`19DEB`) striking an activator (`6B84F`) crashed the host in `PartyOf` (no extension, a read at `0x490`). The hook
    now casts the target first.
  - **Measured** (a log in the cone hook, horse facing 230 degrees, then 166): the guest's seated copy stands at the
    host's own x, y, so its direction comes from a zero vector: its angle reads |heading - 180| for the right swing
    (50.4 at 230, 13.6 at 166, 180 at 0) and it is in the cone. With the horse facing south it beats any enemy: a
    wolf at 15.4 degrees took no blow before the fix (0 and 1 of 4 swings), all of them after (2 runs each).
  - **Read in IDA.** With no actor picked, the sweep (38628) casts its phantom with `LinearCastPhantom` (25931, its
    only caller), hits sorted nearest first, and takes the first. Ours: the swinger's (`PlayerHands::Swinger`, the
    38628 hook's thread-local) fellow rider's hits taken out of the collector, so it takes the next body. Not measured
    (the cone pick takes the co-rider first).
  - **Read in IDA.** Every projectile (missile, arrow, beam, flame) shares vfunc 0xBE, `Projectile::HandleHits`
    (44204): its step's cast hits (`hkpAllCdPointCollector`, 0x40 a hit) in order, skipping a hit whose system group is
    `GetCollisionGroup`'s (vfunc 0xBB, the shooter's). Ours: the shooter's fellow rider's hits taken out first, as
    HIGGS edits these hits (`reference/plugins/higgs`, `Projectile_UpdateImpactFromCollector_Hook`). Not measured: no
    rider can shoot through the other (below).
  - `DealDamage` (38627) still drops a co-rider's blow that reaches it another way.
- **Measured: no spells on a horse, and a passenger draws nothing.** The driver's cast press with Firebolt equipped
  started no cast (no input reached its graph; vanilla allows no magic while mounted). A passenger's Ready Weapon
  sends `WeapSoloEquip`, which its graph refuses (the driver's sends `WeapEquip`, taken): a passenger can neither
  swing, shoot nor cast. So only the driver fights, and only with weapons; the projectile half waits for a rider who
  can shoot back over the other.
- **Measured** before any of this: each of seven host swings sent the guest's character -7.3 health; after it, none.
- **Measured**, kill moves: the host's swings from the saddle at the guest riding along at 3 health, `KillMoveRandom`
  100, picked no kill move (no pair, the guest alive), with no gate of ours on 21744. The mounted idle tree's kill
  moves are not read; the scenario's second half keeps checking it.
- The rule, `HitRules::RideTogether`: both actors players (ours or a copy) and both on the same mount, each read from
  its own link (`Actor::GetRiddenMount`, the link's rider being itself: the mount's slot holds the driver's link too).
  Each game judges its own player's swing, so the copy's replayed swing needs nothing. An NPC on the horse is not
  covered (there is none).
- **Harness, measured.** A rider's draw sets no `IsEquipping` on its graph, and its graph takes no attack until the
  draw's clip sends `attackStop` (0.9 s after `weaponDraw`), nor Ready Weapon until a sheathe's sends `Unequip_Out`:
  `ready_weapon_riding` waits for those.

## The new driver's horse left in the old driver's exit pair (duo, 2026-11-17)

- `MountBehavior` (`HorseBehavior.hkx`, `scripts/re/behavior_dump.py machines`): wildcard `pa_HorseExit` ->
  `DismountSynced`, which leaves only on `PairEnd` (-> `RootState`); `pa_HorseEnter` -> `MountSynced` the same.
  `bIsSynced` is the graph's own variable (no code writes it). A pair's `PairEnd`, then `PairedStop` if not taken,
  comes from its instance alone (`BGSSynchronizedAnimationInstance::Deactivate` 32797, which also restores the
  participants' character controller flags).
- Measured: after the handover the guest's horse stayed in `DismountSynced` and steered nothing. Its exit half had
  started while it was a copy (the old driver's exit), and the pair's instance was on the old driver's game, so
  nothing here sent `PairEnd`. `TESObjectREFR::SendAnimationEvent("PairEnd")` (harness `graph_event`) took it out at
  once and the guest drove off. The console's `sae` / `sendanimevent` never reached the graph (`anim_trace` saw no
  input), so those earlier tries proved nothing.
- Built: the new driver's game sends its horse `PairEnd` at the handover and again when the old driver's copy ends
  its exit there (`Actor::EndMountPair`, from `PlayerTakeReins` and `CharacterService::KeepDriverOn`).

## A copy on a mount (duo, 2026-11-17)

Copies never run the engine's own movement (`HookApplyMovement`: only our step toward the owner's place, or a forced
place). The engine keeps a rider on its horse inside that movement, so a copy on a mount needs its own rules:

- Stepped toward its owner's snapshots while seated, a passenger's copy dragged the host's horse off across Skyrim
  and a driver's copy shook on the saddle (`body_trace`: its 3D swinging up to 70 units). Updated as a copy with no
  step (`CopyMove::Leave`) but its capsule and physics set from its owner's (`SetCapsuleCollision`, `SetCopyPhysics`)
  every frame, the copy's capsule pushed the horse again: seating puts the rider on collision layer 33
  (`MountInteraction::SeatRider` 40358), which that undid. The host's own horse ran 14,000 units with nobody pressing.
- Built: seated (sit state 3, linked), a copy's goal is cleared and the rest of its update skipped: the seat carries
  it, its collision the engine's. Measured: the host drove 1,100 units with a passenger on, the horse stopped, 0 apart.
- Getting off (sit state 4, still linked until its clip's end): stepped, the copy's 3D, attached to the horse, flew up to
  1,100 units off and back (the launch); left alone, it stood on the horse until the clip's end, then jumped to its
  owner's place. Built: at sit state 4 the copy is taken off the horse at once with `Actor::FinishDismount` (38696, what
  the clip's end calls, its sit state left so the clip ends on its own body: `ReplayState::CopyOwnBody`), then placed as
  any copy. Measured, passenger and driver: reference and 3D together from then on, no frame's move over 30 units.
- A mount's own `ExtraInteraction` holds its rider's link (targetHandle the mount itself), so `GetActorMount` counts a
  link only for its rider (`actorHandle`): reading the target alone froze the horse copy as a "rider".
- A rider's reference rides its horse by a `REFRSyncController` (20318, `TESObjectREFRSync`) that `SeatRider` puts on
  its 3D (`REFRSyncController_Attach` 20319 via `TESObjectREFR::AttachSyncControllers` 20312, which does it for both its 3Ds): each update it calls
  `TESObjectREFR::SetPosition` (19790) and `SetRotationZ` (19789) on the rider from the mount node's transform. Our
  `HookSetPosition` refused engine writes on any copy without a copy goal, so a seated copy's reference stayed where it
  got on: measured 1,105 units behind its horse on both games after a drive. Built: a copy linked to a mount at sit
  state 3 takes those writes (`ReplayState::CopyTakesEnginePlace`), and our `HookRotateZ` lets its rotation through
  the same way (it refused every copy's). `party-shares-a-horse` checks every riding copy's
  reference is within 80 units of its horse after each drive (`riders_with_horse`): fails without the fix, passes with.

## A passenger's copy getting on (duo, 2026-11-18)

- Seated at once (`NotifyBoard`: `SeatOnMount`), the copy jumped 174 units from the ground to the saddle, then played
  its whole get-on up there: the playtest's "T-pose for a second". Built instead (replaced 2026-11-20, "Sitting at
  once" below): `NotifyBoard` linked the copy as a driver's copy is (`PutOnMount`), its owner's get-on played from the
  ground, and it was seated as its stream hold ended (on this game's own mount nothing sends the pair's end that
  seats a rider, 42868).
- Climbing, the copy shoved the host's own horse 60-75 units, and its owner's clip, aimed at where the horse stood,
  ended beside it: the snap the playtest saw as "the guest's physics push the horse". Measured (`anim_trace`
  `bodies_layer`, controller flags): the copy's bodies went to layer 33 (`kBipedNoCC`, its owner's, by
  `SetCopyPhysics`) in the copy's own collision group; the horse's controller took `kTryStep` (0x4), lost support and
  stepped away. Read in IDA: `MountInteraction::SeatRider` (40358) puts the rider's 3D on layer 33 **with the mount's
  group** (`NiAVObject::SetCollisionLayerAndGroup`, the mount's filter high word), and one group never collides. Built:
  a copy linked to a mount takes its mount's group for its bodies (`Actor::SetBodiesLayer`'s `apGroupOf`). Measured:
  the horse moved 0.0 units through the guest's get-on.
- Also kept: a linked copy not seated yet has its capsule collide with nothing (`ReplayState::GettingOnMount`), as
  its owner's on its own game (filter `0x8000`). Tried and dropped: the copy's or the horse's controller out of the
  simulation (`kNoSim`, the owner's flags in its get-on), and the rider layer in the copy's own group: each left the
  horse moving.
- `party-shares-a-horse` checks both get-on and get-off for jumps on both games (`watch_riders` / `riders_smooth`:
  pelvis moves per frame; one 76-106 unit snap allowed per body, a normal get-on's to its mark). 2 of 2 runs pass
  every step; one failed only the end comparison on the plains' critters.

## Sitting at once (one-simulator.md piece 5, read in IDA and probed on the duo, 2026-11-20)

The engine's own instant get-on for a rider linked already (inferred, callers of vfunc 0xAC not read: the one a
loaded save's rider takes, its interaction restored first):

```
Actor::PutActorOnMountQuick 38699 (vfunc 0xAC)        a rider linked already (IsOnMount)
  -> TryStartMountInteraction 38704, resume=1            no IsMountBeingRidden: a ridden horse too
  -> RefrInteraction::StartWithActivate 41530, resume
       sit state from the interaction (39912); process middleHigh+0x320 "entering quick" := 1
       ActionActivate rider->mount via MountInteraction vfunc 0x70 (40351)
         idle tree: IDLE EnterHorseInstant 0x5701D, its one condition IsEnteringInteractionQuick (631, 21723)
         event HorseEnterInstant: 0_Master wildcard, no condition -> HorseRider_State; 39004 sit state 3
         taken -> OnRiderMounted 40359 (the player: 40725); kGettingOnOffMount cleared on both (37462)
       AttachToRider 41540 (12074: the horse keeps the rider it names)
       result 0 -> vfunc 0x40 OnSeated 40353 -> SeatRider 40358; "entering quick" := 0
```

- Refused (41530 returns 2: its ActionActivate refused by the graphs; what refuses it on this path is not read): the
  rider stays linked, not seated, and `MountInteraction::Update` (40356) ends a rider not seated at its next update.
  Our player's seat then goes back to the host (`UnboardRequest`).
- No paired clip and no horse half: nothing has to end it (42868 never runs). `HorseEnterInstant`'s only engine
  reader is 39004. The 2026-11-17 probe's "not processed by the graph" was the console's `sae`.
- Measured (Riverwood plains, the host riding, harness `sit_on_mount_quick` = `PutOnMount` then vfunc 0xAC for the
  guest's player on its horse copy): action 0x13009 picked idle 0x5701D, `HorseEnterInstant` taken, sit state 3 the same
  frame, the graph straight to `HorseIdle`; no `HorseEnter`, no T-pose; the horse still named the host's copy. The
  player popped 175 units to the saddle in one frame (from 130 units beside it). On the host the guest's copy replayed
  the same action from its owner's stream (sit state 3, `HorseIdle`).
- Built: a passenger asks first (`BoardRequest`), the host's `NotifyBoard` goes to it alone, and its game seats it with
  `PlayerSitOnMountQuick`. Its copies are seated by its record's Ride part (`RecordKind::kRide`, `CharacterService::
  ApplyRide`, waiting for a horse not here yet); a refusal undoes nothing. The copy is linked as the part arrives and
  seated (41533) once its stream reaches the owner's frame: seated earlier, it stood on the saddle 180 ms before its
  graph's `HorseEnterInstant`; left unlinked meanwhile, stepped toward its owner on the saddle, it ran the host's horse
  off (1 of 3 runs, the 2026-11-17 drift); and a copy its stream had put at sit state 3 still needs 41533, whose
  `SeatRider` puts the `REFRSyncController` (20318) on it (skipped, its reference stayed 1,100 units behind, 3 of 3). Gone: the passenger's slot
  emptying and engine get-on (37905), the copy's seat at its hold's end, the replay skip of a seated copy's
  `HorseEnter*`, the pending boards. Kept: a driver's get-on as before (`ReplayState::GettingOnMount` for its copy),
  and `KeepDriverOn` (a passenger's `Detach` still empties the horse's one slot, 41539).

## The Ride prompt (duo, 2026-11-17)

`TESNPC::GetActivateText` (24716) gives a horse `sRide` + its name only when `Character::CanRide(player, horse)`
(38706) passes, which refuses a ridden one; a horse that fails gets no text: no E prompt over a horse a party player
drives. Built: `HookGetActivateText` offers Ride for a horse whose slot's rider is another player's copy (the same
`OffersBoarding` as the activation hook). Harness `activate_text`, verb `prompt_offers`; `party-shares-a-horse` checks it.

IDA: recorded in the shared database (2026-11-17), with this branch's earlier names and comments, which an unsaved
close had lost (replayed from the journal).

## The local player's camera during a ride (1.7.104, 2026-12-14)

Measured in Riverwood, `20261214-003743-review` on `9416626e2`. In M1 the owner sent
`HorseEnter` at +0.209 s. The visible root's flags changed at +0.219 s. The next graph point
came at +1.758 s, just after the pair ended. On the guest the rider stood through the climb,
then took the new point at +2.137 s. M5 showed the same sequence with the roles reversed.
Passenger boarding and the return to first person each coincided with a new graph point too.

The recorder used the visible root to identify graph zero. Replacing that root discarded the
queue before the next drain. [GraphModel](../../../Code/engine/Animation/GraphModel.h) now
uses the player's third-person root from `Get3D1(false)` for recording, matching registrations
and checking pairs. NPCs and copies still use `GetNiNode()`. The camera explanation is inferred
from the two recordings and the registration code. No new virtual function was read in IDA.

M7 contained two distinct height errors. At +0.170 s the guest's horse rose 71 units
for one frame when `pa_HorseExit` began. The still seated passenger rose too. The host
received the rise at +0.246 s and showed it under both riders. Separately the driver's
copy stayed above its owner's highest pose for 2.27 s, then its rendered root and actor
were 1,007 units apart for one frame. Compare the horse's own position in `trace.json`
with each rider's `position`, `position_3d` and `pelvis` in `exit.json`.

## The bank after takeoff (Steam 1.7.104, 2026-12-20)

In `203512-W1-host` the guest's horse climbed 119.5 units at +2.986 s. On
frame 152 its reference and its root were at −74.6 in the animation trace.
The controller read −28.3. Less than 2 ms later the body trace saw the
reference back at −28.3, with the visible root still at −74.6. The root
returned to −28.3 on the next frame. The last three motion samples were
airborne. The prior recording (`203249-W1-host`) has a separate upward
step of 40.4 units at +3.645 s, after coming down.

Rechecked in IDA. The 37998 sink calls 43691 before testing the landing
flag. 43691 can keep the actor's existing height when 32741 reports foot
placement, then calls 19790. The latter changes the reference. 37309 also
writes the node's local translation at +0x6C after that call. Moving the
controller and clearing the landing flag depend on its third argument.

The `225005-W1-host` probe logged calls to 19790. At 22:50:09.167 frame 166
went from −39.06 to −77.77 at the same X and Y. The caller was 43690 at
0x1407DD4CA, from 41447 at 0x140789480. At 22:50:09.170 our placement through
37309 put the horse at −41.89. Its visible root still read −77.77. The same
caller wrote −60.32 during the earlier dip in frame 157.

43690 applies the graph's foot placement after physics. In IDA it reads the
local controller's state, then asks the graph for a correction. A controller
on the ground (state 0) can apply that correction while the driver's path
is airborne. The trace shows state 0 at both dips. During an airborne placement
the copy had no drive target, so the usual write-back check let the entire
correction through.

The copy now keeps the driver's airborne target for the foot placement job,
even if it is already at the target. Within half a unit horizontally the
reference keeps the driver's height. The movement job takes no ground step
in the air. A grounded sample resumes ordinary floor corrections.

### The copy leaves the ground again on landing

In `20261220-233301-W1-host` the driver landed at −121.3. In frame 176 the
guest's controller was still on the ground (state 0) at −107.4. It rose to
−90.7 in frame 177 and entered state 2 at −88.3 in frame 178. The reference,
controller and drawn root all rose together. The driver stayed grounded. At
playback tick 617755496, the surrounding driver samples put the horse near
−121.5. The copy was 33.2 units higher, with 15 units between them horizontally.
At +3.704 s the guest still showed the horse 28 units above the driver's range.

At +3.662 s in `203249-W1-host` the same comparison found state 2 and a height
error of 50.6 units. In both rides the capsule then descended under its own
gravity for multiple frames. The normal step through 37507 and 78275 leaves
height to the controller's support and gravity (see [a copy in the air](actor-movement.md#a-copy-in-the-air-2026-11-03)).

## Stopping on the bank outside Riverwood (1.7.104, 2026-12-14)

In `20261214-011322-review` the passenger's copy climbed the driver's horse on its
way down. The horse moved 26.8 units and the pelvis fell 44.4 units in one frame.
The passenger's game reported ground contact on top of the horse, then a fall. During
that short slide the copy now follows the passenger's path with its own collision off.
In `20261214-015843-review` the host horse moved 6.9 units and the largest step was
19.9. Both games restored collision. Neither recorded a passenger exit clip.

The second drive in both runs ended on the riverbank. One frame suggested a fixed
14.65-unit difference. In the second recording the driver kept changing height at
fixed X and Y. Its motion record never reached rest. Both central terrain rays hit
land at about Z = −258. The driver and the host had nearly the same controller height
around −204. Compare the horse's `pos`, `root` and `controller.at` in `trace.json`
with the movement records in `drive.json`.

For the control `20261214-020221-review` on `699962620`, both games loaded Riverwood
with the harness plugin. They stayed disconnected. Each spawned base `109E3D` at the
starting point, mounted, held W twice for 2.5 seconds with a pause after each, then
pressed E. Set the heading **before** `player.placeatme`.

| Heading | End of second drive (X, Y) | Z range over last 60 frames | Largest Z step on exit |
| --- | --- | --- | --- |
| Default 58.73° | 19213.8, −46008.3 | 14.981 | 48.5 |
| Road 80° | 19600.7, −46771.7 | 0.023 | 2.4 |

The disconnected bank rider also climbed a rock during the first drive and rose
135 units in one frame. The evidence rules out network playback as a necessary
cause. It does not establish how an unmodified Skyrim executable would behave.
Keep the small floor correction for a driven horse the same as for other actors.
The wider correction tested on the bank required a stopped movement record.

In `20261220-232254-M3-passenger`, both horses stayed at about −165 through
the passenger's exit. Both grounded controllers were higher, at −128.85 on
the host and −131.10 on the guest. In the final reading after 15 seconds
the guest's reference and model stood at −131.09 while the host's were at
−165.02. Their X and Y differed by less than 0.05. The driver stayed on.

This differs from an early climb. Both capsules already stood on the rock.
After two grounded targets at the same X and Y, a write within half a unit
horizontally that raises the horse more than 16 units (above the recorded
bank sway) keeps the driver's height. The copy keeps its capsule on the
rock. The rule for a climb over 64 units still takes precedence.

## Climbing the rock twice (1.7.104, 2026-12-14)

Compare the horse's root in W1 of `20261214-050732-review` with its position
in the same game's body trace. The driver climbed once at +2.938 s. On the
guest the root rose from −147.1 to −36.5 at +2.875 s. Just over a millisecond
later the reference was back at −152 while the root still read −36.5. The
root dropped 97.8 units at +2.901 s and climbed 94.3 at +2.989 s, after the
driver's higher target arrived. A check that allows 150 ms of network delay
can accept both climbs. Count the extra reversal too.

In IDA, the rigid body callback (79185) sends move-finish through 38322
when flag 0x20000 is clear. The sink (37998) writes the controller position
through 43691 and 19790 **before** it reads the landing flag for fall damage.
`Actor::SetPosition` (37309) with its last argument true moves the controller
and clears that flag (0x80). With false it can update the reference and local
node without touching the controller.

[StepHeight](../../../Code/sync/movement/rules/Motion.cpp) keeps the rendered
horse at the driver's grounded height when a local step climbs more than 64
units above the target within 64 units horizontally. An error that large
already calls for placement. The [movement adapter](../../../Code/adapters/Actors/Movement.cpp)
reports the climb on the current drive target and the main loop moves the
capsule on its next visit. Retiring that goal retires the flag. The rule leaves
unmounted actors alone, and a driven horse's sway of up to 16 units.

A drop counts too when the copy is almost under its path: more than 16 units
below it and within 16 sideways. On 2026-12-20 the host rode over the edge of
the Riverwood rock at -125. The guest's copy came down 5 units to the side, at
-159, and took 0.2 s to climb back. In 925 recorded frames of riding on the
ground only that landing is in this range. A copy behind its driver on a slope
is further back than 16 units.

The copy can stay up there too. In `20261220-111538` and `20261220-091938` the host sat still on the horse at -162. The
guest's copy stood at the same X and Y, 25 and 31 units higher, until the check gave up 15 s later. A copy
16 to 64 units above its path is now placed on it once it has arrived, within half a unit sideways. 16 is above the 14.65
units of sway measured on this bank. Within 16 sideways was wrong: in `20261220-120725` the moving copy was pulled down,
climbed again in the next frame, and shook 10 to 25 units a frame. Riding over a rock it is left to its own controller.

In W1 of `20261214-055606-review` the host climbed once at +2.956 s
and the guest root followed at +3.011 s. The guest root dipped from
−34.2 to −73.4 at +3.061 s and recovered at +3.076 s. The reference
remained at −34.2 in all three body samples. At +3.281 s the root was
−83.3 against a reference of −56.7, another one-frame dip. Two later
samples were about 10 units below the reference on the descent. There was
no logged capsule reset. The [four-frame rock case](../../../Code/tests/games/mount_playback_flows.cpp)
exercises the early climb deterministically. The live run cannot establish
that the new branch caused the single climb.

## A passenger landing inside the horse (1.7.104, 2026-12-14)

Compare M3 of `20261214-022211-review` on `b84daa89d` with the bank above.
The host drove and stayed seated. Both players left the movement keys alone.
Times below use the guest's E press as zero. Compare the `pos` rows for the horse
and the guest in `trace.json` with the guest's pelvis and movement goal in `exit.json`.

| Time | Observed |
| --- | --- |
| +0.194 s | The guest stood up in the graph. The controller was in the air. |
| +0.708 s | The guest landed 127 units lower and 21.4 units from the horse in the horizontal plane. The horse on that game stayed still. |
| +0.900 s | On the host, the guest's copy regained capsule collision beside the horse. Both had layer 30, in groups 1416 and 1417. |
| +0.927 s | The host horse moved 7.3 units. Both actors moved together, away from the copy's goal. |
| +1.033 s | The copy stepped 55.7 units in one frame. The host horse ended 87.8 units from the stop. |
| +1.070 s | The guest's horse began to follow the host's displacement. |

The guest has a proxy controller. Its copy and the horse use simulated capsules.
[Actor movement](actor-movement.md#a-copy-in-furniture-2026-11-05) covers the write back
after the physics step (79185), and [collision groups](dialogue.md) covers the filter
at 78553. Restoring collision inside another capsule allows the solver to move both
actors. Once the reference is over 64 units from its goal, movement playback places
the copy at its goal. The measured displacement is specific to this run.

Treat landing and separation as two events. Ground contact ends the slide so the
copy can stand and collide normally. If the footprints still overlap, exclude only
this copy's capsule and this horse's capsule at 78553 until either moves clear.
Identify the rider by registration and the horse by life. Read their current groups
each frame. This leaves the passenger's own controller under Skyrim's control.

## Standing up on the saddle (1.7.104, 2026-12-14)

In Riverwood `20261214-030655-review`, the host rode as passenger in M7. The
guest got off. At +2.647 s the host's player took `IdleForceDefaultState`.
At +2.661 s it showed sit state 0. By +2.846 s the pelvis was **60.1 units
above its seat** while the reference was down 10.3 units. On the guest the
copy took the same input at +2.789 s and rose 58.4 units. Both had the same
fault. The horse moved less than one unit after the passenger stood.

On a passenger's own Activate in M3 neither game recorded a `HorseExit`
clip for the passenger. The guest recorded refused `PairEnd` and `pairedStop`
at +0.180 s, sit state 0 at +0.186 s, then `JumpFall` at +0.555 s. The
pelvis did not rise. The camera left horse mode at +0.189 s, before falling.
In the character's `0_master` graph, `HorseEnterInstant` leads to
`HorseRider_State`. The normal `HorseExit` leads from there to a pair.
`JumpFall` can switch to the falling state from any state.

Read in IDA on 1.7.104.

- `Actor::Dismount` (37906) checks the rider and sweeps the player's destination.
  On success it interrupts the horse's package, starts ClearMountPosition on
  the horse, puts package 42 on the rider and sets the transition flag and
  deferred kill on both. The package step (39670) calls 38705 with mode 0.
  Asking a passenger to start this package after handback would also change
  the newly free horse.
- `Actor::StopRidingQuick` (38705) reaches `MountInteraction::StopRiding`
  (41531). Mode 2 requests a forced finish. In 40352 the action runs first.
  A force or refusal then sets sit state 0 and calls `Actor::FinishDismount`
  (38696). A force can therefore reset the pose while still at saddle height.
- On a horse, 38696 takes X and Y from a bone but keeps the current reference
  Z. It clears the transition flag on both actors and ends the rider's
  interaction. Detach (41539) can clear the horse's slot. For the local
  player 38696 also calls 40726, which updates the camera (50822 can pop
  the parent state), reloads the saved controls and leaves WarHorseMode.
  A separate exit action is unnecessary for those calls.

[The exit rule](../../../Code/sync/mounts/rules/Dismount.cpp) recognises a local
passenger by a successful quick seat. When the passenger loses that seat, wait
for any dismount flags on rider and horse to clear. The existing three-second
bound on a stalled exit also bounds this wait. Then release the graph and
controller, let readers finish and use the immediate finish from 40352
without its action. A copy already uses this finish on a forced release.
Shutdown, a lost horse and an incomplete seat retain their original cleanup.

Watch only the released player's registration and graph for a lingering
riding pose. The controller can report ground even at saddle height. Give
Skyrim a second to start the fall (M3 took about 0.37 s from standing). If the
pose persists on the ground or in water, ask once for `IdleForceDefaultState`
and log the result. Another interaction, a new graph or three seconds since
release ends the watch. The ledge, swimming and late landing cases are
[offline tests](../../../Code/tests/games/passenger_flows.cpp).

## The first step after the driver gets off (1.7.104, 2026-12-14)

In M7 of `20261214-050228-review` the passenger's pelvis stayed with the
root after direct finish. Both games still saw a 17.4-unit rise. On the host
4.7 units came while seated. On release at +2.686 s both capsule filters
lost bit 0x8000 in the same frame. The passenger's vertical speed went from
−18.5 to +110.6 and controller flag 0x200 appeared. The local copy of the
driver finished getting off 77 ms later. By contrast in M3 the horse already
had collision on, the passenger's speed went from −15.8 to −31.5 and the
flag stayed clear.

Flag 0x200 alone does not establish an upward push. On the bank in M3
of `20261214-055606-review` the flag was set at release and the horse
already had collision. Both speeds were downward (−49.0 and −16.2).
The passenger rose only 0.3 units above the seat.

In 78553 the two layer 30 capsules can take the normal layer table path
with different nonzero groups once both clear 0x8000. The trace cannot say
which body pushed the passenger. Wait for the horse's collision to return
before releasing the local passenger, even if the transition flags cleared
first. The same three-second deadline covers both waits. If only collision
is still missing at that point, finish directly. A missing controller does
not extend the wait. Leave the player's own collision under Skyrim's control.
If a reader still holds the saddle on the release frame, keep the original
deadline until the reader is gone.

In `20261214-055344-review` and `20261214-060231-review` the horse turned
solid one frame before the passenger on the host. In the latter it happened
at +2.658 s. The passenger left at +2.674 s with vertical speed −18.7, then
−36.9 on the next step. The driver copy reached sit 0 at +2.774 s. The
passenger's highest point was 4.9 units above the seat during the driver's
clip. In both runs flag 0x200 stayed clear on release and no forced pose
reset was logged. The earlier upward kick did not recur.
