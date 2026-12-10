# Architecture

How the code is organised, and why. One page; the details live in [docs/design/](design/).

## The idea

The host's game is the only authority. It owns every NPC and the world. Each guest owns only its own player.
There is no server. The words (host, guest, owner, copy) are in [the glossary](design/glossary.md).

## The layers

```
plugin    starts everything, wires the parts together
   |
hooks     what we do to Skyrim: hooks, bridges, our calls on engine objects
   |  \
   |   sync      what to send, what to accept, what to show
   |     |
engine   |  Skyrim as reversed: its structs and functions, nothing of ours
         |
      encoding  the messages and how they go on the wire
```

**A layer may only use the layers below it.** That one rule is the architecture. `hooks` sits on both `engine` and
`sync`; `engine` and `sync` never see each other.

| Layer      | Holds                                              | Knows about Skyrim? |
|------------|----------------------------------------------------|---------------------|
| `plugin`   | SKSE entry, start-up, crash handler, UI            | yes                 |
| `hooks`    | our hooks, the ports' real side, event sinks       | yes                 |
| `engine`   | typed engine structs and functions, thin wrappers  | yes                 |
| `sync`     | every decision the mod makes                       | no                  |
| `encoding` | messages, shared structs, the wire buffer          | no                  |
| `network`  | the enet transport                                 | no                  |

`sync` never sees Skyrim, so it builds and runs on Linux in seconds, with no game. Most work happens there.

## How sync talks to Skyrim: ports

`sync` cannot call the engine, so each feature says what it needs in a small interface, a **port**.
`hooks` implements it, on the engine. The tests implement it too, with a fake.

```
sync/crime/CrimeService       "did anyone see that theft?"
        |  calls
sync/crime/ICrimeBridge       the port: a few methods, no Skyrim types
        ^  implemented by
hooks/Bridges/CrimeBridge    the real one: asks Skyrim's witnesses
tests/games/FakeCrime         the fake one: witnesses the test sets up
```

Hooks go the other way. A hook in `hooks` sees something happen and reports it as an event. It makes no decision.

## One folder per feature

Everything for a feature sits together:

```
sync/crime/
  CrimeService.h/.cpp     runs in every game
  HostCrime.h/.cpp        only the host runs this
  HostEye.h/.cpp          only the host runs this
  GuestEye.h/.cpp         only a guest runs this
  ICrimeBridge.h          the port
  CrimeRules.h            pure logic
  CrimeRules_test.cpp     its unit tests
```

Host-only code is in `Host*` files and guest-only code in `Guest*` files. Neither asks "am I the host?".

The folders in `sync`:

| Folder        | Holds                                                     |
|---------------|-----------------------------------------------------------|
| `core`        | what every feature uses: transport, session, ids, records |
| `game`        | wires the features into a host's or a guest's game        |
| `join`        | joining, save transfer, saves, Steam                      |
| `travel`      | the party travelling together, the map, markers           |
| `characters`  | spawning, who owns an actor, claims, looks                |
| `mounts`      | riding, riding along, getting off                         |
| `movement`    | snapshots out, how a copy moves                           |
| `animation`   | how a copy animates                                       |
| `actorstate`  | actor values, actor state, AI state, perks                |
| `followers`   | followers                                                 |
| `combat`      | hits, aggro, kill moves, traps                            |
| `magic`       | spells and their effects                                  |
| `death`       | dying, spectating, respawning                             |
| `items`       | inventory, containers, party items, recipes               |
| `world`       | world state, doors, levers and other objects              |
| `physics`     | loose bodies and ragdolls                                 |
| `time`        | the clock, weather, time scale, waiting and sleeping      |
| `dialogue`    | conversations                                             |
| `scripts`     | Papyrus, quests, cutscenes                                |
| `crime`       | crime, bounty, stealth                                    |
| `tools`       | dev commands, bug reports                                 |

Two rules keep this simple:

- `core` uses no feature. A feature may use `core` and, sparingly, another feature. Only `game` uses them all.
- Something goes in `core` only when three or more features need it.
- Shared protocol pieces by sync kind (`properties/`, `requests/`) and how features declare what they sync are in [sync-kinds.md](design/sync-kinds.md).

## How a message flows

```
a guest's service sends a request
  -> the network -> the host's rule for it (a Host* file)
  -> the host notifies the other games
  -> each game's service applies it
```

The host's own game takes the same path, without the network.

## The tests

| Tier | What                                          | Needs Skyrim? | Time    |
|------|-----------------------------------------------|---------------|---------|
| 1    | unit tests of pure logic                      | no            | seconds |
| 2    | whole games in one process, on a fake engine  | no            | seconds |
| 3    | two real Skyrims side by side ("the duo")     | yes           | minutes |

Tiers 1 and 2 run on every change (`scripts/check.sh`). More in [design/testing.md](design/testing.md).

## Where things are

| Layer    | Folder          | Target                                  |
|----------|-----------------|-----------------------------------------|
| `plugin` | `Code/plugin/`  | `SkyrimCoopPlugin` (with `hooks`)       |
| `hooks`  | `Code/hooks/`   | built into the plugin                   |
| `engine` | `Code/engine/`  | `SkyrimCoopEngine`, linked in the plugin |
| `sync`   | `Code/sync/`    | `SkyrimCoopSync`, also in `GameTests`   |
| harness  | `Code/harness/` | test builds of the plugin only          |

- **A file's folder is its layer and its feature.** Includes say it: `<crime/CrimeService.h>`, `<core/World.h>`.
- **`sync` cannot see Skyrim.** It builds with no engine folder on its include path, and `scripts/check.sh` fails on
  an include that breaks a layer rule (`scripts/check_layout.py`).
- **`engine` cannot see us.** It builds with no hooks, sync, plugin or harness folder on its include path, and
  `check_layout.py` fails on an engine file that includes one or names our hooks' words (`Hooks::`, `World`, ...).
- **One wiring.** `World` takes an `IEngine` (`Code/sync/core/IEngine.h`): every port in one place. The plugin passes
  Skyrim (`Code/plugin/SkyrimEngine.cpp`); the tests pass the fake. The same `World`, `HostService` and `GuestService`
  run in both.
- **`engine` keeps Skyrim's own groups** (`Forms/`, `AI/`, `Magic/`, ...), not our features. `hooks` keeps the same
  groups for now (`hooks/Combat/`, `hooks/Misc/`, a struct's hooks in `<Name>Hooks.cpp`); our side of each port is in
  `hooks/Bridges/`.

Not done yet:

- `hooks` is in the engine's groups, not yet in feature folders like `sync` (`hooks/items/`, `hooks/combat/`, ...):
  the move kept every file's path, so no include changed (`docs/design/engine-split.md`, PR B).
- `IActorBridge` is eight parts, one per feature (`combat/IActorCombat.h`, `magic/IActorMagic.h`, ...), joined in
  `sync/ports/IActorBridge.h`. Most services still take the whole of it, not their part.
- Seven ports are one header with two `.cpp` files (the engine's and the tests', picked by the linker), not an
  interface: `scripts/PartyNatives.h`, `PlayerNatives.h` and `SystemQuests.h`, `core/RunningGame.h`,
  `MainLoopTasks.h` and `ItemIds.h` (`CreatedItems`), `combat/ActorUpkeep.h`. They work and are kept: a target
  that links all of `sync` (`GameTests`) must define each, in `Code/tests/games/Seams.cpp` or `HostSeams.cpp`.
- `CharacterService` (spawn, ownership, discovery, presence) is one class in four files (`CharacterServiceSpawn.cpp`,
  `...Placement.cpp`, `...Looks.cpp`). Speech, mounts, movement and the graph stream are services of their own
  (`dialogue/SpeechService`, `mounts/MountService`, `movement/MovementService`, `animation/GraphStreamService`); its
  frame calls movement's two rounds in order. A player's looks stay: a spawn carries them, and they use its reads.
