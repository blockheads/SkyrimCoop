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

## The four parts of a feature file

1. **Requirements (R).** What a player sees or what must hold, in the glossary's words, each one checkable. No
   mechanism: "the victim dies once, at the blow, on every game", never "the lock carries the action".
2. **Engine facts (E).** What Skyrim does that the design cannot change, each with its function id and how it is
   known: **read** (the code in IDA, with the date) or **measured** (seen on the duo, with the scenario). A sentence
   with "cannot" or "has to" in it is a conclusion of ours: it goes under decisions unless the code read says so.
   Skyrim's own behaviour that constrains no choice of ours is the base, not a fact to list.
3. **Who decides, and what crosses.** Which game has the say for each part, and what has to travel between games,
   named by kind (`docs/design/sync-kinds.md`: existence, property, stream, event, request, lock).
4. **Today's decisions (D).** How the current code meets the requirements where there was a choice. Free to change;
   listed so a rewrite drops them on purpose, not by accident.

Each R and E names its evidence: the fast test (`GameTests`, `UnitTests`, `HostAuthorityTests`) or the duo scenario
that states it. An R with no fast test is marked **untested**; a duo scenario alone is a baseline, not proof.

## How a file is extracted

- The test names and the scenarios' `DOC` lines are the raw statements. Most describe mechanism: about four in five
  fold into a requirement or become a D.
- A statement that names a message, a component or a service is never an R.
- An odd branch in the code with no test and no note is listed under **Unexplained** with its file and line: either
  an engine fact nobody wrote down, or dead weight.

## Inventory

`Code/sync/` by size (lines without tests), with where its behaviour is stated. Status: `done`, `next`, `todo`.

| Feature | Lines | Fast tests | Status |
|---|---|---|---|
| kill moves (in `copy/`, `combat/`, `animation/`) | about 600 | 47 | `done`: [kill-moves.md](kill-moves.md) |
| core (world, session, ids, records, router) | 5042 | 58 unit, 34 relay, 19 session | `todo` |
| physics | 3905 | 40 unit, 66 flows, 19 host | `todo` |
| join | 3213 | 19 unit, 33 flows | `todo` |
| characters | 3045 | 8 unit, 44 host | `todo` |
| scripts | 2770 | 44 unit | `todo` |
| animation | 2735 | 56 unit, 56 flows | `todo` |
| dialogue | 2544 | 21 unit, 17 flows, 43 host | `todo` |
| items | 2024 | 13 unit, 50 flows | `todo` |
| actor state, death | 2366 | 8 unit, 27 flows | `todo` |
| magic | 1567 | 16 unit, 7 flows | `todo` |
| travel, time, world | 4297 | 12 unit, 44 flows, 40 host | `todo` |
| combat, crime, followers | 2223 | 49 unit, 51 flows | `todo` |
| movement, copy | 1476 | 19 unit, 20 flows | `todo` |
| mounts | 950 | 1 unit, 33 flows | `todo` |

## Waiting for their feature's file

Found while extracting another feature; each goes into its own file when that is written.

- **Animation and physics:** every animation and every body looks alike on every game (from kill moves: the clip in
  step, the victim falling and lying in the same place).
- **Session:** a player leaving leaves nothing stuck: whatever its actors were doing with others ends, and the others
  carry on.
- **Settings:** a setting the party shares reaches every game (`/killmove` odds).
