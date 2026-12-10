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
| head-tracking.md | where an actor looks and turns its head | `todo` |
| [session.md](session.md) | hosting, joining, joining late, leaving, rejoining, saves and loads | `done` |
| [actors.md](actors.md) | who exists where: NPCs and players appearing, their looks, names, what they wear and hold | `done` |
| [movement.md](movement.md) | where an actor is and how it gets there | `done` |
| [combat.md](combat.md) | hits, damage, health and other values, staggers, friendly fire, who NPCs fight | `done` |
| [death.md](death.md) | dying, bodies, revival, the party's wipe | `done` |
| [magic.md](magic.md) | spells, shouts, effects, enchantments | `done` |
| [items.md](items.md) | inventories, containers, loose items, gold, what the party shares | `done` |
| world.md | quests, scripts, world state, doors, levers, locks, traps, plants | `todo` |
| dialogue.md | talking to NPCs, scenes and cutscenes | `todo` |
| crime.md | crime, bounties, guards, stealth | `todo` |
| followers.md | followers, horses the party owns, markers | `todo` |
| travel.md | fast travel, cell changes together, time, waiting, weather | `todo` |
| mounts.md | riding, a second rider | `todo` |
| tools.md | chat, shared settings, dev commands, bug reports | `todo` |

## Second pass

Once every file exists, the lines between them are drawn again: the first pass followed today's features, and some
things sit in two files or in none. Seen so far:

- **An actor's stats:** level, skills and perks are in actors; health, magicka and stamina in combat; known spells
  in magic; factions in crime. One line is needed for which file owns what an actor is made of.
- **Drawn, sneaking, sitting, blocking:** as a look in actors and animation, as a state in combat.
- **Who gets a kill:** combat has it; death could.
- **Vampirism and beast forms:** the condition is magic's, the form's look actors', keeping it session's.
- **An actor being solid:** movement has it; physics could.
- **What a joiner sees:** session says "all of it", and each file repeats it for its own things.

## Waiting for their feature's file

Found while extracting another feature; each goes into its own file when that is written.

- **World:** a lever, lid or door ends at the same pose on every game, also for a player who joins after; a plant
  one player picks is picked on every game; a reference a script moves follows on every game; a trap hurts the
  player under it, whoever tripped it; a script waiting for an animation to end is answered; a joiner has the
  host's quests with no stage's script run again;  A script that counts "the player's" hits counts any player's. What a death sets off (a script, a quest stage) runs once. A spell a statue, a trap or a hazard casts lands on the player in it, once. What the story grants besides items (skill levels, a perk) goes to every player once.
- **Head tracking:** an actor looks at and turns its head to the same target on every game.
- **Dialogue:** a joiner is in a conversation under way at its step; a conversation ends on every game when its speaker goes; another player's character offers no
  Talk prompt. A seated actor can be talked to on every game. A menu on an actor closes when it dies. Barter or training opens only for the player who picked the line.
- **Crime:** another player's character offers no Pickpocket prompt; an actor's factions answer the same on every
  game; a joiner has the party's bounty; the witnesses of a player who left drop its crime. A player's blow on another player is no crime; a paid fine ends a guard's fight with the whole party; a
  player's stealth eye shows what the host's NPCs detect of it. An NPC that has not detected a player does
  not know of it, whatever it knows of the other players (stealth). A player's invisibility counts for what the host's NPCs see and hear of it. A theft is judged by who saw the thief, wherever the other players stand; a confiscation takes the stolen items
  of the player who chose it; a fine comes out of the payer's own gold.
- **Followers:** a follower whose player leaves falls back to the host and is that player's again on its return; a
  player's marker on the others' maps goes when it leaves. A follower whose player is dead follows a living player until that player is back. A follower's trade opens for the player who asked; a hire fee is paid once, by the hirer.
- **Travel:** the party stays together: a player who joins or strays is brought to it; a joiner has the host's
  date, time and weather. An arriving player is put on a clear floor beside the party, and players arriving on one spot pass through each
  other until one walks off. A dead player goes along with the party's travel and stays dead. An open menu (inventory, a book, barter, a lock) does not stop the world for the others.
- **Mounts:** a horse has one driver; a horse whose rider leaves is the host's again where it stands; a joiner sees
  who rides what. A rider is where its mount carries it. Two players on one horse do not hit each other. A summoned horse is ridden like any other.
- **Tools:** a setting the party shares reaches every game (`/killmove` odds); guests play at the host's
  difficulty; the party's list shows each player's name and level; resting objects stay at rest at any frame rate,
  in single player too (an engine fix). Every game's chat says a player joined, died and left, and names the killer.
