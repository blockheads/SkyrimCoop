# Travel

The party going from place to place: doors, fast travel, carriages and a script's move, the party kept together, and
where an arriving player is put. Time passing for the party (the clock, the weather, waiting and sleeping) is
[time](time.md).

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **A place is reached once** ([who the player is](../party/who-the-player-is.md) R1): players who arrive together
  arrive once.
- **Where the story moves its player, every player's character is moved**
  ([who the player is](../party/who-the-player-is.md) R6). A script that a player's deed set off moves that player
  (R2): alone while it stays in the place the party is in, and with the party when it leads to another (R1 here).
- **An actor moved at once is there at once** ([movement](movement.md) R1): a player who travelled is never seen
  crossing the distance.
- **Players who arrive on one spot pass through each other,** each until it has stepped off
  ([between players](../party/between-players.md) R5).
- **A dead player goes along and stays dead** ([spectating](spectating.md) R3); one that comes back stands beside a
  living player ([respawn](respawn.md) R2).
- **Jail takes the whole party** ([crime](crime.md) R2); a fine's release does too, as any travel (R1 here).
- **Nobody fast travels while any player is in a fight** ([combat](combat.md) R2,
  [the party's](../party/the-partys.md) R7).
- **A conversation ends when its last player leaves it** ([dialogue](dialogue.md) R5): the party's travel takes every
  player out of it.
- **The host's player is a player like any other** ([own game first](../general/own-game-first.md) R5): its door leads
  no more than a guest's.
- **A travel's hours pass once for the party** ([time](time.md)'s list).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player's travel is the party's, at once and unasked.** A load door, a fast travel, a carriage, a
  script's or the console's move of its character to another place (another interior or worldspace, or outdoors
  beyond where the players may walk apart, R2): the player who travels goes as in single player, and every other
  player, the host's too, leaves as it leaves and arrives where it arrives. A move that stays in the place the
  party is in (a lever that moves its puller, a trapdoor) moves that player alone
  ([who the player is](../party/who-the-player-is.md) R6). Nobody is asked
  and nobody stays behind: one in a menu, in a conversation or dead is taken along. A fast travel or a carriage that
  Skyrim would refuse any living player (over-encumbered, in the air, in a fight) is refused for the whole party,
  and the chat says which player holds it back and why (**new**). A carriage's fare is a
  [party payment](../party/party-payment.md) (**new**). Of two travels the party ends together where the later one
  led.
- **R2. A guest that strays is brought back to the host's player.** Outdoors the players may walk apart as far as the
  host's game has the land loaded around its own player. A guest beyond that for more than a moment sees a ten-second
  countdown on its own screen; back inside in time, it ends; still out, the guest is put where the host's player then
  stands. Nobody else is told or moved. A player who joins where the party is not is brought to it at once, with no
  countdown. A dead guest is neither counted down nor brought back. The limit holds around the host's player dead or
  alive.
- **R3. An arriving player stands on the spot of the player it arrives at, and pushes nobody.** With a travel every
  player stands on the spot the traveller arrived at, facing as it faces. A player joining, new or returning, and a
  guest brought back (R2) stand on the host's player's spot; a dead player coming back stands on a living player's
  ([respawn](respawn.md) R2). Whoever shares a spot passes through the others until it has stepped off
  ([between players](../party/between-players.md) R5). Nobody is held back for want of room.

Said in other files: the chat's commands that move the party or let a guest stray (`/tpa`, `/leash`:
[tools](tools.md) R6); a rider's horse on a travel ([mounts](mounts.md) R4); a follower's travel
([followers](followers.md) R4); the players' markers on the map ([tools](tools.md) R5).

Out of scope: telling a player who was taken along who travelled and where to, or a countdown before a travel
that anyone can cancel.

Checked by: arriving once `UnitTests "[arrivals]"`, `GameTests "[story]"`, on the duo
`guest-location-change-starts-story`; the story's move on the duo `elder-scroll-vision-reaches-party`; a fine's
release `GameTests "[travel][crime]"`. R1 `GameTests "[travel]"` (the host leads, a guest leads, the others
leaving before the traveller has arrived; its flow of a move inside the cell holds today's opposite, the party taken
along), `"[travel][dialogue]"`, `"[travel][death]"`,
`HostAuthorityTests "[Characters]"` (the Party tether cases), on the duo `party-uses-door`, `party-fast-travels`,
`guest-quest-teleport`, `load-door-not-replayed`, `party-travel-with-menu`, `party-quick-travel` (one player's two
travels in a row), `journey-dungeon-trip`. R2 `GameTests "[leash]"`, `HostAuthorityTests "[Leash]"` (its cases of
the host's player down hold today's opposite: no guest is counted down or brought to it), on the duo
`host-ahead-npcs-reach-guest` (the countdown starts and stops; it never runs out there); a joiner brought to the
party `GameTests "[copies]"` (the two flows of a guest joining elsewhere), `"[copies][session]"`,
`HostAuthorityTests "[Characters]"`, on the duo `guest-joins-elsewhere`. R3 `GameTests "[travel]"` (the guest stands
where the host arrived), `"[join][join-placement]"`, `UnitTests "[checked-placement]"`, on the duo
`party-stacks-on-arrival`, `party-uses-door` (the same view), `guest-arrival-leaves-host-in-place`,
`journey-first-session`.

Nothing checks: a carriage, or the map's own fast travel (the console's `FastTravel` stands in for it); a travel
Skyrim refuses its traveller, with several players, or would refuse another player (today only the traveller's own
game is asked); a player taken out of a kill move, a crafting station, a lock, a trade or a bed; two players
travelling to two places at the same moment (R1); a countdown that runs out, on the duo (R2); a join onto the host's
player's own spot (R3: today a joiner is put beside the host's player where there is room,
`UnitTests "[checked-placement]"`, a join with no clear spot is held back and fails after 20 s, and a returning
player stands where it left, `GameTests "[join][join-placement]"`: all three today's opposite); a third player,
on the duo. Open in `docs/bugs.md`: a guest that never arrives after a fast travel (1 of 5 runs of
`party-fast-travels`; at least once its game had crashed), and the host's character shown sunk 26 units after two load
doors (unclear, not rerun).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Every travel of a game's player is one queued move, carried out at the top of a frame.**
  `PlayerCharacter::QueueTravel` 40442 is called by a load door (17924), the map's fast travel (53102),
  `Game.FastTravel` for carriages (55457) and any `MoveTo` of the player, which has no same-cell test (`MoveTo_Impl`
  56626). `ProcessQueuedTravel` 40438 carries it out, sends `PositionPlayerEvent`, and loads a new place only for
  another interior, another worldspace or more than 4096 units outdoors. A jail sentence and a fine's release are
  written inside 40438 itself (40656, 40661). The console's `SetPos` (22053) queues nothing. *Read (IDA, 1.6.1170,
  2026-10-13; 1.7.104, 2026-11-08 and 2026-11-09, `player-travel.md`).* Walking across a cell border is no travel.
  *Stated in the same note, not said how.* `PositionPlayerEvent`'s handlers run inside 40438, while the player's
  event source holds its own lock; 40438 takes no cell lock of its own around the send. *Read (IDA, 1.7.104,
  2026-12-11, `player-travel.md`, "Departure before arrival").*
- **E2. A travel checks where it lands against the terrain only.** `PlayerCharacter::PlaceInCell` 40744, which every
  queued travel ends in, puts the player 10 units over the target, outdoors lifts it to the land's height plus 32
  (18998), then runs up to 100 character steps with no velocity (`Actor::Move` 37507) until it settles; no static is
  asked. *Read (IDA, 1.7.104, 2026-12-02, `player-travel.md`, "Respawn"). Measured there, in the Sleeping Giant Inn: a
  spot 100 units east of a player at an outer wall was behind the wall with no floor, one at the stairs' foot 34 units
  inside a step, and in the entrance vestibule no bearing had a clear line from the player (137 rays).*

Not listed, said in other files: a load door moves any other actor that activates it ([world](world.md)'s E1); a
fine and a sentence act on a game's own player ([crime](crime.md)'s E4); actors on one spot push each other
([between players](../party/between-players.md)'s E5); the Map is closed to a dead player
([spectating](spectating.md)'s E1); a travel ends its game's conversation ([dialogue](dialogue.md)'s E6); an
arrival's story event ([who the player is](../party/who-the-player-is.md)'s E5); where Skyrim itself places NPCs
around a load ([movement](movement.md)'s E8); the hours a fast travel adds ([time](time.md)'s E1). Left out as not
read: how many cells Skyrim keeps loaded around its player (the tests take two each way), and the code that refuses
a fast travel.
