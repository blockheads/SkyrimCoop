# Requirements

What the mod has to do, extracted from the code's tests and the engine notes (started 2026-12-10). The rewrite of
`Code/sync/` is judged against these, not against today's code. Many small files in three layers.

## The base

Skyrim's own behaviour in a single-player game is the requirement unless a file says otherwise. A file lists only
what playing together adds or has to choose.

A requirement is true of any design. Three tests before writing one:

- It names nothing we invented (a pair, a lock, a copy's stream, a message). Skyrim's own words are fine.
- It would still be needed if the feature were built another way.
- It is in the right file: said once, in the most general file it is true of.

The project's standing constraints (the host's game is the only authority, no server, both runtimes) are in
`CLAUDE.md` and are not repeated here.

## The three layers

A requirement goes in the first layer it fits.

1. **General rules** (`general/`): true of every feature, written once.
2. **The party** (`party/`): who owns what when several players are the one Dragonborn.
3. **Features** (`features/`): only what that feature adds beyond the first two.

### General rules

- [same-on-every-game.md](general/same-on-every-game.md): what there is, and how it is, is the same on every game.
- [arriving-later.md](general/arriving-later.md): whoever arrives later finds everything as it is now.
- [once.md](general/once.md): what happens, happens once.
- [own-game-first.md](general/own-game-first.md): a player's own actions answer at once; in doubt the player is
  trusted.
- [close-enough.md](general/close-enough.md): alike within 5 units, smoothly, a poor connection only makes it later.

### The party

- [the-partys.md](party/the-partys.md): what is shared (the story, quest items, the bounty, a fight, cutscenes).
- [each-players-own.md](party/each-players-own.md): what is one player's (character, loot, spending, experience).
- [between-players.md](party/between-players.md): what one player's character is to another player.
- [who-the-player-is.md](party/who-the-player-is.md): what "the player" means to quests and scripts.
- [party-payment.md](party/party-payment.md): a price the whole party pays together. **New**

### Features

Status: `done`, `todo`.

- [session.md](features/session.md): hosting, joining, leaving, saves and loads. `done`
- [actors.md](features/actors.md): who exists, how they look and what they are made of. `done`
- [animation.md](features/animation.md): what an actor's body plays. `done`
- [movement.md](features/movement.md): where an actor is and how it gets there. `done`
- [physics.md](features/physics.md): loose objects, ragdolls, bodies. `done`
- [combat.md](features/combat.md): hits and who an NPC goes for. `done`
- [stealth.md](features/stealth.md): sneaking and being detected. `done`
- [crime.md](features/crime.md): witnesses, guards, fines and jail. `done`
- [death.md](features/death.md): an actor dying; a player's real death. `done`
- [spectating.md](features/spectating.md): what a dead player does. `done`
- [respawn.md](features/respawn.md): coming back, and the party's wipe. `done`
- [kill-moves.md](features/kill-moves.md): finishing animations. `done`
- [magic.md](features/magic.md): spells, shouts, summons. `done`
- [items.md](features/items.md): containers, loose items, what an item is. `done`
- [world.md](features/world.md): quests, scripts, the world's objects. `done`
- [dialogue.md](features/dialogue.md): talking to NPCs. `done`
- head-tracking.md: where an actor looks. `todo`
- travel.md: load doors, fast travel, the party kept together, time, waiting, weather. `todo`
- mounts.md: riding, a second rider. `todo`
- followers.md: followers, markers. `todo`
- tools.md: chat, shared settings, dev commands. `todo`

## A file

No file says how the mod is built today: no decisions, no messages, no faults of the current design. A file has to
read the same after a rewrite.

A general or party file has **Requirements** (R) and what checks them.

A file or a requirement marked **new** is wanted and not in today's mod: nothing checks it, and the rewrite adds it.

A feature file has up to five parts:

1. **From the general rules.** The list of what the general rules and the party already say that applies to this
   feature, each with a pointer to the rule. Said there, not again here.
2. **Requirements (R).** Only what this feature adds beyond the general rules and the party.
3. **Checked by.** The fast tests' tags and the duo scenarios, by name only, for the list and for each R. A duo
   scenario alone is a baseline, not proof; what nothing checks is said.
4. **Engine facts (E).** What Skyrim does that no design can change, each with its function id and how it is
   known: **read** (the code in IDA, with the date) or **measured** (seen on the duo). A sentence with "cannot" or
   "has to" in it is a conclusion of ours and does not belong, unless the code read says so.
5. **Open questions.** What the sources do not settle and a person has to decide. Answered ones are written into
   the requirements and removed.

## How a file is extracted

- The test names and the scenarios' `DOC` lines are the raw statements. Most describe mechanism: about four in five
  fold into a requirement or are dropped.
- A statement that names a message, a component or a service is never a requirement.
- Before writing a requirement, check the general rules and the party: most "the same on every game", "once" and
  "whose is it" statements are already there, and the feature only adds a line to its list.

## Waiting for their feature's file

Found while extracting another feature; each goes into its own file when that is written.

- **Head tracking:** an actor looks at and turns its head to the same target on every game. An NPC that has not
  detected a player does not look at it; another player's character looks where its player looks. A speaker's head
  and body turn back when the conversation ends.
- **Followers:** the party has one follower between them, so its hire fee is a party payment (decided
  2026-12-10). It follows the player who recruited it: it falls back to the host when that player leaves and is
  that player's again on its return, and it follows a living player while that player is dead. A follower's trade
  opens for the player who asked. Each player is named on the others' maps, and its marker goes when it leaves.
- **Travel:** the party stays together: a player who joins or strays is brought to it. The date, the hour, the weather
  and slowed time are the same on every game, also for a joiner. An arriving player is put on a clear floor beside the
  party, moving nobody. A dead player goes along with the party's travel and stays dead. An open menu (inventory, a
  book, barter, a lock) does not stop the world for the others. A load door takes through the player who used it and
  never another player's character; any player's sleep is the party's rest to the story. A fine's release and a jail
  sentence are travel the whole party makes. A conversation ends on every game when the party travels.
- **Mounts:** a horse has one driver; a horse whose rider leaves is the host's again where it stands. A rider is
  where its mount carries it. A summoned horse is ridden like any other.
- **Tools:** a setting the party shares reaches every game (`/killmove` odds); guests play at the host's
  difficulty; the party's list shows each player's name, level and health. Every game's chat says a player joined,
  died and left, names the killer, and names who said which line. A guest's console command on the world changes
  the host's world for everyone. Resting objects stay at rest at any frame rate, in single player too (an engine
  fix).
