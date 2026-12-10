# Which player

Part of the party model: who owns what when several players are the one Dragonborn. Skyrim has one player, so
whatever picks "the player" picks one: whom an NPC attacks, turns to or looks at, whom a forced conversation goes to,
beside whom a dead player comes back. With several players, one ladder makes every such pick. A feature that has to
pick a player points here and names only its claim.

[Who "the player" is](who-the-player-is.md) says which player a script or a condition means; this file says which
one is picked where one of several has to be.

## Requirements

- **R1. One ladder picks the player.** In this order, the first that applies:
  1. *The player it concerns:* the one whose deed set it off ([who the player is](who-the-player-is.md) R2).
  2. *The player with a claim:* the feature says what the claim is (R2).
  3. *The nearest player:* nearest to what picks (the NPC, the object, the dead player's body), when the pick is
     made. What has no place has no nearest.
  4. *The host's player.*
- **R2. A feature names only its claim.** One with none starts at the nearest. The claims:
  - *Whom an NPC fights:* who hurt it most ([combat](../features/combat.md) R1).
  - *Whom a speaker turns to:* who started the conversation, then who picked the line
    ([dialogue](../features/dialogue.md) R7).
  - *Whom a follower follows:* who recruited it, or who last told it to follow ([followers](../features/followers.md)
    R2).
  - *No claim:* a forced conversation ([dialogue](../features/dialogue.md) R8), an idle NPC's glance
    ([head tracking](../features/head-tracking.md)), beside whom a dead player comes back
    ([respawn](../features/respawn.md) R2), whom a dead player watches first
    ([spectating](../features/spectating.md) R1), an NPC the story sends after the player, and a script nobody's
    deed set off that acts on one player ([who the player is](who-the-player-is.md) R3).
- **R3. A player it cannot be is skipped.** One who is dead or has left the session, one not in what is picked for
  (a speaker turns only to a player in the conversation), and, where Skyrim asks that an NPC has detected its
  player, one the NPC has not detected ([stealth](../features/stealth.md) R1).
- **R4. A pick that no longer holds is made again.** When the picked player dies, leaves or drops out of what it was
  picked for, the pick moves down the ladder at once and is never left on nobody. Where Skyrim itself picks again
  (an NPC in a fight weighing who hurt it), the ladder is asked again each time.
- **R5. Three things are not picked by the ladder.**
  - *The story's choice box* is the host's player's to answer, wherever the players stand
    ([who the player is](who-the-player-is.md) R7).
  - *A player who strays or joins elsewhere* is brought to the host's player, whose game has the place loaded
    ([travel](../features/travel.md) R2, R3).
  - *What is not a pick at all:* a question asked of the party is answered for any player
    ([who the player is](who-the-player-is.md) R3), and what the party is given every player gets
    ([the party's](the-partys.md)).

Checked by: a claim, then the nearest `GameTests "[party-aggro]"`, `UnitTests "[party-aggro]"`, on the duo
`party-aggro-host-first` (a fight), `GameTests "[dialogue][ai][headtrack]"` (a speaker); R3 and R4
`HostAuthorityTests "[Dialogue]"` (whom a speaker faces when a player leaves), on the duo `follower-switches-anchor`,
`follower-anchor-dies`;
R5 on the duo `story-box-host-answers`, `GameTests "[join][join-placement]"`. Nothing checks the ladder as one rule:
the nearest player for a forced conversation (today it goes to the host's player, `dialogue-npc-starts`), for an idle
glance, for a respawn or a first watch with the living players apart, or for a script nobody's deed set off (today
the host's player).

## Engine facts

None of its own. Each game's Skyrim picks its own player wherever it picks "the player"; what that does in each
case is in the file of the feature that picks ([head tracking](../features/head-tracking.md) E5 for a glance,
[combat](../features/combat.md) for a fight, [dialogue](../features/dialogue.md) for a forced greeting).

## Open questions

- **How "nearest" is measured.** In a straight line, also through a wall or from another floor, or the nearest that
  can be reached or seen?
- **A nearer player arriving.** Does a pick with no claim move when another player comes nearer (an idle glance,
  an NPC sent after the player), or does it stay until R4 ends it?
