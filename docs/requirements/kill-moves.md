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

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. A kill move starts as an action at the swing's start,** not at the hit. The attack input (42435, 42350)
  performs an action; its selection picks the kill move's idle; `PerformAction` 38949 then calls `StartPair` 32803,
  sends the graph event and runs 39004. *Read 2026-11-20, 38949 again 2026-12-10.*
- **E2. The engine can pick first and perform later.** 38949 in query mode (action flags bit 0) runs the selection and
  performs nothing; the same action passed again (flags 2) performs what was picked. *Read 2026-12-07 (comment at
  0x1406dfc7a), 2026-12-10. Never used by our code; not tried on the duo.*
- **E3. A refused kill move falls back to a plain swing in the player's controls** (42350's second try, the target
  cleared). *Read 2026-11-20.*
- **E4. Skyrim's limits on an actor in a kill move hang on the pair's instance** (`IsInInstance` 0x1405503f0: other
  actions refused by 39002; the player's controls, menus, fast travel, save). A clip played outside an instance gets
  a default scene and none of these. *Read 2026-12-09.*
- **E5. "In a kill move" is set by the action, not the graph.** 39004, for an event starting `pa_Kill` with an actor
  target, calls `EnterKillMove` 38613 on both (the flag `Actor+0x204` 0x4000, a deferred kill, the killer). *Read,
  noted in `kill-moves.md`; date not recorded.*
- **E6. The victim's death is queued by the clip.** `KillActorHandler` 42838 calls `QueueKill` 37316 with the other
  participant as killer; `EndKillMove` 38614 also queues one, by the recorded killer, with no `KillActor` event.
  *Read 2026-11-20. That the death lands one frame later is measured.*

Not listed: what Skyrim does to the victim on a ragdoll contact (63092) or how it lays out the two actors (32792).
Those are Skyrim's own behaviour, the base, and constrain nothing we choose.

## Who decides, and what crosses

- **The host:** whether it happens (R4, R5).
- **The attacker's game:** that the victim died (R2, R3).
- **Crossing:** the ask and its answer; who is in a kill move with whom; the death. How it looks on other games is
  animation and physics sync, not this feature.

## Today's decisions

- **D0.** The attacker's game plays the kill move at once and asks the host meanwhile. Stated as an engine fact
  until 2026-12-10; it is a choice (E2 allows asking first). D3 and the stuck-actor faults below exist because of it.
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
