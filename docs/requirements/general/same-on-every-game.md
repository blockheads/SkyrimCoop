# The same on every game

The most general of the general rules: what there is in the world, and how it is, is the same on every game. Every
feature leans on it and only lists what it covers there, under "The same on every game".

## Requirements

- **R1. Every game has the same world.** The same actors, objects and items, each in the same state: what a player
  can see or hear of it, and what it can do with it. Between any two games, two guests' too. Each feature file
  lists what this covers for it.
- **R2. Every change reaches every game,** whatever made it (a player, an NPC, a script, the console, or Skyrim by
  itself: a timer, a schedule, a cell's reset) and wherever the players are. Nobody has to look, wait or travel for
  it.
- **R3. No game adds to the world by itself.** What a guest's game would make, start or change on its own (its NPCs
  living their day, quests it would start, loot it would roll, its own weather and clock), and anything from the
  game it played before joining, is not shown and counts for nothing.
- **R4. The host's game is right about the world; each player's game about its own character.** Every NPC, every
  object, the story, the weather and the time are as the host's game has them. A player's character (where it is,
  what it does, how it looks, what it carries) is as its own game has it, and so is the horse it drives, while it
  drives, and what it moves with its own hands, until that comes to rest ([own game first](own-game-first.md)).
  The other games follow that one, and a difference never lasts.
- **R5. Where Skyrim rolls, one roll stands,** and every game shows it: the host's game's for the world and its NPCs
  (leveled actors and loot, the weather, an NPC's line or idle, a script's roll), a player's own game's for its
  character (its idle, its swing, a pocket picked). Where Skyrim rolls by its player's level, it is the host's
  player's; a roll Skyrim makes by another level (an NPC's own) is as in a game alone. Each feature file names its own
  rolls.

## Not the same, on purpose

- **A player's own screen:** its menus, its own notices, its stealth eye, first or third person, its camera
  ([each player's own](../party/each-players-own.md) R2, R8). What the story takes from the screen is the party's
  ([the party's](../party/the-partys.md) R10).
- **What is one player's:** its progress, what it carries, spends and earns, its statistics
  ([each player's own](../party/each-players-own.md)). The others see what shows of it and get none of it. Its
  character itself is the same on every game, what it is made of included ([actors](../features/actors.md)'s list).
- **Exact places, poses and moments:** alike to the eye and a little later ([close enough](close-enough.md)).
- **Where no player is:** a game need not hold a place its player is not at; a player finds it as it is on
  arriving ([arriving later](arriving-later.md) R1).
- **What nobody looks at:** an actor nobody sees need not animate, and one far from the host's player may be coarser
  ([close enough](close-enough.md) R5).
- **Motion nothing depends on:** a blast's debris and how what it scatters flies ([physics](../features/physics.md)
  E4), a plant's or a banner's sway, a mill's log, a model's own looping animation. Each runs on its own game. Where
  an object a player can take or move comes to rest is still the same on every game
  ([physics](../features/physics.md)'s list).
- **Critters:** a butterfly, a moth, a fish, a bird. Each game has its own, where it likes.
- **Ambient things:** rain and snow as they fall, lightning, footsteps and other ambient sound, blood on the
  ground. Each game's own.
- **What no player can see:** the id a game gives a thing made in play, a name's letter case (E4, E5), Skyrim's
  bookkeeping flags.
- **Mods' looks and an animation mod's own random picks:** out of scope, and so is what a plugin or a mod's
  script on a guest's game reads of the world or hears of its events: "the same" is what a player perceives.

Checked by: as a whole, two comparisons that every test leans on. In the fast tests, the actor comparison that the
flows of 39 `GameTests` files wait on after their steps (`Party::Agree`): each actor is on every other game
exactly once, with its name, last animation, health, magicka and stamina (within 1), body pose where both games
draw it (within 20 units), cell, place (within 64 units), life, enabled state, what it wears, its drawn state, what
it carries and where it looks, and no guest shows an actor the host's game never had; `GameTests "[desync-checks]"`
and `"[culled-pose]"` check that the comparison itself catches a wrong animation, name, value, pose or drawn state
and passes an undrawn skeleton. The fast tests' object comparison (`Party::Differences`: every reference in the
cells both games hold) is asked by three files only (`world_flows.cpp`, `loose_item_flows.cpp`, `wait_flows.cpp`).
On the duo, the runner's end comparison after every scenario (`scripts/coop_harness/runner.py`,
`comparisons.py`): the guest has the host's weather, date and hour (within 0.05 h); every actor agrees
(differences that last 0.8 s: its place within 50 units or on its last half second of path, its facing within
0.35 rad, its values within 1, its pose within 20 units where drawn, what it wears, its effects' looks, its name
and race, dead, drawn, seated); two menus on one conversation show the same options (1 s of grace); and every
reference in the loaded cells agrees (differences that last 3 s: its base, cell, flags, place within 1 unit, turn
within 0.01 rad, scale, 3D, lock, open state, owner, items, its bodies within 2 units, its graph's variables).
Only a world difference new since the batch's start fails, and a scenario tagged `own-checks` only notes them. The
scenario `world-changes-reach-guest` makes each change the host's console can make to an object (disable, enable,
move, turn, scale, lock, open, add items, give an owner, create), one at a time, then compares the whole loaded
world; `coop_test.py desync` and `world-diff` run the two comparisons by hand. R3 `GameTests "[guest-own-npc]"`,
on the duo `guest_shows_only_hosts_npcs`, `guest-spawns-no-critters`, `guest-location-change-starts-story`. R5 is
checked roll by roll in the feature files; the weather and the hour are [time](../features/time.md)'s list.
Everything else is each feature's own checks, named in its file beside its list.

Nothing checks: two guests against each other in Skyrim (the duo is a host and one guest); the story, the global
variables and what is the party's in the end comparison (only their own scenarios read them); what the end
comparison leaves out as each game's own (a projectile or a hazard in flight, a blast's debris, a critter and its
markers, where a loose item no player carried lies, a plant's sway); an actor's place closer than 50 units (64 in
the fast tests), though [close enough](close-enough.md) is judged by eye; sound, in either comparison; that a
difference does not last (R4), beyond what an actor wears (`UnitTests "[equipment-repair]"`, `GameTests
"[outfit-rebuild]"`): the comparisons only pass over a difference shorter than their window; a roll made again (a
cell's respawn), a critical hit, or any roll no feature file names (R5).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what bears on the rule as a whole and no feature file holds.

- **E1. Each game rolls its own weather, for its own player's region.** `Sky::UpdateWeather` 26231 runs every
  frame: when its player's weather region changed (the interior's sky region 19007, else the region kept by
  41264) or the climate's interval passed, it takes a weighted pick of the region's list
  (`TESWeatherList::PickWeighted` 20433), then gives every region a weather that fits the one shown
  (`TESRegion::SetCurrentWeather` 16448, a roll of its own list where the shown one is not in it). A script's or
  the console's weather (26241, 26243) is no roll, and a forced one expires after the same interval. A load sets
  every region again. *Read (IDA, 1.7.104, `weather.md`, date not recorded).*
  Elapsed hours in 26231 wrap by adding 24 whenever `lastWeatherUpdate > currentGameHour`, so any backward step of
  `currentGameHour` reads as nearly a full day passed (exceeding the climate interval of at most 23 hours) and drops
  `overrideWeather` at once. *Read (IDA, 1.7.104, date not recorded, `weather.md`, "What it means for coop"); measured
  there (at timescale 2000, stepping the hour back dropped the override and rolled weather about once a second).*
  The world map's camera forces a weather of its own as an override (`Sky::ForceWeather` 26243, called from RVA
  0x9A04EF), so while its map is open a game's sky shows that one. *The caller read (IDA, 1.7.104, date not
  recorded, `weather.md`); that it is the weather with form id 0xA6858 stated in `Code/engine/Sky/Sky.h`
  (`kWorldMapWeather`), not said how.*
- **E2. Each game counts its own time.** `Calendar::Update` 36291 adds its game's frame seconds, times the
  `TimeScale` global, to `GameHour` and derives the date and `GameDaysPassed` from it; a wait or a sleep (40485)
  and a fast travel (40445) are the same call with a bigger step. *Read (IDA, 1.6.1170, checked 2026-10-20,
  `calendar.md`).*
- **E3. A critter is moved by the game whose script launched it, on that game's frames.** `TranslateTo` and
  `SplineTranslateTo` 56237 put the reference on its cell's list (19417), and `TESObjectCELL::UpdateTranslatingRefs`
  18898 advances it each frame by this game's frame seconds (12810). Nothing else moves a critter, and its script
  places and moves its own landing markers. *Read (IDA, 1.7.104, 2026-11-21, `physics.md`, "A translating
  reference").*
- **E4. What a game makes in play gets an id of that game's own.** Created forms (ids from 0xFF000000) are numbered
  by the game that makes them: a dropped item, a summon, a script's placed object, a leveled actor's temporary NPC.
  *Stated in `form-state.md` (2026-10-20), not said how. Measured 2026-11-21 (actors' E8: a game's own familiar
  under a form id of its own).* An exterior cell with no plugin record is made by the game that needs it, under
  such an id too: a form made in play takes `TESDataHandler::GetNextID` in `TESForm`'s constructor (14593), and the
  player's travel outdoors (`PlayerCharacter::PlaceInExterior` 40745) makes the cell at its target's grid when the
  worldspace has none. *Read (IDA, 1.7.104, 2026-12-11, `form-state.md`, "Form ids inside the data"); other places
  that make such cells not read.*
- **E5. A name's letter case is each game's own.** A form's name and a reference's own name are pooled strings
  (`BSFixedString`, set by 69165), and the pool ignores case: a name reads back in the spelling that game pooled
  first. *Stated in `leveled-npc-copy-names.md` and `engine-names.md`, from CommonLibSSE-NG's headers, not said
  read. Measured (the first note, date not recorded): Rabbit and rabbit, Wolf and wolf, Mudcrab and mudcrab
  between the two games.*

Not listed, said in the feature files, each a thing a game does by itself: it runs every NPC it has, on its own
clock, and makes a summon or a script's actor where the effect or the script runs
([actors](../features/actors.md)'s E7, E8); rolls its own leveled actors and loot
([actors](../features/actors.md)'s E1, [items](../features/items.md)'s E1); draws its animation picks from one
generator a graph, steps a far graph in chunks and leaves a culled skeleton in its last pose
([animation](../features/animation.md)'s E5, E7, E8); moves an NPC its player does not see without collision or
animation ([movement](../features/movement.md)'s E5, E6); picks and times an NPC's line
([dialogue](../features/dialogue.md)'s E7); changes locks as its cells load, does a stage's work where the stage
is set, starts its own quests and steps an object's graph only while its camera shows it
([world](../features/world.md)'s E3, E4, E5, E9); spins a blast's push at random, simulates a get-up and sets a
script's motion type where the script runs ([physics](../features/physics.md)'s E4, E8, E9); regenerates every
actor it has ([combat](../features/combat.md)'s E7); has its NPCs ask only about its own player
([stealth](../features/stealth.md)'s E1); and on a load puts back every form its save does not list
([session](../features/session.md)'s E3). Left out as not read: that a model's own looping animation (a banner,
a mill's log, a fish) runs on each game's clock is inferred from the duo's runs
(`scripts/coop_harness/common.py`, `docs/bugs.md`), and no note reads Skyrim's random number generator, a
critical hit or a lock's roll.
