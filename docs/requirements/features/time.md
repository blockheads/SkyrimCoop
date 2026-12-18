# Time

Time passing for the party: the clock and the date, the weather, waiting and sleeping, what a menu does to the
running world, and time slowed. Going from place to place is [travel](travel.md).

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **The date, the hour and the weather** ([the same on every game](../general/same-on-every-game.md) R4, R5): as the
  host's game has them, on every game. The weather is the host's for the region each player stands in, and one a
  script or the console forced is everyone's. A guest's own clock and its own weather roll count for nothing (R3).
- **A joiner has them at once** ([arriving later](../general/arriving-later.md) R1, R2): the host's date, hour and
  weather, not its own save's, and a slowed clock as slow as it is then.
- **The hours of a wait, a sleep or a fast travel pass once for the party** ([once](../general/once.md) R1): whoever
  waited or travelled, every game's date moves on by them one time.
- **Any player's sleep is the party's rest** ([who the player is](../party/who-the-player-is.md) R1): the story
  hears a sleep whoever slept, and every player is rested (**new**).
- **Nobody waits while any player is in a fight** ([combat](combat.md) R2,
  [the party's](../party/the-partys.md) R7).
- **The host's player is a player like any other** ([own game first](../general/own-game-first.md) R5): its wait is
  held for a guest as a guest's is for it.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A wait or a sleep is one for the party.** Any player starts it: every game's wait opens with the same hours
  and counts down together. Nobody is asked and no game can refuse it: as with a travel, every player is taken along
  whatever it is doing. Only what Skyrim refuses the player who starts it, and a fight any player is in, stops it
  before it starts. Any player's cancel ends it for all, as does a player joining or leaving or the host loading.
  Ended early, the hours already counted have passed, once for the party, and a sleep cut short rests every player
  as Skyrim rests its player for one. Of two asked at once the first stands.
- **R2. In a session no menu stops the world.** A player's own menu (inventory, magic, skills, map, journal, a
  container, barter, a book, a lock, crafting, training, the console) pauses neither the others' games nor its own:
  time passes, NPCs act and its character stands in the running world while it reads. Only the party's wait or sleep
  and a loading screen hold a game. A menu on something that is gone, dead or left behind (a container, a merchant)
  closes. With no session, menus pause as in Skyrim.
- **R3. Time slowed for one player is slowed for all.** Whatever slows one game's whole clock (Slow Time, a kill cam's
  slow motion) slows every game as much and for as long. Of two the slower holds; when it ends or its player leaves,
  the other holds for as long as it still runs, and the clock is back for all when the last has ended. What makes
  the slowing player faster than the rest inside it stays that player's.

Said in other files: the chat's command that sets the clock (`/settime`: [tools](tools.md) R6); the party's travel
([travel](travel.md) R1).

Checked by: the date, the hour and the weather `HostAuthorityTests "[Time]"`, `"[Weather]"`, `GameTests "[world]"`
(the flows of `clock_weather_flows.cpp`), `"[world][join]"`, on the duo the end comparison after every scenario (the
guest has the host's weather, date and hour) and `journey-first-session`; time passing once
`GameTests "[travel][world]"`, `"[wait][world]"`, `HostAuthorityTests "[Time]"` (the travel time case), on the duo
`party-fast-travels`, `shared-wait-guest`; a sleep as the party's rest `HostAuthorityTests "[wait][party-rest]"`,
`UnitTests "[tags][wait][party-rest]"`, on the duo `guest-sleep-fires-host-script`. R1 `GameTests "[wait]"`,
`"[wait][world]"`, `HostAuthorityTests "[wait]"`, on the duo `shared-wait-guest`, `shared-sleep-host`,
`journey-town-visit`. R2 `UnitTests "[menus]"`, on the duo `host-map-keeps-world-running`,
`guest-journal-keeps-world-running`, `host-menus-keep-world-running`,
`journals-keep-npcs-simulating`. R3 `HostAuthorityTests "[TimeScale]"`,
`GameTests "[shared]"` (the slowed clock flows, with a load after a wipe), on the duo `host-kill-move` (the pair plays
at the same pace on both games), `save-load-gate` and `native-death` (normal speed after a load).

Nothing checks: the weather of two regions at once, on the duo (the list); a wait refused or cancelled by another
player on the duo (R1; `GameTests "[wait]"`, the flow of a wait released, holds today's opposite in its first case:
another player's game that cannot wait refuses the wait); the hours kept by a wait ended early, or a sleep cut
short (R1); every player rested by one player's sleep (the list; today the sleep's scripts mean the host's
player); a player struck
while its menu is open, or the magic, skills, favourites and container menus on the duo (R2); Slow Time itself, in
any test: the fast tests slow a clock by hand (R3); a third player, on the duo.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Each game's wait steps its own whole world.** While it runs, the Sleep/Wait menu calls
  `PlayerCharacter::WaitStep` 40485 four times for each hour: `Calendar::Update` 36291 by 900 game seconds, then that
  game's NPCs, physics, projectiles, effects and sky. *Checked against the 1.6.1170 disassembly, CommonLibSSE-NG and
  SkyrimSoulsRE (`calendar.md`, "The Sleep/Wait menu", date not recorded).* A fast travel adds its trip's hours on the
  traveller's game (40445). *Stated in `calendar.md` (2026-10-27), not said how; measured: 1.2 h for about 16,000
  units (`player-travel.md`, date not recorded).*
  A wait's fast-forward (`PlayerCharacter::WaitStep` 40485) can also reset reference state in an attached cell without
  unloading that cell. *Measured (`calendar.md`, "The Sleep/Wait menu", date not recorded: seen in QASmoke on
  references `32AFE`, `32AFF`, `32B00` and `101976`; the engine function that resets them is not read).*
- **E2. A sleep sends a script event; a wait sends none a script can hear.** `StartSleep` 40414 sends
  `TESSleepStartEvent` and applies the spell of the furniture its player is in, if it is in one that has a spell;
  `StartWait` 40415 sends `TESWaitStartEvent`, and 40417 the matching stop. Papyrus registers for sleep only
  (`RegisterForSleep`, `OnSleepStart`, `OnSleepStop`). *Rechecked in the 1.6.1170 disassembly (2026-10-26,
  `calendar.md`, "Party rest events").*
- **E3. A pausing menu stops its game's whole world.** `Main::Update` 36564 tests the count of open menus that pause
  (`UI` +352) beside `Main::freezeTime`, and skips the world's update, `Calendar::Update`, the player's update, every
  actor's process and AI (`ProcessLists`) and the projectiles; the script machine's update still runs. *Stated in
  `main-loop-and-papyrus-vm.md` (1.7.104, 2026-11-02), not said read. Measured there on the duo: with `freezeTime`
  set, both games' world frames and game time stood still and the guest stayed connected.*
- **E4. Slow motion is one multiplier on a game's whole clock.** A kill cam passes its camera shot's multiplier to
  `BSTimer::SetGlobalTimeMultiplier` 68245 and ramps it back; Slow Time, the bow's zoom and the console's `sgtm` use
  the same call. The player's own multiplier (Slow Time's faster player) is apart from it. *Stated in
  `actor-ai-and-copies.md` (2026-10-13), not said how. Measured there: a kill move took 4.1 s on the game whose kill
  cam slowed it and 2.9 s on the other.*
- **E5. Several menus assume the game is paused and break when their pause flags are cleared.** `Main::Update` 36564
  calls `UI::ProcessMessages` 82082 on the main thread only when `MenuMode` 35406 is false (else `Job_UI` 39042 runs
  it), and `LockpickingMenu::ProcessMessage` 51950 builds the lock's 3D (51960) only on the main thread
  (`GetCurrentThreadId() == Main+0x28`), leaving an unpaused lockpicking menu unbuilt. *Read (IDA, 1.7.104, date not
  recorded, `lockpicking.md`, "Who sends kUpdate on which thread"); measured 2026-11-22 on the duo (nothing drawn and
  no input bar with pause flags cleared).* `BookMenu::ProcessMessage` 51049 builds the book's 3D (51058)
  only when `MenuMode` 35406 answers false for job mode 1, and the favorites menu's and the stats menu's input
  handlers (51538, 52518) answer false while it answers true. `StatsMenu::ProcessMessage` 52510 handles a `kUpdate`
  only on the thread whose id `BSWin32SystemUtility` holds at `+0x110`, and sets its own `kFreezeFrameBackground`.
  `MapMenu`'s local map (53112) sets `kFreezeFrameBackground` while it shows, `MapMenu::ProcessMessage` 53102 calls
  53108 on every `kUpdate` without data, and `Main` 36581 calls the player's update only when the player has a model.
  *Read (IDA, 1.7.104, 2026-12-11, `lockpicking.md`, "Other menus that read the job mode or the thread"). Not read:
  what 53112's call of `0x140CE3AB0` and 53108 do (the render frame's freeze and the marker pick in Skyrim Souls RE's
  source).*

Not listed, said in other files: each game rolls its own weather, shows the map's own while its map is open, and
counts its own time ([the same on every game](../general/same-on-every-game.md)'s E1, E2); Wait is closed to a
dead player ([spectating](spectating.md)'s E1). Left out as not read: the code that refuses a wait, and how a
weather's fade is timed.
