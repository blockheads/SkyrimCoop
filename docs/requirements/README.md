# Requirements

What the mod has to do, extracted from the code, its tests and the engine notes (started 2026-12-10). The rewrite of
`Code/sync/` is judged against these, not against today's code. One file per feature, all in the same four parts.

## The base

Skyrim's own behaviour in a single-player game is the requirement unless a file says otherwise. A feature file lists
only what playing together adds or has to choose: what every game sees, who gets the credit, what happens when two
players want the same thing.

A requirement is true of any design. Three tests before writing one:

- It names nothing we invented (a pair, a lock, a copy's stream, a message). Skyrim's own words are fine.
- It would still be needed if the feature were built another way. If it exists only because of how we built it, it
  is a decision (D) or a fault, not a requirement.
- It belongs to this feature. "The body lies alike on every game" is physics, whatever dropped the body.

## A feature file

Two parts, and nothing about how the mod is built today: no decisions, no messages, no faults of the current design.
That knowledge stays where it is (the code, its tests, `docs/re/systems/`); a file here has to read the same after a
rewrite.

1. **Requirements (R).** What a player sees or what must hold, each one checkable, then one line naming what checks
   them: the fast tests' tag and the duo scenarios, by name only. A requirement nothing checks is marked
   **untested**; a duo scenario alone is a baseline, not proof.
2. **Engine facts (E).** What Skyrim does that no design can change, each with its function id and how it is
   known: **read** (the code in IDA, with the date) or **measured** (seen on the duo, with the scenario). A sentence
   with "cannot" or "has to" in it is a conclusion of ours and does not belong, unless the code read says so.
   Skyrim's own behaviour that constrains no choice is the base, not a fact to list.

A file may end with **Open questions**: what the sources do not settle and a person has to decide.

The project's standing constraints (the host's game is the only authority, no server, both runtimes) are in
`CLAUDE.md` and are not repeated per feature.

## How a file is extracted

- The test names and the scenarios' `DOC` lines are the raw statements. Most describe mechanism: about four in five
  fold into a requirement or are dropped.
- A statement that names a message, a component or a service is never a requirement.

## Inventory

By what a player does, not by today's folders (a file here has to outlive them). Status: `done`, `next`, `todo`.

| File | What it covers | Status |
|---|---|---|
| [kill-moves.md](kill-moves.md) | finishing animations | `done` |
| [animation.md](animation.md) | how an actor's body looks and moves | `done` |
| [physics.md](physics.md) | loose objects, ragdolls, bodies | `done` |
| session.md | hosting, joining, joining late, leaving, rejoining, saves and loads | `next` |
| actors.md | who exists where: NPCs and players appearing, their looks, names, what they wear and hold | `next` |
| movement.md | where an actor is and how it gets there | `todo` |
| combat.md | hits, damage, health and other values, staggers, friendly fire, who NPCs fight | `todo` |
| death.md | dying, bodies, revival, the party's wipe | `todo` |
| magic.md | spells, shouts, effects, enchantments | `todo` |
| items.md | inventories, containers, loose items, gold, what the party shares | `todo` |
| world.md | quests, scripts, world state, doors, levers, locks, traps, plants | `todo` |
| dialogue.md | talking to NPCs, scenes and cutscenes | `todo` |
| crime.md | crime, bounties, guards, stealth | `todo` |
| followers.md | followers, horses the party owns, markers | `todo` |
| travel.md | fast travel, cell changes together, time, waiting, weather | `todo` |
| mounts.md | riding, a second rider | `todo` |
| tools.md | chat, shared settings, dev commands, bug reports | `todo` |

## Waiting for their feature's file

Found while extracting another feature; each goes into its own file when that is written.

- **Actor state:** an actor that looks seated, drawn, sneaking or blocking is so to the game showing it (the
  crosshair takes a seated NPC; a sneaking player is heard as its owner is).
- **Movement:** an actor on another game never steps back, stalls or shakes over a slow or lossy connection; a jump
  rises and falls once; a player standing still stands at the same height on every game.
- **Combat:** a blow's reaction (a stagger) plays once.
- **Death:** an actor's death comes after everything it did before it; a revived player stands again; a dead
  player's body can be dragged like an NPC's.
- **Dialogue, AI:** an actor looks at and turns to the same target on every game.
- **Scripts:** a script waiting for an animation to end is answered even when its own game shows the actor to nobody.
- **Objects:** a lever, lid or door ends at the same pose on every game, also for a player who joins after; a plant
  one player picks is picked on every game; a reference a script moves along a path follows on every game.
- **Items:** a dropped item is one item on every game, and when two players reach for it one gets it.
- **Traps:** a physics trap hurts the player under it, whoever tripped it.
- **Session:** a player leaving leaves nothing stuck: whatever its actors were doing with others ends, what it
  carried or dragged is free, and the others carry on.
- **Settings:** a setting the party shares reaches every game (`/killmove` odds).
- **Engine fixes:** resting objects stay at rest at any frame rate, in single player too.
