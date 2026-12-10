# Kill moves

A swing that Skyrim turns into a paired finishing animation between an attacker and its victim.

## Requirements

- **R1. One pair on every game.** A kill move any player or NPC starts plays on every game as one paired animation:
  both actors in it together, in the same clip. Evidence: `kill-moves-by-weapon` (duo); flows "A guest's kill move on a
  host NPC plays on the host's game with its own NPC", "A host's kill move on its own guard ... both copies enter".
- **R2. The victim dies once, at the blow.** On every game, whoever swings, with no frozen pose before it falls.
  Evidence: "Each kill move drops its victim at its clip's blow on every game, whoever swings"; `kill-move-drops-at-blow`.
- **R3. The body lies alike.** The victim falls from the clip's pose and comes to rest in the same place on every
  game. Evidence: "A guest's kill move's victim falls as the guest's physics drops it, on the host's game too".
- **R4. The kill is the attacker's.** Credit, and the death's killer, are the attacker on every game. Evidence: "...
  dies there at its blow, for the guest's player".
- **R5. One at a time.** An actor is in one kill move. Two attackers on one victim: the first plays, the other ends
  with no blow. Two players on each other: the first swing wins on both games. Evidence: "Two guests' kill moves on one
  NPC", "Two players' kill moves cross"; `kill-moves-cross`.
- **R6. A kill move that cannot happen is a plain swing.** A victim that cannot pair (dead, its AI off): the victim is
  never put in the move, and the attacker swings plainly. Evidence: "... with its AI off is refused: the guest ends its
  pair and swings plainly"; `frozen-wolf-kill-move`.
- **R7. Nobody is left in it.** After the move, a refusal, or a player leaving mid-move, both actors are out of the
  pair and act again; a victim whose attacker left is alive. Evidence: "A guest leaving mid kill move leaves the
  host's NPC alive and out of the pair", "A host NPC whose pair with a guest did not kill it can still die".
- **R8. Only the clip kills.** During the move the attacker's own hit is not counted a second time and touching a
  wall does not kill early; anyone else's hit still counts. Evidence: "A kill move's blow on the victim's copy is
  dropped at its source, while a third party's hit still forwards", "A kill move's victim brushing a wall lives on".
- **R9. A player can be the victim.** Its own game plays its half, with the controls Skyrim takes away in a pair.
  Evidence: `kill-move-kills-guest`; "KillMoveRules: players always allowed".
- **R10. Kill move settings are the party's.** `/killmove` odds reach every game. Evidence: "/killmove and /reset
  reach every game's kill move odds".

## Engine facts

- **E1. Skyrim starts it inside its own hit handling** (38949 into `StartPair` 32803). It cannot be held back for an
  answer: the attacker's game is always playing before anyone else knows.
- **E2. A real actor's half has to be a real pair.** Skyrim's lockouts and refusals for a paired actor are keyed on
  the pair's instance; a half played alone has none (`kill-moves.md`, "What a pair's instance gives").
- **E3. The clip kills, a frame late.** `KillActor` (42838) queues the death, which runs the next update (37896); some
  clips kill at their end with no `KillActor`.
- **E4. Playing the action sets both actors in a kill move** (39004). Two actors that only follow their graphs do
  not get that state.
- **E5. A victim's ragdoll contact kills it** (63092).
- **E6. A pair starts only if each actor can reach its mark** (32792), judged on that game's positions.

## Who decides, and what crosses

- **The host:** whether it happens (R5, R6). A request, answered yes for every game or no to the asker.
- **The attacker's game:** when the blow lands (R2) and how the body falls (R3). It reports the death and its
  physics has the body.
- **The victim's owner:** applies the death it is told.
- **Crossing:** the request and its answer; who is in a move with whom (a lock); the death (an event through the
  host); the body's frames (a stream); both graphs (the graph stream).

## Today's decisions

- **D1.** The lock carries the attacker's action, and every other game starts the pair from the lock.
- **D2.** The attacker's game is trusted for the blow. Not compared with other games; no source found either way.
- **D3.** A refused or crossed pair is undone by resending the pair's stop for up to 30 updates.
- **D4.** A copy holds its pose for up to 1.5 s between its clip's kill and its owner's death.
- **D5.** A ridden horse cannot be a victim, because an actor has one lock across kinds.

## Unexplained

- Why Skyrim refuses a later pair for a copy that played a half alone (measured, not read: `kill-moves.md` line 123).
