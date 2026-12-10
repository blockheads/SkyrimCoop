# Kill moves

A swing that Skyrim turns into a finishing animation of an attacker and its victim together.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **A kill move plays on every game,** whoever starts it, between any two actors ([animation](animation.md)).
- **The victim dies,** once ([once](../general/once.md)); the kill is the attacker's
  ([each player's own](../party/each-players-own.md)).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An actor is in one kill move at a time.**
- **R2. A kill move that cannot happen is a plain swing,** as in Skyrim (a victim that is dead or cannot be paired).
- **R3. A player can be the victim,** of an NPC's kill move or another player's
  ([between players](../party/between-players.md) R1).

Checked by: `GameTests "[kill-move]"`; on the duo, the same on every game and once `kill-moves-by-weapon`,
`kill-move-drops-at-blow`; R1 `kill-moves-cross`; R2 `frozen-wolf-kill-move`; R3 `kill-move-kills-guest`.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. A kill move starts as an action at the swing's start,** not at the hit. The attack input (42435, 42350)
  performs an action; its selection picks the kill move's idle; `PerformAction` 38949 then calls `StartPair` 32803,
  sends the graph event and runs 39004. *Read 2026-11-20, 38949 again 2026-12-10.*
- **E2. The engine can pick first and perform later.** 38949 in query mode (action flags bit 0) runs the selection and
  performs nothing; the same action passed again (flags 2) performs what was picked. *Read 2026-12-07 (comment at
  0x1406dfc7a) and 2026-12-10; not measured.*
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
