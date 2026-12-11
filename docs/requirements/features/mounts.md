# Mounts

Riding: getting on and off a horse, who drives it, a second player riding with the driver, and what becomes of the
horse when the ride ends.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Every game shows who rides what:** a player driving, a passenger riding with it, an NPC on its horse.
- **The driver steers the horse, and every game shows where it goes**
  ([the same on every game](../general/same-on-every-game.md) R4), across a cell border too.
- **Getting on a free horse happens at once** ([own game first](../general/own-game-first.md) R1).
- **One player drives a horse at a time** ([own game first](../general/own-game-first.md) R4).
- **A joiner finds riders already seated** ([arriving later](../general/arriving-later.md) R2, R3): the driver and
  any passenger, with no get-on shown.
- **Rider and horse move together** ([close enough](../general/close-enough.md) R6), and getting on and off is as
  smooth as in Skyrim alone (its R2).
- **Getting on and off play in full on every game** ([animation](animation.md)), also when the ride has already
  ended by the time a watching game shows the get-off ([once](../general/once.md) R1).
- **When a rider leaves the session, its character is gone from the horse** ([session](session.md) R4), however it
  left (a quit, a crash, a lost connection). The horse is not left ridden by nobody: a passenger takes over
  (R3, **new**), or else the horse is free for anyone.
- **Players on one horse do not hit each other** ([between players](../party/between-players.md) R2).
- **A bought horse is every player's to ride** ([the party's](../party/the-partys.md) R8), and its price is a
  [party payment](../party/party-payment.md) (**new**). Taking a horse nobody in the party owns is theft, as in
  Skyrim, on the party's bounty ([the party's](../party/the-partys.md) R6).
- **With nobody riding it, a horse is an NPC like any other** ([actors](actors.md), [movement](movement.md)). The
  party's travel itself is [travel](travel.md)'s.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. When a ride ends, the horse does what Skyrim's horse does.** However the ride ends, the horse is where its
  rider got off, on every game, and from there it behaves as in Skyrim. It does not jump to somewhere else.
- **R2. Other players can ride with the driver.** A horse another player is driving shows the Ride prompt, and
  Activate seats the player on it with the driver; it makes no difference which of them is the host's player. Not
  with an NPC rider. Any number of players can ride with one driver. Only the driver steers, and a passenger goes
  where the horse goes. A passenger is seated at once, with no climbing animation, and the characters sit in the
  same place and clip into each other: both accepted for now.
- **R3. Riders drive in the order they got on.** **New.** The first on drives. A passenger gets off when it likes,
  and the others ride on. When the driver gets off, leaves or dies, the rider who got on next becomes the driver
  and the horse rides on with whoever is still on it.
- **R4. Horses travel as Skyrim has them travel.** A ridden horse arrives where its rider arrives, on every game:
  not left behind, and not shown in both places. Its riders arrive as Skyrim has its player arrive from that
  travel. On a fast travel each player's last ridden horse comes along, as Skyrim brings its player's; a horse two
  players last rode comes once (**new**).
- **R5. The riders are hit as one.** **New.** They sit in the same place on the horse, so a blow that reaches one
  of them reaches every rider on it, and each takes it. When the horse dies, every rider falls off.
- **R6. A summoned horse is ridden like any other.** **New.** Any player can drive it or ride with its driver,
  whoever summoned it.

Out of scope for now: a passenger fighting from the horse (it need not draw, swing, shoot or cast; the driver
fights with weapons only, as in Skyrim); mounts other than a horse (a tamed dragon).

Checked by: who rides what `GameTests "[mounts]"` (the host rides, and both guests show it), `HostAuthorityTests
"[Characters]"` (the Mounts cases: an NPC on its horse reaches the others), on the duo `host-rides-horse`,
`guest-rides-host-horse` (the rider and the horse compared while riding); the driver steering `GameTests
"[mounts]"`, `"[copies][guest-own-npc][mounts]"`, `HostAuthorityTests "[Characters]"`, on the duo
`guest-rides-host-horse`, `guest-rides-across-border`, and for a trap the horse steps in `GameTests
"[traps][mounts]"`, `HostAuthorityTests "[traps]"`, `UnitTests "[TrapRules]"`, on the duo `guest-horse-in-trap`
(fails today, an open bug); one driver `GameTests "[mounts][one-rider]"`, `"[mounts][holds]"`, `HostAuthorityTests
"[Characters][mounts]"`, on the duo `two-players-race-for-horse`; arriving later `GameTests "[mounts][late-ride]"`,
`"[mounts][passengers][late-ride]"`, `HostAuthorityTests "[Characters][mounts]"`, `"[Characters][passengers]"`;
together and smooth `GameTests "[animation][replay-start][pair-stream]"`, `UnitTests "[replay][passengers]"`,
`"[copy-step]"`, on the duo `party-shares-a-horse` (no jump but one to the saddle, no rest pose, every rider within
80 units of the horse after a drive); the get-off played whole `GameTests "[mounts][riders][hand-back]"`, `UnitTests
"[replay][graph-stream]"`; players on one horse `UnitTests "[HitRules]"`, `GameTests
"[mounts][passengers][friendly-fire]"`, on the duo `riders-hit-through-each-other`; a bought horse `GameTests
"[world][ownership]"`, `"[names][mounts]"`, on the duo `party-buys-horse-host` (the guest rides it with no bounty).
R1 `GameTests "[mounts]"` (the get-off and the lost connection), `"[mounts][ride-end]"` (the get-off's end, a fine,
a load), `"[mounts][riders]"`, `"[mounts][ride-end][riders]"` (the next rider at once), `"[mounts][holds]"`,
`HostAuthorityTests "[Characters]"` (getting off, a rider leaving), `"[Characters][mounts]"` (a rider's character
removed), on the duo `guest-rides-host-horse`, `host-rides-horse`, `guest-rides-across-border`,
`mounted-guest-leaves`; R2 `GameTests "[mounts][passengers]"` (the refused flows too), `HostAuthorityTests
"[Characters][passengers]"`, on the duo `party-shares-a-horse` (the prompt, seated on both games, the host driving
both); R3 `GameTests "[mounts][passengers]"` (a passenger gets off, the driver gets off, both at once, the host
riding with a guest who drives), `HostAuthorityTests "[Characters][passengers]"` (the driver getting off and the
driver leaving), on the duo `party-shares-a-horse`, all of which have today's rule, not this one: when the driver
gets off, the passenger is put off too and nobody takes over; R4 `GameTests "[mounts]"` (the host travels while the
guest rides, who arrives standing beside its horse), on the duo `party-travel-mounted-guest`; R5 and R6 nothing: not
built, and `GameTests "[mounts][holds]"` has another player's get-on of the host's summoned horse refused.

Nothing checks: a rider's death, or its horse dying under it; a fine, jail or the host's load ending a ride in
Skyrim; that the horse stands where its rider left it, beyond the scenarios' end comparison and the cell it is in
after a travel (R1); on the duo, a guest driving with the host as passenger, a passenger getting off by itself, or
the driver leaving with one aboard; anywhere, two passengers at once, or a passenger taking over (R2, R3); a
passenger when the party travels, a rider's own fast travel, or each player's last ridden horse coming along (R4:
today only a horse being ridden travels); a passenger with a weapon or a spell (today it can neither draw, swing,
shoot nor cast); a ride joined into on the duo; a horse taken that no player owns, or a horse a guest buys; a
summoned horse in Skyrim.
Open in `docs/bugs.md`: a guest's horse in a trap not on the host's game (`guest-horse-in-trap`); a rider or a horse
jumping 50 to 67 units in a frame at a get-on, about 1 run in 5 of `party-shares-a-horse`; a rider taken off its
horse on a watching game between Skyrim's tries of a get-on; a trap's hit on a horse whose rider just got off
landing on no game (read, not measured); a guest's crash at the next load after a failed get-on;
`party-buys-horse-host` failing by where the stable's horse stands.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Skyrim's horse has one rider.** A mount holds one interaction: `ExtraDataList::SetInteractionData` 12074
  adds a rider's only when the mount has none, and a rider's end (`RefrInteraction::Detach` 41539) empties it
  whichever rider it names. Both ways onto a horse ask `Actor::IsMountBeingRidden` 38303, which is only whether
  that interaction exists: the activation (`Character::ActivateMount` 37864) does nothing on a horse another rides,
  and `Character::CanRide` 38706, the gate of `Actor::InitiateMountPackage` 37905, refuses it. *Read (IDA, 1.7.104,
  2026-11-17, `player-mount.md`).* `TESNPC::GetActivateText` 24716 offers Ride only where 38706 passes, so a ridden
  horse shows no prompt. *Stated in the same note ("The Ride prompt", duo, 2026-11-17), not said read.*
- **E2. Every end of a ride passes one function, and a press does not end it.** `Actor::Dismount` 37906 only starts
  the get-off (a package, then the exit clip, whose end runs `Actor::FinishDismount` 38696); a fine (40659), prison
  (40655, 40656), a load's finish (40542), fast travel (40445) and a mount gone to low process (39174) end it at
  once through `StopRidingQuick` 38705 with no clip; a deleted horse ends it through 41535. Each ends in
  `RefrInteraction::Detach` 41539. *Read (IDA, 1.7.104, 2026-11-17, `mounts.md`).*
- **E3. A mount takes its steering from its own game's player.** `PlayerCharacter::OnMountStarted` 40725 turns on
  the mount's `MovementControllerNPC::EnablePlayerControl` 41710; for a rider that is not that game's player
  `MountInteraction__OnRiderMounted` 40359 turns it off (41709) and the horse is its AI's. *Read (IDA, 1.7.104,
  2026-11-17, `player-mount.md`). Measured the same day: a second rider's Forward moved the horse on neither game.*
- **E4. A seated rider is carried by its mount.** `MountInteraction::SeatRider` 40358 puts the rider on collision
  layer 33 in the mount's own group and attaches it to the mount's node; `MountInteraction::Update` 40356 ends the
  ride of a rider that is not seated. *Read (IDA, 1.7.104, 2026-11-17 and 2026-11-18, `player-mount.md`).* 40358
  also gives the rider a controller (20318) that writes its place and heading from that node every update (19790,
  19789). *Stated in the same note ("A copy on a mount", duo, 2026-11-17), not said read. Measured there: a rider
  those writes did not reach stayed where it got on, 1,105 units behind its horse after a drive.*
  A rider's bodies in a collision group other than the mount's, or a colliding capsule during get-on, shove the mount
  out of the way (60 to 75 units measured), whereas bodies in the mount's own group do not collide with it. *Read and
  measured (IDA, 1.7.104, and the duo, 2026-11-18, `player-mount.md`, "A passenger's copy getting on").* Seating a
  rider with 40358 before its graph has entered `HorseRider_State` (`HorseEnterInstant`) attaches it to the saddle
  standing upright. *Measured 2026-11-20 (the duo, `player-mount.md`, "Sitting at once").*
- **E5. Skyrim can seat a rider at once, with no climb.** `Actor::PutActorOnMountQuick` 38699 starts the
  interaction without asking 38303 and plays `HorseEnterInstant`, which sets the seated state in the same frame
  (39004): no paired clip, and nothing of the horse's. *Read and measured (IDA, 1.7.104, and the duo, 2026-11-20,
  `player-mount.md`, "Sitting at once"): the player moved 175 units to the saddle in one frame. Who calls 38699 in
  Skyrim is inferred there, not read.*
- **E6. Skyrim's get-off can refuse, or leave its rider crouched, with nobody else playing.** 37906 refuses in
  midair and, for the player, where the spot beside the mount is blocked (`AIProcess::SetDismountPoint` 39933 and a
  sweep there): a rider in a stable's stall stays on. A get-off within about 0.1 s of being seated, the horse's half
  of the get-on still running, ends the ride with no exit clip and the rider's body reads crouched. *37906 read
  (IDA, 1.7.104, 2026-11-23, `mounts.md`, "No room to get off"); both measured in a game with no session too
  (2026-11-23 and 2026-11-17, `mounts.md`).*
- **E7. Whose horse it is, Skyrim asks of its own player.** Getting on a horse the rider does not own
  (`IsAnOwner` 20210) raises the theft alarm (40359). A stable's sale makes the horse the player faction's, which
  every game's own player is in. Each game keeps its own player's last ridden horse (`PlayerCharacter` +0x924, set
  by 40725 for an owned horse only), and `Actor::FastTravel` 40445 puts that one beside its player's destination.
  *Read (IDA, 1.7.104, 2026-11-17, `player-mount.md`); the sale from the scripts' sources, read the same day.*
- **E8. A refused mount get-on retries `InitiateMountPackage`, and a mount's pair states leave only on `PairEnd`.** When
  `AIProcess::MountProcedureStep` 39669 calls `Actor::TryStartMountInteraction` 38704 and
  `RefrInteraction::StartWithActivate` 41530 is refused by a graph (returns 2), nothing is attached,
  `kGettingOnOffMount` is cleared on both actors, and 39669 calls `InitiateMountPackage` 37905 again so the next
  update retries. In `HorseBehavior.hkx` (`MountBehavior`), `pa_HorseEnter` enters `MountSynced` and `pa_HorseExit`
  enters `DismountSynced`, and both leave only on `PairEnd`, which is sent only by
  `BGSSynchronizedAnimationInstance::Deactivate` 32797; a mount left in `DismountSynced` without `PairEnd` does not
  steer and refuses subsequent get-ons. *Read (IDA, 1.7.104, 2026-11-17 and 2026-11-18, `mounts.md`, "A horse taken
  back mid-pair", and `player-mount.md`, "The new driver's horse left in the old driver's exit pair", and
  `HorseBehavior.hkx` via `behavior_dump.py`); refusal retries and non-steering measured on the duo (2026-11-17 and
  2026-11-18).*
- **E9. A deleted horse lets go of one rider only.** `MountInteraction::SeatRider` 40358 has the mount's graph
  manager attach the rider's (`AttachSyncedManager` 63365) with the mount's own bound channels, each holding the
  mount's `Actor*` raw, and the rider's graph update (63358) polls them every frame. Only
  `MountInteraction::UnbindGraphs` 40354 (from `RefrInteraction::Detach` 41539) undoes it. A deleted horse ends
  only the interaction its own one slot names (41535, E1, E2): a second rider stays bound, and its next update
  reads the freed horse (`ActorSpeedChannel::Read` 42767). *Read (IDA, 2026-12-09, `player-mount.md`,
  "Passengers"). Measured the same day on the duo: the host's game crashed there on a horse deleted with a
  passenger still linked.*

Not listed, said in other files: Skyrim's get-off refusing during a get-on, and a forced stop then leaving the
rider crouched ([own game first](../general/own-game-first.md)'s E6); the one-frame move to the saddle
([close enough](../general/close-enough.md)'s E7); a swing sparing only its swinger's own mount, a second rider
drawing no weapon and nobody casting from a horse ([between players](../party/between-players.md)'s E3); no save
while getting on or off ([session](session.md)'s E2). Left to `traps.md`: a trap's contact names the horse, not its
rider. Left out as not read in the notes: what turns a horse toward its rider's camera, what Skyrim's own fast
travel does with a rider in the saddle after 40445's forced stop, the mounted kill moves, and anything about a
mount that is not a horse.
