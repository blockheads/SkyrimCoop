# Kill moves

A swing that Skyrim turns into a finishing animation of an attacker and its victim together.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds.

- **R1. A kill move plays on every game.** Whoever starts it, between any two actors. Evidence:
  `kill-moves-by-weapon` (duo); flows "A guest's kill move on a host NPC plays on the host's game with its own NPC", "A
  host's kill move on its own guard ...".
- **R2. The victim dies, once, on every game.** Evidence: "Each kill move drops its victim at its clip's blow on every
  game, whoever swings"; `kill-move-drops-at-blow`.
- **R3. The kill is the attacker's,** on every game. Evidence: "... dies there at its blow, for the guest's player".
- **R4. An actor is in one kill move at a time.** Evidence: "Two guests' kill moves on one NPC", "Two players' kill
  moves cross"; `kill-moves-cross`.
- **R5. A kill move that cannot happen is a plain swing,** as in Skyrim (a victim that is dead or cannot be paired).
  Evidence: "... with its AI off is refused: the guest ends its pair and swings plainly"; `frozen-wolf-kill-move`.
- **R6. A player can be the victim.** Evidence: `kill-move-kills-guest`; "KillMoveRules: players always allowed".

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

- **The host:** whether it happens (R4, R5).
- **The attacker's game:** that the victim died (R2, R3).
- **Crossing:** the ask and its answer; who is in a kill move with whom; the death. How it looks on other games is
  animation and physics sync, not this feature.

## Today's decisions

- **D1.** The attacker's game is trusted for the death. Not compared with other games; no source found either way.
- **D2.** The answer carries the attacker's action, and every other game starts the kill move from it.
- **D3.** A refused or crossed kill move is undone by resending its stop for up to 30 updates.
- **D4.** A copy holds its pose for up to 1.5 s between its clip's kill and its owner's death.
- **D5.** A ridden horse cannot be a victim, because an actor has one lock across kinds.

## Faults this design has had

Not requirements: each is a way today's design broke R1 or R2, kept so its test is not read as one.

- The attacker's own hit counted a second time on the victim's game ("A kill move's blow on the victim's copy is
  dropped at its source").
- The victim died early from touching a wall ("A kill move's victim brushing a wall lives on").
- An actor left in a kill move after a refusal or after its attacker's player left ("A guest leaving mid kill move
  leaves the host's NPC alive and out of the pair").
- The two actors entered it frames apart on a watching game (`host-kill-move`, 2026-12-10).

## Unexplained

- Why Skyrim refuses a later pair for a copy that played a half alone (measured, not read: `kill-moves.md` line 123).
