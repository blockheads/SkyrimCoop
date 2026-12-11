# Kill moves

A swing that Skyrim turns into a finishing animation of an attacker and its victim together.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **A kill move plays on every game,** whoever starts it, between any two actors ([animation](animation.md)).
- **The victim dies,** once ([once](../general/once.md)); the kill is the attacker's
  ([each player's own](../party/each-players-own.md) R5).
- **A player can be the victim,** of an NPC's kill move
  ([who the player is](../party/who-the-player-is.md) R5) or another player's
  ([between players](../party/between-players.md) R1).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An actor is in one kill move at a time.**
- **R2. A kill move that cannot happen is a plain swing,** as in Skyrim (a victim that is dead or cannot be paired).
  No kill move takes a player's summon.
- **R3. The victim falls as its killer's game has it.** The game that plays the kill move's last blow is right about
  how the body falls and where it lies ([own game first](../general/own-game-first.md) R3), and every game shows that.

Checked by: `GameTests "[kill-move]"`; on the duo, the same on every game and once `kill-moves-by-weapon`,
`kill-move-drops-at-blow`; R1 `kill-moves-cross`; R2 `frozen-wolf-kill-move`; a player as the victim
`kill-move-kills-guest`.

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
  `KillActorHandler` 42838 ends only a non-scripted deferred kill (`Actor::EndDeferredKill` 38618 with scripted 0);
  under a scripted deferred kill (`StartDeferredKill` 38616), `QueueKill` from 42838 or 38614 only increments the
  deferred-kill count (`DeferKill` 38617) and the actor stays alive. *Read (IDA, 1.7.104, 2026-11-20, `kill-moves.md`,
  "Busy pairs").* A human victim clip sends `PairEnd`, `KillMoveEnd` and `KillActor` in one update, and on `PairEnd`
  `1hm_behavior`'s `VictimState` transitions back to `1HM_Ready_State`, so a victim that stays alive past `KillActor`
  blends toward a standing pose. *`PairEnd` and `VictimState` read and measured (1.7.104, 2026-11-22 and 2026-11-28,
  `kill-moves.md`, "A victim half cut short" and "A blow and its clip's end in one update"); blending to standing
  stated in a comment in `Code/sync/animation/ReplayState.h`, not said how.*
- **E7. A deferred kill ended with a counted kill credits the game's own player as killer.** While an actor holds a
  deferred kill, `Actor::KillImpl` 37896 does not kill it and only increments the count (`Actor::DeferKill` 38617,
  `MiddleHigh+0x2F8`). `Actor::EndDeferredKill` 38618 calls `ActorProcess::EndDeferredKill` 40036, which acts only
  when its `scripted` argument matches the hold's scripted flag (`+0x332`) — every engine caller of `38618` passes
  `0`, while Papyrus passes `1` — and queues any counted kill credited to `g_thePlayer`. *Read (IDA, 1.7.104,
  2026-11-19 and 2026-11-20, `kill-moves.md`, "Why a copy never dies by its clip" and "Read in IDA").*

Not listed: what Skyrim does to the victim on a ragdoll contact (63092) or how it lays out the two actors (32792).
Those are Skyrim's own behaviour, the base, and constrain nothing we choose.
