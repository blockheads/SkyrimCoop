# Glossary

Use these terms in code, comments and docs. The [layer table](../architecture.md#the-layers) shows where the code lives.

## The session

| Word | Means | In code |
|---|---|---|
| **host** | The game everyone joins. It runs the world and NPCs and orders everyone's shared actions | `Game::Host` |
| **guest** | A game that joins the host and runs its own player's character | `Game::Live` with `host` unset |
| **party** | All players in the session, including the host player | [`Session`](../../Code/sync/core/Session.h) |
| **player** | A person in the party | `PlayerId` |
| **this game's player** | Skyrim's own player, form `0x14` on each game | `PlayerCharacter::Get()` |

[`Game::Live`](../../Code/sync/game/Game.h) handles input and presentation on every game.
Only the host constructs the shared writers in `Game::Host`.

## Actors

| Word | Means | In code |
|---|---|---|
| **owner** | The game that simulates an actor. The host owns NPCs and each player's game owns their character | `ActorRole::owner` |
| **local** | An actor this game owns | `ActorMode::Local` |
| **copy** | This game's representation of an actor owned by another game | [`Copies`](../../Code/sync/copy/Copies.h), `ActorMode::Copy` |
| **other player** | Another player's character shown here as a copy | `CopyKind::Player` |
| **hold** | A player's grip on an object. The holder's game supplies its motion | `Grip` |
| **claim** | A role the host reserves for one actor life during a ride or kill move | [`Activities`](../../Code/sync/party/Activities.h), `Claim` |
| **guest scripts** | The host tracks which guest started a script so calls such as `Game.GetPlayer()` can refer to that guest | [`ScriptCause` and `Addressed`](../../Code/sync/scripts/rules/Invocation.cpp) |

A **writer** supplies updates for a particular operation. [`BodyTrack::writer`](../../Code/encoding/Values/BodyMotion.h)
identifies the game moving a physics body. When a guest drives a horse owned by the host,
[the rider's game supplies motion and animation](../../Code/sync/game/Riding.cpp).

## Messages

| Word | Means | In code |
|---|---|---|
| **request** | Input sent to the host, including the host player's own input | `Request*`, `RequestMessage` |
| **notify** | A message from the host to one or more games | `Notify*`, `NotifyMessage` |

[`ActorLife`](../../Code/encoding/Values/Identity.h) pairs a subject (`SubjectId`) with one life (`LifeId`).
`WorldId` identifies the current load. [`StoryId` and `CharacterId`](../../Code/encoding/Values/WorldSave.h)
identify the world and character across loads.

## Historical names

The project adopted “host” and “guest” on 2026-10-20. Older notes use “client” or “peer” for a guest
and “remote player” for another player. The plugin's `ClientPch.h` applies to hosts and guests alike.
See `dc4d621a2` for the former host and guest services, engine bridges and `RemoteComponent`.
