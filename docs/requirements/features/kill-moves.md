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

- **R1. An actor is in one kill move at a time.** Until it ends, its victim is safe from every other blow, any
  player's included, as in Skyrim.
- **R2. A kill move that cannot happen is a plain swing,** as in Skyrim (a victim that is dead or cannot be paired).
  So is one that loses its victim to another player's kill move ([own game first](../general/own-game-first.md)
  R4).
- **R3. The victim falls as its killer's game has it.** The game that plays the kill move's last blow is right about
  how the body falls and where it lies ([own game first](../general/own-game-first.md) R3), and every game shows that.
  That holds until the body lies still or a player drags it; from then it is a body like any other, moved by
  whoever moves it.

Checked by: `GameTests "[kill-move]"`; on the duo, the same on every game and once `kill-moves-by-weapon`,
`kill-move-drops-at-blow`; R1 `kill-moves-cross`; R2 `frozen-wolf-kill-move`, and for one lost to another player
`GameTests "[combat][kill-move][pair-hold]"` (two guests' kill moves on one NPC: the second ends with no blow); a
player as the victim `kill-move-kills-guest`. The rewrite covers drag before rest, a bounce and one correction
per placement in [blow_flows.cpp](../../../Code/tests/games/blow_flows.cpp). The guest swing in
[`native-pairs`](../../design/testing.md#guest-kill-move-on-steam-17104) and a native mid-fall drag
still need live verification.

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
- **E8. A pair starts only if it can be laid out on the game that starts it.** `StartPair` 32803 adds each half
  (32782, which refuses an actor in ragdoll or knocked down, and one whose graph has no such clip), lays them out
  (`LayoutParticipants` 32792: each supporting actor swept to its mark at the lead's height by
  `bhkCharacterController::TryMoveTo` 78260, the pair refused if one is blocked) and plays the target's half as an
  action (41557). Any of them failing ends both halves, and a refused pair falls to the next idle. Each game judges
  the sweep on its own positions. *Read (IDA, 1.7.104, 2026-11-23 and 2026-12-02, `kill-moves.md`, "Slopes", "What
  a first blow needs" and "Engine facts"). Measured (the same note, "What broke kill moves", date not recorded):
  in one layout the victim's game refused 4 of 10 pairs its attacker's game had started.* With either actor
  already in an instance 32803 starts none, and returns true when both are in the same one. *Read (the same note,
  "Engine facts", date not recorded).*
- **E9. A kill move's victim dies at once when its body touches something.** While the victim's state is active
  its keyframed ragdoll reports contacts, and `BSRagdollContactListenerModifier`'s callback 63092 (the node
  `VictimState_RagdollListener` in `1hm_behavior.hkx`) sends `KillActor` on any penetrating contact with a body it
  does not watch: the victim dies there, credited to its partner (`KillActorHandler` 42838). Skyrim checks room
  for the supporting actor only (E8). *The node read from the behaviour, 63092 named in IDA (`kill-moves.md`,
  "Early deaths: the victim touched a wall", date not recorded). Measured there with a contact hook: a victim
  touched a static 15 ms before its `KillActor`, 0.71 s into a 2.4 s clip; about 1 round in 40 on that stage.*

Not listed, said in another file: a synchronized clip advancing only while every partner is at its mark, and a
paired actor moving by the pair's offset ([close enough](../general/close-enough.md)'s E6).
