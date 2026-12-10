# Mounts

Riding: getting on and off a horse, who drives it, a second player riding along behind, and what becomes of the horse
when the ride ends.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who rides what:** every game shows each rider on its mount: a player driving, a player riding along, an NPC on
  its horse.
- **A ridden horse is as its driver's game has it** ([the same on every game](../general/same-on-every-game.md) R4),
  for as long as the ride lasts: where it goes and how fast, across a cell border too. The other games, the host's
  included, come to agree. A trap it steps in hurts it once, as its rider's game saw it
  ([own game first](../general/own-game-first.md) R3).
- **Getting on a free horse answers at once** ([own game first](../general/own-game-first.md) R1).
- **A horse has one driver** ([own game first](../general/own-game-first.md) R4, [once](../general/once.md) R5): of
  two players reaching for one saddle one rides, and every game agrees which. The other is as it was before; if it
  was already climbing it gets on, then off, and stands, never left crouched. The host's player wins no sooner (its
  R6).
- **A seat behind another rider may wait for the host's game** ([own game first](../general/own-game-first.md) R2):
  refused, the player stays standing.
- **A ride under way is under way for whoever arrives** ([arriving later](../general/arriving-later.md) R2, R3): a
  joiner finds the driver, and whoever rides along, seated on the horse, and is shown no get-on.
- **A rider and its horse stay together** ([close enough](../general/close-enough.md) R6), and getting on and off
  is no more uneven than in Skyrim alone (its R2).
- **The get-on and the get-off play whole on every game** ([animation](animation.md)), also when the ride ends
  while a watching game still shows the rider getting off ([once](../general/once.md) R4).
- **A rider who leaves leaves nothing stuck** ([session](session.md) R4).
- **Players on one horse do not hit each other** ([between players](../party/between-players.md) R2).
- **A bought horse is every player's to ride,** and no crime ([the party's](../party/the-partys.md) R8); its price
  is a [party payment](../party/party-payment.md). Riding a horse no player owns is the theft Skyrim makes of it, on
  the party's bounty ([the party's](../party/the-partys.md) R6).
- **The horse as an NPC** (that it is there, how it looks, where it walks while nobody rides it) is
  [actors](actors.md)' and [movement](movement.md)'s; the party's travel itself is [travel](travel.md)'s.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A ride lasts until its rider is off, and the horse stays where it was left.** However the ride ends (the
  rider gets off, is fined or jailed, dies, leaves or loses its connection, or the host loads), the horse is its
  rider's until the rider is off it, not only until the press. From then it is the host's game's again like any NPC,
  standing where its rider left it: not put back where the host's game last had it, and free for the next rider at
  once.
- **R2. A second player can ride along behind the driver.** Over a horse another player drives the prompt offers
  Ride, and Activate seats the player behind the driver, whichever of the two is the host's player. Not behind an
  NPC. The driver alone steers. Whoever rides along is, on every game and on its own too, where the driver's game
  takes the horse.
- **R3. Riding along ends by itself, or with the driver's ride.** A player riding along gets off when it likes, and
  the driver rides on. When the driver's ride ends, however it ends, everyone riding along is off the horse too,
  standing and in control. Nobody is handed the reins (decided 2026-12-09).
- **R4. A ridden horse goes with its rider when the party travels.** It arrives where its rider arrives, on every
  game, once: not left behind, and not shown at both ends.

Checked by: who rides what `GameTests "[mounts]"` (the host rides, and both guests show it), `HostAuthorityTests
"[Characters]"` (the Mounts cases: an NPC on its horse reaches the others), on the duo `host-rides-horse`,
`guest-rides-host-horse` (the rider and the horse compared while riding); a ridden horse as its driver's game has it
`GameTests "[mounts]"`, `"[copies][guest-own-npc][mounts]"`, `HostAuthorityTests "[Characters]"`, on the duo
`guest-rides-host-horse`, `guest-rides-across-border`, and for a trap `GameTests "[traps][mounts]"`,
`HostAuthorityTests "[traps]"`, `UnitTests "[TrapRules]"`, on the duo `guest-horse-in-trap` (fails today, an open
bug); one driver `GameTests "[mounts][one-rider]"`, `"[mounts][holds]"`, `HostAuthorityTests "[Characters][mounts]"`,
on the duo `two-players-race-for-horse`; a seat that waits `GameTests "[mounts][passengers]"` (the refused flows),
`HostAuthorityTests "[Characters][passengers]"`; arriving later `GameTests "[mounts][late-ride]"`,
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
`mounted-guest-leaves`; R2 `GameTests "[mounts][passengers]"`, `HostAuthorityTests "[Characters][passengers]"`, on
the duo `party-shares-a-horse` (the prompt, seated on both games, the host driving both); R3 `GameTests
"[mounts][passengers]"` (a passenger gets off, the driver gets off, both at once, the host behind a guest who
drives), `HostAuthorityTests "[Characters][passengers]"` (the driver getting off and the driver leaving), on the duo
`party-shares-a-horse` (the host gets off and the guest is off with it); R4 `GameTests "[mounts]"` (the host
travels while the guest rides), on the duo `party-travel-mounted-guest`.

Nothing checks: a rider's death, or its horse dying under it; a fine, jail or the host's load ending a ride in
Skyrim; that the horse stands where its rider left it, beyond the scenarios' end comparison and the cell it is in
after a travel (R1); on the duo, a guest driving with the host behind, a player riding along getting off by itself,
or the driver leaving with one aboard; anywhere, two players riding along at once (R2, R3); whoever rides along when
the party travels, or a rider's own fast travel (R4); a ride joined into on the duo; a horse taken that no player
owns, or a horse a guest buys; a summoned horse in Skyrim. Open in `docs/bugs.md`: a guest's horse in a trap not on
the host's game (`guest-horse-in-trap`); a rider or a horse jumping 50 to 67 units in a frame at a get-on, about 1
run in 5 of `party-shares-a-horse`; a rider taken off its horse on a watching game between Skyrim's tries of a
get-on; a trap's hit on a horse whose rider just got off landing on no game (read, not measured); a guest's crash
at the next load after a failed get-on; `party-buys-horse-host` failing by where the stable's horse stands.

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

Not listed, said in other files: Skyrim's get-off refusing during a get-on, and a forced stop then leaving the
rider crouched ([own game first](../general/own-game-first.md)'s E6); the one-frame move to the saddle
([close enough](../general/close-enough.md)'s E7); a swing sparing only its swinger's own mount, a second rider
drawing no weapon and nobody casting from a horse ([between players](../party/between-players.md)'s E3); no save
while getting on or off ([session](session.md)'s E2). Left to `traps.md`: a trap's contact names the horse, not its
rider. Left out as not read in the notes: what turns a horse toward its rider's camera, what Skyrim's own fast
travel does with a rider in the saddle after 40445's forced stop, the mounted kill moves, and anything about a
mount that is not a horse.

## Open questions

- **A passenger in a fight.** Today whoever rides along can neither draw, swing, shoot nor cast (its draw is
  refused, measured), and the driver fights with weapons only, as in Skyrim. Should a passenger be able to fight
  from behind the driver, with a bow or a spell?
- **How a passenger gets on, and how many.** Today it is seated at once with no climb, about 175 units in one frame
  (E5). Accepted, or should it be seen climbing on? And how many players may ride behind one driver? No limit is
  set today.
- **A summoned horse.** The host's player rides its own, and another player's get-on of it is refused today: on,
  then off (`GameTests "[mounts][holds]"`). Nothing checks a guest riding its own. May any player ride, or ride
  along on, a horse a player summoned?
- **Arriving from a travel.** In the fast test the rider arrives standing beside its horse, and the seat of whoever
  rode along is not carried (`player-mount.md`: not built). Should both arrive in the saddle? And when nobody is
  riding, whose horse comes along on a fast travel: every game keeps its own player's last ridden one (E7), and a
  bought horse is every player's.
- **A death in the saddle.** The driver dies, or the horse dies under two riders: is whoever rides along put on its
  feet as when the driver gets off? And is an NPC's blow at a ridden horse judged as a blow at its rider is (as a
  trap's touch is today), or by the host's game?
- **Other mounts.** A tamed dragon is in no source. Is riding one wanted, and with a second player along?
