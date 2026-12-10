# The same on every game

The most general of the general rules: what there is in the world, and how it is, is the same on every game. Every
feature leans on it and only lists what it covers there, under "The same on every game".

## Requirements

- **R1. Every game has the same things, in the same state.** The same actors, objects and items exist on the host's
  game and on every guest's, and each is on one game as it is on the others: what a player can see or hear of it,
  and what a player can do with it. It holds between any two games, two guests' as well. Each feature's file lists
  what this covers for it.
- **R2. A change reaches every game.** Whatever changed it (a player, an NPC, a script, the console, or Skyrim by
  itself: a timer, a schedule, a cell's reset), wherever the players stand and whichever of them is looking. Nobody
  has to look, wait, travel or load for it; it is only as late as [close enough](close-enough.md) allows.
- **R3. No game adds to the world by itself.** None shows an actor, an object, an item, a quest or an effect that
  the others lack. What a guest's game would make, start, move or change on its own (its NPCs living their day, the
  quests it would start, the loot it would roll, its own weather and clock) is not shown and counts for nothing,
  and neither does anything of the game a guest played before it joined ([arriving later](arriving-later.md)).
- **R4. Where games differ, the host's game is right about the world and each player's game about its own character.**
  Every NPC, every object, the story, the weather, the date and the hour are as the host's game has them. A player's
  character (where it is, what it does, how it looks, what it carries) is as that player's own game has it, and so is
  what that player rides, for as long as it rides, and what it moves with its own hands, until that has come to rest
  ([own game first](own-game-first.md)). The other games come to agree with that one, never the reverse, and a
  difference does not last: games that differ for a moment agree again with nobody doing anything.
- **R5. Where Skyrim rolls, one roll stands,** and every game shows its result. Whose roll:
  - *Who a leveled NPC or animal is,* each time it is rolled: the host's, at the host's player's level
    ([actors](../features/actors.md)).
  - *What a chest, a body or a merchant holds, and which item a placed leveled item is:* the host's
    ([items](../features/items.md)).
  - *The weather:* the host's, for the region a player is in.
  - *What the story starts by chance, and anything a script rolls:* the host's ([world](../features/world.md)).
  - *Which line an NPC says where it has several, and what it says unasked:* the host's
    ([dialogue](../features/dialogue.md)).
  - *Which animation plays where Skyrim picks among several* (an idle, a swing, a kill move's variant): the host's
    for an NPC, a player's own game's for its character ([animation](../features/animation.md),
    [kill moves](../features/kill-moves.md)).
  - *A chance in a blow, a spell or a player's own attempt* (an NPC's swing that may miss, a resistance, a
    pickpocket): rolled once, by the game that judges it ([combat](../features/combat.md),
    [magic](../features/magic.md), [own game first](own-game-first.md)).

  Any other roll follows R4: the host's for the world and its NPCs, a player's own game's for that player's
  character.

## Not the same, on purpose

So that nobody reads the rule too widely. Each is owned by the file named.

- **A player's own screen:** its menus, the notices about its own actions, its stealth eye, its view (first or
  third person) and its camera ([each player's own](../party/each-players-own.md) R2 and R8,
  [stealth](../features/stealth.md) R2). What the story takes from the screen is the party's
  ([the party's](../party/the-partys.md) R10). To the others a player is shown in third person
  ([animation](../features/animation.md) R2).
- **What is one player's:** its character's progress, what it carries, spends, earns and takes on, its statistics
  ([each player's own](../party/each-players-own.md)). The others see what shows of it (its looks, what it wears,
  a werewolf), not what it has.
- **What each player is offered to say** ([dialogue](../features/dialogue.md) R3).
- **Exact places, poses and moments:** alike is within a few units and a little later
  ([close enough](close-enough.md)).
- **The moment of arriving:** a moment as the game's files have it is accepted
  ([arriving later](arriving-later.md)).
- **Where no player is:** a game need not hold what is in a place its player is not at. The party is kept together
  ([actors](../features/actors.md) R1), and a player finds a place as it is on arriving.
- **An actor nobody is looking at** need not animate ([animation](../features/animation.md) R1), and **an NPC far
  from every player** may be shown more coarsely ([close enough](close-enough.md) R5).
- **A blast's push:** how a spell's blast or a shout spins and scatters loose objects, and the blast's own debris,
  is each game's, accepted as it plays today ([physics](../features/physics.md) E4).
- **Motion a game makes for itself that nothing depends on:** a plant's or a hanging animal's sway, a banner or a
  branch in the wind, a mill's turning log, a model's own looping animation. Each runs on its game's clock. No
  file owns these: they are what the duo's end comparison leaves out. Which critters there are is the host's
  ([world](../features/world.md)); where each is along its flight is an open question.
- **What no player can see:** the id a game gives a thing made in play, the letter case of a name (E4, E5), and
  the flags Skyrim keeps for its own bookkeeping (a reference a quest holds in memory, the mark on a reference
  something looks at: `docs/re/systems/form-state.md`). Whom an actor looks at is not among them
  ([head tracking](../features/head-tracking.md)).
- **Mods:** the looks mods add ([actors](../features/actors.md)) and an animation mod's own random picks
  ([animation](../features/animation.md)) are out of scope.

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
Only a world difference new since the batch's start fails, and a scenario tagged `own-checks` only logs them. The
scenario `world-changes-reach-guest` makes each change the host's console can make to an object (disable, enable,
move, turn, scale, lock, open, add items, give an owner, create), one at a time, then compares the whole loaded
world; `coop_test.py desync` and `world-diff` run the two comparisons by hand. R3 `GameTests "[guest-own-npc]"`,
on the duo `guest_shows_only_hosts_npcs`, `guest-spawns-no-critters`, `guest-location-change-starts-story`. R5 is
checked roll by roll in the feature files; the weather and the hour, which no feature file lists yet,
`HostAuthorityTests "[Weather]"`, `"[Time]"`, `GameTests "[world]"` (the flows of `clock_weather_flows.cpp`).
Everything else is each feature's own checks, named in its file beside its list.

Nothing checks: two guests against each other in Skyrim (the duo is a host and one guest); the story, the global
variables and what is the party's in the end comparison (only their own scenarios read them); what the end
comparison leaves out as each game's own (a projectile or a hazard in flight, a blast's debris, a critter and its
markers, where a loose item no player carried lies, a plant's sway); an actor's place closer than 50 units (64 in
the fast tests), against the few units [close enough](close-enough.md) asks; sound, in either comparison; that a
difference does not last (R4), beyond what an actor wears (`UnitTests "[equipment-repair]"`, `GameTests
"[outfit-rebuild]"`): the comparisons only pass over a difference shorter than their window; a roll made again
(a cell's respawn), a critical hit, or any roll no feature file names (R5).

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
  under a form id of its own).*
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

## Open questions

- **Critters.** The host's are the ones there. Must a butterfly or a fish also be at the same place on every game,
  or only be the same ones? No comparison looks at where they are.
- **An object nobody has touched.** Physics' list has a loose object lie the same on every game whatever moved it,
  its own fall included; the end comparison leaves out where an item no player carried lies, and `docs/bugs.md`
  lists such objects a few units apart as undecided. The same, or each game's own until someone moves it?
- **Ambient things no source names:** rain and snow as they fall, lightning, footsteps and other sounds, blood on
  the ground. Each game's own unless one is said to matter?
- **Rolls no note reads:** a critical hit, a lock, a merchant's restock. Does R5's last line settle them, and for
  the chance in a player's blow at an NPC is it the attacker's game that rolls, or the host's?
- **State only a mod would read.** Is "the same" judged by what a player perceives, or also by what a plugin or a
  mod's script on a guest's game reads of the world (an NPC's package, a global) and hears of its events (a hit's,
  a death's, a quest's stop: `docs/bugs.md` has a quest's stop that a plugin on a guest's game can miss)?
