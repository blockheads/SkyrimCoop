# Mounts

How a ride starts and ends in the engine (1.7.104, read in IDA 2026-11-17 unless marked measured or inferred; the
branch journal `docs/re/journal/1.7.104/agent-horse-riding.tsv` records each read), and where the co-op code hooks it. Design: `docs/design/party-travel.md` ("A ridden horse"), `docs/design/copy-contract.md` ("Player mounts").

## Getting on

```
Actor::InitiateMountPackage (37905)            hooked: MountEvent (an own rider) -> a ride's HoldRequest, once started
  returns false for a refusal and for the at-once attach; true for the package
  mount null -> the rider's ExtraHorse (0x7B, 12033), else FindNearbyFreeHorse (38045)
  Character::CanRide (38706) gates: false with the rider in midair or getting on or off; with the mount flying, dead,
    about to be killed or ridden; past 3000 units; or with the player's 0xBEC bit 0x40
  low-process rider: MountInteraction (40345) attached at once (41532), no package   <- Actor::PutOnMount does this
  else: mount package (type 41), flags2 kGettingOnOffMount (8) on both, deferred kill on both
the clip: PairedStopHandler (42868, sit state 2 -> 3); MountDismountEndHandler (42881) clears kGettingOnOffMount
```

`Actor::MountHorseAtOnce` (37904) is the same at-once link for the rider's own horse.

## Getting off: every path ends at RefrInteraction::Detach (41539)

```
Actor::Dismount (37906)                         the player's activate, Papyrus, the console, get-up package
  refuses: not on a mount, kGettingOnOffMount set, midair / bInJumpState, the player with no clear spot
  low process: EndMountInteraction (41535) at once
  else: dismount package (type 42), mount's ClearMountPosition (37907), kGettingOnOffMount + deferred kill on both
  -> returns true: the ride has NOT ended yet
the HorseExit clip -> StopMountCameraHandler -> Actor::FinishDismount (38696)
  rider placed beside the mount, flags cleared, EndMountInteraction (41535) -> Detach (41539)

StopRidingQuick (38705, a mode)                 no Dismount, no package, no kGettingOnOffMount
  mode 2: PayFine (40659), GoToPrison (40655), QueueJailSentenceTravel (40656), FinishLoadGame (40542),
          Main 36581, 40445, AIProcess::UpdateLowMountRider (39174), our refused ride
  mode 0: AIProcess::DismountProcedureStep (39670), Dismount's package
  -> MountInteraction::StopRiding (41531): sit state wants-to-stand, then PlayExitOrFinish (40352):
     ActionActivate rider->mount (HorseExit + the mount's pa_HorseExit)
     mode 0: the clip ends it (FinishDismount as above); refused: sit state 0, FinishDismount at once
     modes 1, 2 force the finish: sit state 0, FinishDismount (38696) -> Detach at once, the clip only shown
Predestroy, GarbageCollector::Add -> EndMountInteraction (41535) -> Detach
```

`SetSitSleepState` (39912) to 0 or 3 for a rider only clears `kGettingOnOffMount` on both; it does not end the
interaction. `ChairFurnitureExitHandler` (42835) sets sit state 0 (a copy's replayed getting off).

**Hooked:** `RefrInteraction::Detach` (41539, `HookDetachInteraction`): an own rider's ride ended, by any path above
(`DismountEvent` with its mount) -> `DismountRequest` and the horse's give-back, the host takes the horse. Until 2026-11-17 the hand-back hooked
`Actor::Dismount`, which only starts a dismount: the horse went back mid-clip, and a fine, jail or load (no Dismount)
left it the guest's ("The guest's ride ends with the horse still the guest's", bugs.md).

Measured 2026-12-05 (`guest-rides-across-border`, 3 of 3): the give-back reaches the host a moment after the guest's
rider is off. A host console `disable` on the horse before that disables its copy, and a temporary copy released is
deleted (`CharacterService::ReleaseCharacter`), so the flow's `markfordelete` found no reference. The cleanup waits
for the horse to be the host's first.

**A mounted Forward rides where the mount camera looks** (measured 2026-12-05 on the guest: camera yaw 96, the horse
went to 134 in 2 s, turning toward it). `HorseCameraState::UpdateRotation` (50771, read) keeps the camera's world yaw
as the horse turns (`freeRotation.x` +0xD4 takes the heading change since +0xEC), so a console `setangle` on the horse
or player leaves the camera where it was: the flow's rides went to the mount's old 212 and stopped at a rock, short of
the border. `HandleLookInput` (50770, read) adds mouse X to `freeRotation.x`; the harness's `act` turn steers by the
mount camera's yaw on horseback (`EngineCalls::PlayerAngles`). Which call turns the horse toward the camera is not read.

## Activating a horse

```
ActivateHandler (42420) -> PlayerCharacter::ActivatePickRef (40548)
  the crosshair's ref; only with none, a rider's own mount
  -> TESObjectREFR::ActivateRef -> Character::ActivateMount (37864, activator, target a mount)
       riding it          -> Dismount (37906)
       free               -> InitiateMountPackage (37905)
       ridden by another  -> nothing
```

- The press acts on release, and does nothing at all while any menu's show message waits in the UI queue (82168).
- A rider aiming at an NPC or another player activates that, and stays on: a scenario's rider looks clear first
  (`get_off`).
- A copy runs no mount or dismount package, so `InitiateMountPackage` or `Dismount` on a copy leaves
  `kGettingOnOffMount` set on it (37462 `SetGettingOnOffMount`: every other caller clears it). Until 2026-11-17 a
  player's activation of a host horse went to the host as an NPC activation, whose replay did exactly that on the
  host's copy of that player (`horse-passes-between-riders`). A mount's activation is not sent now: the ride goes as
  `MountRequest`.

## A dismount too soon after getting on

```
the dismount package's step (AIProcess::DismountProcedureStep, 39670)
  -> StopRidingQuick(rider, 0) -> StopRiding (41531) -> MountInteraction::PlayExitOrFinish (40352)
       ActionActivate rider->mount: HorseExit + the mount's pa_HorseExit
       refused (or forced): sit state 0, FinishDismount (38696) at once
```

Measured 2026-11-17, with no session too: a dismount within ~0.1 s of the rider's sit state 3, while the mount's own
`pa_HorseEnter` half still runs (its `bIsSynced` on), is refused this way. The rider is off with no exit clip, its
graph left in its riding pose: its body reads crouched (pelvis at its feet). A scenario's rider gets off only once the
horse's half is over too.

A passenger's own Activate always ends this way: its quick seat has no exit clip. Its capsule then stands over the
horse's and over the rider still seated there. Where the saddle lies 16 to 24 units from the horse's reference (the
plains slope, most `native-mounts` films) it slides off within 0.7 to 1.4 s. On flat ground the saddle is 2 to 7 units
from it, and in 5 of 6 `native-mounted-join` films before 2026-12-20 it rested on the horse's back and came down over
2 to 8 s. With no fall there is no `JumpFall`, so the riding pose stayed on every game (20261217-013715,
20261220-123817).

What holds it (probe 20261220-141431, the guest got off behind the seated host; rays from `BodyTerrain`):

```
the guest's capsule        layer 30, group 1445 (its own)
the horse's capsule        layer 30, group 1443
the horse's 27 bones       layer 8,  group 1443
the host copy's capsule    layer 30 | 0x8000, group 1444 (off while it sits)
the host copy's 18 bones   layer 33, group 1443 (the HORSE's), keyframed, 80 to 182 units over the ground
```

- `AIProcess::EnterFurnitureCollision` (40063) keyframes a sitting actor's own bodies, puts them on layer 33
  (`L_BIPED_NO_CC`) and adds them to the world. On a mount (the furniture is a form of type 62) their group is the
  mount's (0x14072B55A). `AIProcess::SetSitSleepState` (39912) puts them back on layer 8 when it leaves. A copy's bodies
  follow its owner's layer.
- Skyrim.esm's collision layers (`COLL`): `L_CHARCONTROLLER` (30) lists layer 33, and 33 lists 30. `L_BIPED` (8) does
  not list 30. So a capsule in another group stands on a seated rider's bones, and never on a walking actor's.
- The player's capsule is a shape phantom. `addOverlappingCollidable` (61545, 61668) keeps whatever the broadphase
  hands it and asks no filter itself, and the casts walk that list. A changed answer at 78553 reaches the list only
  through `hkpWorld::updateCollisionFilterOnPhantom` (61323), which `bhkWorldObject::UpdateCollisionFilter` (77794)
  calls for anything that is not an entity (77925).

So `3a406b498`, which exempted the passenger's capsule from the horse's capsule only, left the seated rider's layer-33
bones under it, and nothing filtered the phantom again after the exemption began (20261220-132953: `passes_horse`
true, rested 2 s). Which of the two held it in that run was not separated.

Now, from the detach until the passenger's footprint is clear of the horse's (`DecideOverlaps`, `seats`):

- its capsule passes the horse's capsule and every layer-33 body in the horse's group (`PassesThrough`),
- its own game filters its capsule again when that starts, changes and ends (`LandingChanged`, `Actor::RefilterCapsule`
  through 77794), and
- the pose reset (`IdleForceDefaultState`, for a riding pose no `JumpFall` replaced) waits a second, then for
  ground or water under it (`DecideLanding`). It has dropped clear of the horse by then. Standing up lifts the pelvis about 85 units over where it sat (20261220-141431: 39 over the seat
  with the feet 46 down; 20261220-131450: 60 over).

With all three (20261220-143157, the guest behind the seated host on flat ground): standing in the graph at +0.18 s,
129 units down by +0.68 s, 0.2 units over its seat at most, the horse 0.1 units moved.

## A copy rider's ride ends with its owner's

- Its owner played the exit clip: the copy replays `HorseExit` (sit state 4) and its clip's own exit event unlinks it,
  a moment after its owner's `Detach` (the guest's horse copy still read ridden after the host was off, 2026-11-17).
  Until then that game's player's Activate on the horse does nothing (37864).
- Its owner got off with no exit clip (above): no `HorseExit` reaches the copy, which would stay seated (sit state 3)
  for good. On `NotifyDismount` a copy rider still seated is taken off as 40352 does (sit state 0, `FinishDismount`);
  one getting off already is left to its clip (`IActorBridge::ActorEndRide`).
- Its bones go back only through 39912 with sit state 0 from a nonzero state: `ChairFurnitureExitHandler` (42835) calls
  it at process level 1 or lower and only from sit states 1 to 4, and plain-writes 0 above that level. Replay also
  writes the copy's sit flags from its owner's graph variables on a graph job. When the owner stood first, replay's 0
  landed before the copy's exit event, 42835 did nothing, and the copy's bodies stayed on layer 33 in the horse's
  group. On the guest the host's copy then slid 25-35 units a frame off its owner's position and snapped back, about
  9 times a second for up to 12 s (native-mounted-join, M4, 20261219-192117).
  `Riding::LeaveSaddle` marks a copy it finishes at sit 4 (`CopyExits`). While the copy is near, in the same cell and
  replay asks for 0, replay keeps the sit (`DecideSitWrite`). The next main-thread frame then calls 39912 with 0 (no
  furniture, marker -1, `Actor::LeaveSeatNow`) only for the same key, cell and sit (`FinishesExit`). A nonzero
  replay other than the shown sit (a new seat; its owner's own 4 keeps the wait), a native exit first, another cell, a far copy or a changed key, model or life drops the mark.
  Tests: GameTests `[copy-exit]`, UnitTests `[copy-exit]`.

## A horse taken back mid-pair

Read in IDA 2026-11-18 unless marked measured; the branch journal `docs/re/journal/1.7.104/agent-horse-riding-copy.tsv`.

```
the mount package's step (AIProcess::MountProcedureStep 39669; the same in AIProcess::UpdateHighProcessAI 39637's mount case)
  Actor::TryStartMountInteraction (38704): a ridden mount refuses, else a new MountInteraction
    RefrInteraction::StartWithActivate (41530): the rider's sit state set, ActionActivate rider->mount
      refused by a graph (2): nothing attached; else AttachToRider (41540)
  refused: kGettingOnOffMount cleared on both, then InitiateMountPackage (37905) again; the next update retries
```

- Measured (duo, `horse-passes-between-riders`): a guest's ride ends and the host takes its horse back
  (`NotifyDismount`) while the horse copy still replays the guest's `pa_HorseExit` pair. Its stream's `PairEnd`
  comes later and is lost once the horse is the host's, so the host's horse stays in the pair (`bIsSynced` on). The
  host's next get-on is refused until the refusal's own `PairEnd` and the blend out of it: five tries in 0.3 s, each
  one a 37905, so our hook sends a `MountRequest` and the guest gets a `NotifyMount` each time.
- Measured: between those tries the host's player reads sit state 4. Its copy on the guest replays that, and a linked
  copy at 4 is taken off (`FinishDismount`, above). The try that finally starts calls no 37905 again, so no
  `NotifyMount` re-links the copy. It plays `HorseEnter` and sits (sit state 3) with no link: not riding, the horse
  copy not ridden, and the copy's `pa_HorseExit` is refused later.
- The first fix (2026-11-18) sent the horse `PairEnd` by hand on the host (`ActorEndMountPair`); replaced by the
  section below, which found why the stream's `PairEnd` never came. Not handled (inferred): a get-on the engine
  refuses for another reason still links and then takes off a copy the same way.

## A horse handed back between pairs (one-simulator.md piece 4a, 2026-11-19)

Measured on the duo (`horse-passes-between-riders`, `anim_trace` of the horse on both games, `bIsSynced`), with
`BGSSynchronizedAnimationInstance::Deactivate` (32797) read in IDA:

```
rider's game, one engine frame N
  the exit pair's instance ends: Deactivate (32797) sends the horse PairEnd    (input from 54F342)
  then RefrInteraction::Detach (41539): our DismountEvent                       (2 ms later, same frame)
  at our handler (frame N+1): the horse in no instance (32808), bIsSynced still on (blends out ~190 ms later)
the horse's copy on another game
  PairEnd only from its owner's graph stream: an event op, due with the owner's NEXT update (GraphReplayer::Feed)
  plays ~100-200 ms behind (CopyPlayback)
```

- Why the host's horse stayed synced (the bug above): the rider's game sends its graph ops once a round (~50 ms,
  `SendGraphStream`); its `NotifyDismount` came back in a few ms and giving the horse up dropped the unsent ops,
  `PairEnd` among them. The host's copy replayed the guest's ops up to 57 ms before the `Detach`, then nothing.
- Built: the rider's game hands the horse back once its next graph update after the `Detach` is recorded
  (`HoldService::TryEnd`, `GraphStreams::Updates`), sending its ops first; the hold's end carries that update's
  tick (`HoldEndRequest`'s `Left`, `HostHolds`; one message for the whole hold since 2026-12-09). The host's game waits until its copy has run every op through that
  tick (`GraphReplayer::DoneThrough`, `ReplayState::TakesOverMount`, `HoldService`'s take-over), then takes it. The
  host's `PairEnd` by hand is gone. Since 2026-11-20 this is every claim's give-back (a kill move's partner too):
  a ride is an action claim on its horse (`HoldRequest`, `HostCharacters`' ride rule), first rider wins.
- Measured with it: taken 235 ms after the hand-back, the host's next get-on accepted at the first try (one
  `MountRequest`, against five before).
- **A retried get-on since 2026-12-09:** each 37905 after the first is told by the rider's game as `MountRequest`
  (it holds the ride already), which the host passes on to the other games as `NotifyMount` (`HostRides::OnMount`):
  the copy taken off between tries is seated again. The ride's hold is asked for once. Open: why the copy is taken
  off at all (`docs/bugs.md`, "A rider's copy is unseated between tries of a get-on").
- **Since 2026-12-09 there is no hand-back** (`hold-parts.md`): a ride's hold ends like any hold. The rider's game
  sends `DismountRequest` with where it left the horse, then drops its hold (its unsent graph ops go first); the
  host's game takes the horse as the hold ends (`HoldService::Move`), and at `NotifyDismount` puts it where its rider
  left it and sends the `PairEnd` its copy never played (`ActorEndMountPair`, `MountService::OnNotifyDismount`).
  Both waits above are gone. Covered by the GameTests flows `[hand-back]` and the mounted fast travel; not yet rerun
  in Skyrim.
- **A hold is never passed on** (2026-12-09): the first rider holds the horse; a passenger has no hold and gets off
  with its driver (`MountService::OnNotifyDismount`). The paragraph below is how driving on worked until then.
- **Not for a passenger who drives on** (measured, `party-shares-a-horse`): taken the same way, after its copy ran the
  old driver's `PairEnd` from the stream (`bIsSynced` off 200 ms later), the new driver's horse did not steer, nor after
  the harness's `take_reins` (slot, 40725, `EvaluatePackage`, `PairEnd`). Taken at once without a `PairEnd` it stayed in
  the pair and did not steer either. Taken at once with `PairEnd` by hand (`PlayerTakeReins`, `KeepDriverOn`), as
  before, it steers (3 of 3). That stays. No passenger trace read the old driver's instance at the handover; observed
  only: the new driver's horse graph ran the old driver's whole `pa_HorseExit` half, then did not steer. Why is not
  read (inferred: its graph left riderless by the exit, which the new driver's seat never sets again).
- The rider-side wait for the instance's end that piece 4's plan proposed (a `Deactivate` hook) is not needed: the
  instance is gone at every measured `Detach` (6 of 6 rides).
- `bIsSynced` is no signal for "the pair ended": it outlasts the clip on the owner too.

## A horse a guest rides through a trip (measured 2026-12-20)

A ridden horse travels with its rider on the rider's game only. The host's own horse stays where it stood and unloads:
no model, so no graph and registration 0 (`Riding::Publish`). When the guest gets off there, the host is the writer again
with the guest's last place still to apply. `DecideStep` refused every key with no registration, and `Capture` reports
nothing while a placement is pending, so the horse stayed in two places for good (`party-buys-horse-host`, the bought
horse left standing in QASmoke on the guest). Now the host moves its own unloaded horse there. A persistent reference off
the loaded grid has a position and no cell: one already at the place is left alone. GameTests "The host's unloaded horse
comes to where its guest rode it".

## A ridden horse's copy in the air and at its landing (1.7.104, 2026-12-22)

A horse's capsule is long, so it has to lean with the ground. Two things turn it, both into the controller's pitch and
roll (+0x24C, +0x250), and the drawn body leans with them (`Actor::UpdateActor3DPosition`, 37995):

```
Actor::Move (37507) -> CharacterStep (78275) -> UpdateTilt (80138), in any state
    the ground's height at the capsule's two ends, clamped at 47 degrees, about 10% nearer each frame
    a point without a contact looks 2.5 Havok units (175) down (80143), so a falling horse leans before it lands
applyFootIKErrorFeedback (43690), only on the ground (state 0)
    the lean the graph's foot placement asks for
```

A placement (`Actor::SetPosition(.., true)`, 37309, then 79193) moves the rigid body at once with no sweep and zeroes its
velocity. It changes neither the lean nor the state: only a step can take the controller off the ground.

We placed a horse whose driver was in the air and gave it no step. Its controller stayed on the ground, and 43690 bent it
to whatever its feet found. Measured in `native-mounts-bank` (`20261222-114844`, W1), at the landing on the slope:

- The driver's horse: state 2 all the way, pitch +7.4 degrees, then down to -5.7 as the slope came near.
- The copy: state 0 all the way, pitch +9.7. Its end stood in the slope, and the contact solver threw it out at its cap
  of 50 m/s (79188): 79 units up in one frame, then again after each placement.

Now the copy is placed and also takes Skyrim's step in the air. It leaves the ground with its driver, leans as the
driver's did (-5.7 against -4.3) and lands by itself. The horse was not thrown in any of nine rides. What we had built
against the throw is gone: this game's ground under the capsule, and a placement for a copy that bounced. The step is an
adapter's, so its test is W1 of `native-mounts-bank`. The fake steps every goal it gets.

The reference still keeps the driver's height in the air. A copy held on the rock for a few frames, because its driver's
jump started a new path, does stand on the ground there, and 43690 then lowers it by up to 35 units.

A horse nobody rides is still only placed in the air (`DecideStep`). Its copy was not thrown in the one run that filmed it
(`20261223-150133`, L2): the host's horse ran off the same rock and was in state 2 for 0.4 s, 92 units down. The copy
stayed in state 0 and came down on the same path. In the whole run it was never more than 9.8 units above the host's horse
(thrown copies: 34 to 52). The games ran at about 60 ms a frame there, the thrown ones at 18 to 23.

## A low-process mount gets its rider off

`AIProcess::UpdateLowMountRider` (39174): a mount with no middle-high data that carries a rider of process level 0 or 1
gets it off through `StopRidingQuick(rider, 2)`. Inferred, not measured: a copy horse dropped to low process under a
high-process rider copy would lose its rider this way, a copy standing while its owner rides.

## A ride the host refuses

Two players getting on one horse within a round trip: the ride's claim (`HostRides`, first rider wins) refuses the
second, and that game's player gets off by `StopRidingQuick` (38705, mode 2, as PayFine).
Read: mode 2 forces 40352's finish, so the ride ends (Detach) inside the call, whatever the exit action did.

A refusal mid get-on (read in IDA and measured on the duo, 2026-12-06, `two-players-race-for-horse`):

```
the guest's Activate (on the key's release) -> 37905: mount package, kGettingOnOffMount on rider and mount
  MountProcedureStep 39669: links (TryStartMountInteraction 38704) once QReadyToMount (middleHigh+0x32E)
  the get-on clip: PairedStopHandler 42868 (sit state 3), MountDismountEndHandler 42881 (flag cleared)
the refusal, 23-40 ms after the activation (loopback): the player linked, its clip just started
  StopRidingQuick 38705 (only for a linked rider: IsOnMount) -> StopRiding 41531 -> 40352
    ActionActivate: the idle tree picks IdleForceDefaultState, the graph refuses it (logged)
    mode 2 forces the finish: sit state 0, FinishDismount, Detach; the graph stays in its get-on
```

- Measured: 3 of 3 runs on loopback; twice the guest's player stood crouched (pelvis 0 above its feet) on both
  games, once its Activate landed after the host's ride reached it and it boarded as a passenger (a correct outcome).
- A player's own get-off never ends a ride mid get-on: Dismount 37906 refuses while kGettingOnOffMount is set (read).
  The forced stops (38705's callers above: a fine, jail, a load) skip that gate; whether they can land mid get-on is
  not read. So a ride the host refuses or ends now waits for the get-on's end (`MountService::EndRefusedRide`, checked
  each frame while one waits; also `OnNotifyDismount`'s ride this game could not take): the loser gets on, then off,
  and stands. A rider never linked (refused before 39669 linked it) has nothing to stop.
- Measured (duo, 150 ms line, 2026-12-06): the flag alone is not enough. 42881 clears it while the rider's own pair clip
  still runs (the graph's `bIsSynced` true, sit state 3, `bIsRiding` true); stopped then, 40352's exit is refused the
  same way and the player stays crouched (3 of 3 runs). So the wait also covers the rider's pair clip (`bIsSynced`,
  `Actor::InPairClip`): `IsPlayerGettingOnOffMount` is the flag or that clip. Not the mount's: the horse copy's
  `bIsSynced` follows the host's own ride and stayed on (a refused ride that never ended, 1 of 3). Not read: which condition of
  the idle tree or the graph refuses 40352's ActionActivate while the clip runs; measured only that it is refused while
  `bIsSynced` is on and taken (as `IdleForceDefaultState`) once it is off.
- The stop after the get-on (40352, mode 2): ActionActivate goes through as `IdleForceDefaultState` with sit state 4,
  then sit state 0 is forced with no action, FinishDismount (38696, read: places the rider, clears the flag, ends the
  interaction 41535) and Detach. Measured: the host's copy of the loser (on its stream, not held: `graph_stream`'s
  `held`) took the action's 4 and kept it (1 of 3); a copy on its stream takes no sync point (`GraphStreams::Load`), so
  nothing carried the 0. Built: the actor-state record carries the owner's sit state, and a copy on its stream takes its
  owner's 0 at the record's frame (`ActorStateRules::StandsWithOwner`); every other sit state stays its actions' and
  handlers'.
- Held instead (2 of 13 runs, read in the code): on the host the guest's get-on pairs with the host's own horse, so
  `AnimationSystem` holds the copy off its stream (`HoldUntilPoint`). It replays the stop's `IdleForceDefaultState`
  and takes 4, and `CopyOwnBody` keeps a copy at 4 held for an exit clip that never comes; the record waited for its
  stream (`WaitsToStand`), so neither moved. Built: a held copy at 4 with no mount or furniture left takes its owner's 0
  from the record (`StandsWithOwner`'s `aLeftAll`), and is then out of its own body.
- The winner's copy linked onto the horse while our player's get-on still runs breaks that get-on for good. Read:
  `PutOnMount` builds a MountInteraction and attaches it to the horse (41532 → `RefrInteraction_AttachToRef`); a horse
  already holding one has the old detached first (`RefrInteraction_Detach`: its rider's ExtraInteraction cleared, both
  handles invalidated). Measured (1 of 7): the host's ride heard mid get-on, the guest's player stayed riding at sit
  state 3 with `bIsSynced` on, the refusal's stop never came. The other way round too (1 of 6): the host's ride came
  1.6 s after the guest's Activate, while its player still walked to the saddle (37905's flag on, 39669 not linked
  yet); the copy linked first, our player's link then replaced it on the horse and its get-on never ended. Built:
  `OnNotifyMount` holds the copy's link (`m_heldRides`, `HoldsRideOn`) while our player (not a passenger) has its own
  ride on that horse unanswered (its ride's lease, `RiddenMount`), refused and not over (`m_refusedRide`), or is on it, and links it
  once none holds. The fake walks to the saddle too (`ApproachFrames`). Seen on the duo: held unlinked, the copy
  stepped toward its owner's saddle with its capsule colliding and shoved the horse; a held copy now counts as getting
  on (`MountService::RideHeld` into `ReplayState::GettingOnMount`) and collides with nothing, as a linked one does.
- The horse copy's half is gone in any refused ride (read in `GraphStreamHooks::HookSendEvent`): the claim refused,
  the horse stays a copy on its stream, which drops its own graph's events, and a mount get-on is in no
  synchronized-animation instance that would hold it off (32808 false for rider and mount all through it, measured).
  So the pair's end, and the `PairEnd` it sends each half (Deactivate 32797), may never reach our player: seen 3 of 20
  runs after a long approach (the host's word 1.5-2.4 s after Activate), the player at sit state 3 with `bIsSynced`
  on for good. Usually the rider's clip ends by itself. Built: once 42881 clears the flag, a refused ride sends our
  player that `PairEnd` (`PlayerEndsMountPair`), then stops the ride when its clip is over.
- The scenario delays the line 150 ms each way (`line_delay`, now also on the duo namespace's loopback for the game's
  port, where both games meet): the host's own ride always reaches the host first and the guest's is refused. On
  loopback either player could win, or the guest board as a passenger (the host's ride heard first: seen 1 of 3).
  Measured too, on loopback: a refusal whose rider never linked (the host's copy on the horse copy first, 38704
  refusing a ridden mount): the guest stands where it was, nothing to stop.

## No room to get off (2026-11-23, `agent/horse-mount-guest`)

Read in IDA unless marked measured; the branch journal `docs/re/journal/1.7.104/agent-horse-mount-guest.tsv`.

```
Character::ActivateMount (37864), riding it
  the mount's kMountPointClear (flags2 0x4)?  no -> the mount's ClearMountPosition package (37907), still riding
  yes -> Actor::Dismount (37906)
           refuses: not on a mount, kGettingOnOffMount, midair, bInJumpState
           the player: AIProcess::SetDismountPoint (39933: beside the mount, its record's offset, its facing)
             controller sweep there (bhkCharacterController::TryMoveTo, flag 1); blocked -> a menu sound, still riding
kMountPointClear: Actor::UpdateMovement (37350) on the mount, only while unset: set when nobody rides it, or when the
  rider's controller fits at GetDismountPoint (39932) and 25 units on; Actor::UpdateMountPointClear (37461) the same
```

- Measured: the Whiterun stable's bought horse walks into its stall (`PlayerHorseReturnToStable` 98454, until a
  player's game takes it as last ridden: `IsPlayersLastRiddenMount` 21588 on each game's own player). Seated there
  (18685, -11150, facing 274), Activate refused the dismount with `kMountPointClear` set, so 37906's own sweep was
  blocked: for the guest (3 of 4 runs), for the host at that pose, and in a game with no session at that pose
  (`vanilla_start plugin=true`). Ridden forward 150 units, every rider got off. Vanilla, not a sync bug.
- It looked guest-only: the host's first ride makes the horse its last ridden (`PlayerHorseStayPut` 9845C), so later
  host rides start outside the stall; a guest's ride leaves the host's horse walking back in.
- So a get-off inside the shed does nothing, as in single player; ride out first. `party-buys-horse-host` does
  (300 units along a bearing its rays clear at the horse's knee and chest height, then off): when its two flows merged (2026-12-02) the guest's get-off
  moved into the stall and failed 2 of 3 runs of the 2026-12-06 audit, the guest seated at (18600, -11157).

## Runs behind the mounted join tests

- 20261220-161903: the join's follow ran natively with the input open and no gate on it. Its completion was lost and the guest
  stood until the next follow, 15 s later.
- 192117: replay's 0 came before 42835, which found no sit. The bones stayed on the horse's layer, and the copy was pushed off
  its owner and back for 12 s.
