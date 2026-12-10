# Travel

The party going from place to place, and time passing for it: doors, fast travel, carriages and a script's move, the
party kept together, waiting and sleeping, the clock, the weather and what a menu does to them.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **The date, the hour and the weather** ([the same on every game](../general/same-on-every-game.md) R4, R5): as the
  host's game has them, on every game. The weather is the host's for the region each player stands in, and one a
  script or the console forced is everyone's. A guest's own clock and its own weather roll count for nothing (R3).
- **A joiner has them at once** ([arriving later](../general/arriving-later.md) R1, R2): the host's date, hour and
  weather, not its own save's, and a slowed clock as slow as it is then.
- **The hours of a wait, a sleep or a fast travel pass once for the party** ([once](../general/once.md) R1): whoever
  waited or travelled, every game's date moves on by them one time.
- **A wait or a sleep may wait for the host's game** ([own game first](../general/own-game-first.md) R2): the hours
  pass once every game is ready, the host's player waiting like the rest.
- **Any player's sleep is the party's rest, and a place is reached once**
  ([who the player is](../party/who-the-player-is.md) R1): the story hears a sleep whoever slept, and players who
  arrive together arrive once.
- **Where the story moves its player, every player's character is moved**
  ([who the player is](../party/who-the-player-is.md) R6). A script that a player's deed set off moves that player
  (R2), and the party goes along (R1 here).
- **An actor moved at once is there at once** ([movement](movement.md) R1): a player who travelled is never seen
  crossing the distance.
- **Whoever arrives finds the place as it is now** ([arriving later](../general/arriving-later.md) R1, R6), and a
  player who arrives alone (a joiner, one back from death) moves nobody who is already there (R4).
- **Players who arrive on one spot pass through each other,** each until it has stepped off
  ([between players](../party/between-players.md) R5).
- **A dead player goes along and stays dead** ([spectating](spectating.md) R3); one that comes back stands beside a
  living player ([respawn](respawn.md) R2).
- **Jail takes the whole party** ([crime](crime.md) R4); a fine's release does too, as any travel (R1 here).
- **Nobody waits or fast travels in a fight, and all are in combat while any is** ([combat](combat.md) R2,
  [the party's](../party/the-partys.md) R7).
- **A conversation ends when its last player leaves it** ([dialogue](dialogue.md) R5): the party's travel takes every
  player out of it.
- **The host's player is a player like any other** ([own game first](../general/own-game-first.md) R6): its door leads
  no more than a guest's, and its wait is held for a slow guest.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. Any player's travel is the party's, at once and unasked.** A load door, a fast travel, a carriage, a script's
  or the console's move of its character, within the cell too: the player who travels goes as in single player, and
  every other player, the host's too, leaves as it leaves and arrives where it arrives. Nobody is asked and nobody
  stays behind. Only what Skyrim refuses the traveller stops it; nothing about the others does: one in a menu, in a
  conversation or dead is taken along. Of two travels the party ends together where the later one led.
- **R2. A guest that strays is brought back to the host's player.** Outdoors the players may walk apart as far as the
  host's game has the land loaded around its own player. A guest beyond that for more than a moment sees a ten-second
  countdown on its own screen; back inside in time, it ends; still out, the guest is put where the host's player then
  stands. Nobody else is told or moved. A player who joins where the party is not is brought to it at once, with no
  countdown.
- **R3. An arriving player is put where it can stand, and pushes nobody.** With a travel every player stands on the
  spot the traveller arrived at, facing as it faces. A new player joining is put beside the host's player: on a floor,
  with room to stand and nothing between the two; two placed at once stand apart. No arrival puts a player inside a
  wall or a step, beyond a wall or over a drop.
- **R4. A wait or a sleep is one for the party.** Any player starts it: every game's wait opens with the same hours
  and counts down together. Nobody is asked, and any player's cancel ends it for all. If any game cannot wait (Skyrim
  refuses it there, or it is not ready within moments) nobody waits and no hour passes. Only the player in the bed
  sleeps; the others wait. Of two asked at once the first stands.
- **R5. In a session no menu stops the world.** A player's own menu (inventory, magic, skills, map, journal, a
  container, barter, a book, a lock, crafting, training, the console) pauses neither the others' games nor its own:
  time passes, NPCs act and its character stands in the running world while it reads. Only the party's wait or sleep
  and a loading screen hold a game. With no session, menus pause as in Skyrim.
- **R6. Time slowed for one player is slowed for all.** Whatever slows one game's whole clock (Slow Time, a kill cam's
  slow motion) slows every game as much and for as long. Of two the slower holds, and it ends for all when it ends or
  its player leaves. What makes the slowing player faster than the rest inside it stays that player's.

Out of scope for now: the chat's commands that move, free or set the clock of the party (`/tpa`, `/leash`, `/settime`:
tools); a rider's horse on a travel (mounts); a follower's travel and the players' markers on the map (followers).

Checked by: the date, the hour and the weather `HostAuthorityTests "[Time]"`, `"[Weather]"`, `GameTests "[world]"`
(the flows of `clock_weather_flows.cpp`), `"[world][join]"`, on the duo the end comparison after every scenario (the
guest has the host's weather, date and hour) and `journey-first-session`; time passing once
`GameTests "[travel][world]"`, `"[wait][world]"`, `HostAuthorityTests "[Time]"` (the travel time case), on the duo
`party-fast-travels`, `shared-wait-guest`; a sleep as the party's rest `HostAuthorityTests "[wait][party-rest]"`,
`UnitTests "[tags][wait][party-rest]"`, on the duo `guest-sleep-fires-host-script`; arriving once
`UnitTests "[arrivals]"`, `GameTests "[story]"`, on the duo `guest-location-change-starts-story`; the story's move on
the duo `elder-scroll-vision-reaches-party`; a fine's release `GameTests "[travel][crime]"`. R1 `GameTests "[travel]"`
(the host leads, a guest leads, a move inside the cell, the others leaving before the traveller has arrived),
`"[travel][dialogue]"`, `"[travel][death]"`, `HostAuthorityTests "[Characters]"` (the Party tether cases), on the duo
`party-uses-door`, `party-fast-travels`, `guest-quest-teleport`, `load-door-not-replayed`, `party-travel-with-menu`,
`party-quick-travel` (one player's two travels in a row), `journey-dungeon-trip`. R2 `GameTests "[leash]"`,
`HostAuthorityTests "[Leash]"`, on the duo `host-ahead-npcs-reach-guest` (the countdown starts and stops; it never
runs out there); a joiner brought to the party `GameTests "[copies]"` (the two flows of a guest joining elsewhere),
`"[copies][session]"`, `HostAuthorityTests "[Characters]"`, on the duo `guest-joins-elsewhere`. R3
`GameTests "[travel]"` (the guest stands where the host arrived), `"[join][join-placement]"`,
`UnitTests "[checked-placement]"`, on the duo `party-stacks-on-arrival`, `party-uses-door` (the same view),
`guest-arrival-leaves-host-in-place`, `journey-first-session`. R4 `GameTests "[wait]"`, `"[wait][world]"`,
`HostAuthorityTests "[wait]"`, on the duo `shared-wait-guest`, `shared-sleep-host`, `journey-town-visit`. R5
`UnitTests "[menus]"`, on the duo `host-map-keeps-world-running`, `guest-journal-keeps-world-running`,
`host-lockpicking-keeps-world-running`, `host-book-keeps-world-running`, `host-crafting-keeps-world-running`,
`journals-keep-npcs-simulating`. R6 `HostAuthorityTests "[TimeScale]"`, `GameTests "[shared]"` (the two slowed clock
flows), on the duo only `host-kill-move` (the pair plays at the same pace on both games).

Nothing checks: a carriage, or the map's own fast travel (the console's `FastTravel` stands in for it); a travel
Skyrim refuses its traveller, with several players; a player taken out of a kill move, a crafting station, a lock, a
trade or a bed; two players travelling to two places at the same moment (R1); a countdown that runs out, on the duo,
or the weather of two regions at once there (R2, the list); a join with no clear spot beside the host's player (R3:
the fast test only holds the join back); a wait refused or cancelled by another player on the duo, or what a sleep
gives the sleeper and not the others (R4); a player struck while its menu is open, or the magic, skills, favourites
and container menus on the duo (R5); Slow Time itself, in any test: the fast tests slow a clock by hand (R6); a third
player, on the duo. Open in `docs/bugs.md`: a guest that never arrives after a fast travel (1 of 5 runs of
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
  *Stated in the same note, not said how.*
- **E2. A travel checks where it lands against the terrain only.** `PlayerCharacter::PlaceInCell` 40744, which every
  queued travel ends in, puts the player 10 units over the target, outdoors lifts it to the land's height plus 32
  (18998), then runs up to 100 character steps with no velocity (`Actor::Move` 37507) until it settles; no static is
  asked. *Read (IDA, 1.7.104, 2026-12-02, `player-travel.md`, "Respawn"). Measured there, in the Sleeping Giant Inn: a
  spot 100 units east of a player at an outer wall was behind the wall with no floor, one at the stairs' foot 34 units
  inside a step, and in the entrance vestibule no bearing had a clear line from the player (137 rays).*
- **E3. Each game's wait steps its own whole world.** While it runs, the Sleep/Wait menu calls
  `PlayerCharacter::WaitStep` 40485 four times for each hour: `Calendar::Update` 36291 by 900 game seconds, then that
  game's NPCs, physics, projectiles, effects and sky. *Checked against the 1.6.1170 disassembly, CommonLibSSE-NG and
  SkyrimSoulsRE (`calendar.md`, "The Sleep/Wait menu", date not recorded).* A fast travel adds its trip's hours on the
  traveller's game (40445). *Stated in `calendar.md` (2026-10-27), not said how; measured: 1.2 h for about 16,000
  units (`player-travel.md`, date not recorded).*
- **E4. A sleep sends a script event; a wait sends none a script can hear.** `StartSleep` 40414 sends
  `TESSleepStartEvent` and applies the spell of the furniture its player is in, if it is in one that has a spell;
  `StartWait` 40415 sends `TESWaitStartEvent`, and 40417 the matching stop. Papyrus registers for sleep only
  (`RegisterForSleep`, `OnSleepStart`, `OnSleepStop`). *Rechecked in the 1.6.1170 disassembly (2026-10-26,
  `calendar.md`, "Party rest events").*
- **E5. A pausing menu stops its game's whole world.** `Main::Update` 36564 tests the count of open menus that pause
  (`UI` +352) beside `Main::freezeTime`, and skips the world's update, `Calendar::Update`, the player's update, every
  actor's process and AI (`ProcessLists`) and the projectiles; the script machine's update still runs. *Stated in
  `main-loop-and-papyrus-vm.md` (1.7.104, 2026-11-02), not said read. Measured there on the duo: with `freezeTime`
  set, both games' world frames and game time stood still and the guest stayed connected.*
- **E6. Slow motion is one multiplier on a game's whole clock.** A kill cam passes its camera shot's multiplier to
  `BSTimer::SetGlobalTimeMultiplier` 68245 and ramps it back; Slow Time, the bow's zoom and the console's `sgtm` use
  the same call. The player's own multiplier (Slow Time's faster player) is apart from it. *Stated in
  `actor-ai-and-copies.md` (2026-10-13), not said how. Measured there: a kill move took 4.1 s on the game whose kill
  cam slowed it and 2.9 s on the other.*

Not listed, said in other files: each game rolls its own weather and counts its own time
([the same on every game](../general/same-on-every-game.md)'s E1, E2); a load door moves any other actor that
activates it ([world](world.md)'s E1); a fine and a sentence act on a game's own player ([crime](crime.md)'s E4);
actors on one spot push each other ([between players](../party/between-players.md)'s E5); Wait and the Map are closed
to a dead player ([spectating](spectating.md)'s E1); a travel ends its game's conversation ([dialogue](dialogue.md)'s
E6); an arrival's story event ([who the player is](../party/who-the-player-is.md)'s E5); where Skyrim itself places
NPCs around a load ([movement](movement.md)'s E8). Left out as not read: how many cells Skyrim keeps loaded around its
player (the tests take two each way), the code that refuses a fast travel or a wait, and how a weather's fade is
timed.

## Open questions

- **A carriage's fare.** It carries the whole party and one player hires it.
  [A party payment](../party/party-payment.md) does not name it, so by its R4 the fare is the hirer's own: meant, or a
  price the party pays together?
- **Told, or just taken.** A player taken along sees only its own loading screen. Should it be told who travelled and
  where to, and is a short countdown that anyone can cancel (`docs/ideas.md`, "Tether countdown") wanted?
- **The host's player dead.** A strayed guest is brought to the host's player, and to nobody while that player lies
  dead. May the living then walk out of what the host's game has loaded, or are they held to the body?
- **No clear spot.** Where nothing beside a player passes (E2's vestibule): on that player's own spot, passing
  through, as a respawn does today, or held back until there is room, as a join is today?
- **Whose refusal counts.** A wait that any game refuses happens for nobody (R4), and no source has a travel ask any
  game but its traveller's. Should a player Skyrim would refuse a fast travel (over-encumbered, in the air) hold the
  party back?
- **A kill cam.** Today another player's kill cam and bow zoom slow every game, as Slow Time does (E6). Wanted, or
  only for Slow Time?
