# Close enough

One of the general rules: every feature leans on it, and it is written once, here.
[The same on every game](same-on-every-game.md) says what is alike; this rule says how alike, how smoothly and how
late a player sees what another game is right about.

## Requirements

A thing is **at rest** when the game that is right about it ([the same on every game](same-on-every-game.md) R4)
no longer moves it, and **moving** until then. **Late** is how long after that game a watching game shows the same
moment. Units are Skyrim's: a standing character is about 124 tall.

- **R1. At rest, alike is within a few units, 5 at most.** Where an actor stands, each bone of a lying body, a loose
  object and each object of a pile are within 5 units of where the game that is right about them has them, and
  turned the same way to the eye. It does not have to be exact. A standing creature may wobble a couple of units
  inside those 5; beyond them nothing at rest moves: no bobbing, no creeping off and being put back.
- **R2. Moving, it is seen moving smoothly.** The same path at the same pace, only later: a little further with
  every frame of the game showing it. No frame held and then jumped, no step back, no shake, no hop; a jump rises as
  high and turns once. This holds whatever the two games' frame rates (one at 30, the other at 144) and however
  each one's frames fall. Where Skyrim alone is uneven (an object jolting in a pile, a limb shaking as a body gets
  up, a rider put on its saddle), no more uneven than Skyrim alone. A thing its own game moved at once is there at
  once ([movement](../features/movement.md) R1): that is no jump.
- **R3. A poor connection only makes it later.** Slow, uneven, losing some of what is sent, or with a game that
  hitched: what is shown is later, and nothing else. It never steps back, stalls and then jumps, or shakes, and
  nothing ends differently: at rest R1 still holds, every event still happens once and in order
  ([once](once.md) R6), and the final state is the same on every game. A connection gone for more than moments is a
  leave ([session](../features/session.md) R5), not this rule.
- **R4. How late is not set; it does not grow.** No limit is set and how it looks today is fine (decided
  2026-12-10). But a thing is about as late after an hour as after a minute, and after a hitch or a burst of
  lateness it is back at its usual lateness within moments, by running a little faster and never by a jump. A game
  that itself stood still shows everything where it is now when it runs again, never further back. While something
  moves, how far two games' places for it differ is not set either: it is what its lateness makes it.
- **R5. Coarser, where nobody would see it.** An NPC far from every player may be shown more coarsely, and an
  actor nobody is looking at need not animate. Coarser still ends at the same place (R1), and when a player comes
  near or turns to look the actor is where it should be, doing what it should, with nothing seen popping, sliding
  or catching up. Nothing near any player is coarser on any game: a player's character and whatever a player moves
  are seen moving however far away the player watching is ([physics](../features/physics.md) R1).
- **R6. What acts together stays together.** Two things acting together are equally late on a watching game, so
  they stay in step with each other: the partners of a paired animation, a rider and its horse, a carried object or
  a dragged body and the hand that holds it, a blow and its victim's reaction, an actor's own animation and its
  movement ([animation](../features/animation.md) R4). Neither is seen ahead of the other.

## The numbers

For each: what is required, then what the checks use today and where it is defined. Where no figure is required,
the checks' figure is today's practice, not a requirement. The harness's are in `scripts/coop_harness/common.py`
unless another file is named; the fast tests' whole-party comparison is `Code/tests/games/Comparisons.cpp`.

At rest:

- **An actor's place:** 5 units. Checks, looser: 50 on the duo (`POSITION_TOLERANCE`), or anywhere on its last half
  second of path (`TRAIL_WINDOW`, `comparisons.py`); 64 in the fast tests.
- **An actor's facing:** no figure. Checks: 0.35 rad, 20 degrees (`ANGLE_TOLERANCE`); none in the fast tests.
- **How a standing body is posed** (its pelvis, its feet on the floor): 5 units. Checks, looser: 20
  (`POSE_TOLERANCE`, set twice in `common.py`, 1.0 then 20.0, and the second stands; 20 in the fast tests); a
  player's body is floating or sunk past 15 (`FLOAT_TOLERANCE`).
- **A bone of a lying body:** 5 units, no figure in degrees. Checks: each ragdoll body within 2 units and 0.05 rad,
  3 degrees (`ragdoll_apart`, `actions/physics.py`); looser for the bones drawn: 10 units (`BONE_APART`), and a
  bone 15 from its own body (`BONE_ON_BODY`).
- **A loose object, and each object of a pile:** 5 units, no figure for its turn. Checks, tighter: 2 units between
  the games' rests (`REST_APART`, `actions/collisions.py`); in the end comparison 1 unit and 0.01 rad for its place
  (`WORLD_TOLERANCES`), 2 units and 0.02 rad for its physics bodies (`BODY_TOLERANCE`, `BODY_TURN_TOLERANCE`),
  which leaves out a loose item no player carried.
- **Paired partners as they stand:** no figure. Checks: 25 units of gap or height between the games' pairs
  (`KILL_MOVE_APART`), 15 units and 15 degrees of layout (`PAIR_TOLERANCE`).
- **A value such as health:** no figure. Checks: within 1, in both comparisons (`VALUE_TOLERANCE`).
- **The hour:** no figure. Checks: within 0.05 h on the duo (`fixtures.py`); the fast tests compare the date only.

Moving:

- **A stutter:** none seen. Checks: a frame more than a third off its owner's steady step or speed (a fifth in one
  flow); at most 2 such frames of about 180 in the fast tests (`copy_playback_flows.cpp`), none for a flying
  object (`physics_flows.cpp`), none on the duo (35 %, judged only where frames ran under 25 ms: `strafe_stutters`,
  `scenarios/movement.py`).
- **A held frame:** none seen. Checks: the shown pose moving over half a frame more or less than the frame, in at
  most 2 % of frames (fast tests); feet under 10 units/s against a root moving over 40, in at most 1.5 % of frames
  (duo, `smoothness.py`).
- **A jump in one frame:** none. Checks: over twice its owner's step (fast tests); a player's pelvis over 40 units
  in a frame, or 1,500 units/s on a slow one (`riders_smooth`, `actions/mounts.py`); an object further in a frame
  than its speed allows, beyond vanilla's worst (`collision_metrics.py`).
- **A step back:** none. Checks: 0.5 units back while walking on (fast tests); an object 0.25 units past its stop
  or back (`body_authority_tests.cpp`); on the duo a frame's move turning back on the last (cosine under -0.5),
  at most 10 in 1,200 frames for an NPC leaving furniture, at most vanilla's count for an object.
- **A jump's height:** as high as on its own game. Checks: over 60 of vanilla's 74 units and within 1 unit of the
  height meant (fast tests); on the duo at most 10 under its owner's peak, no more turns in the air than its owner,
  no frame over twice its owner's biggest plus 2 units, at worst 35 units off once one lateness is fitted.
- **A held object:** in the hand that carries it, no figure. Checks: never turning back between the places its
  hand gave it (`body_authority_tests.cpp`); nothing compares it with the hand in units.
- **A body lying but not yet at rest:** no figure. Checks: within 4 units and 0.2 rad of a pose its owner's body
  had in the last 0.6 s (`actions/physics.py`).
- **An animation against its own movement:** no figure. Checks: an action within a frame of where its movement
  stood, the same within 2 units each time (fast tests); a strafe's animation turning 16 ms after its movement on
  average, 34 at most (duo).
- **A paired animation:** no figure. Checks: its blow as far into the animation on both games within 0.35 s
  (`BLOW_TOLERANCE`), started within 0.6 s (`KILL_MOVE_LAG`), the victim's death within 0.3 s between games
  (`KILL_MOVE_DEATHS_APART`).

Late, and a poor connection:

- **How late:** no limit. Measured: an NPC's actions 150 to 300 ms (2026-11-05,
  `re/systems/animation-replay-recovery.md`); a player's character about 140 ms (2026-10-28, `progress.md`) and 100
  to 190 ms (2026-11-04, `design/repro-mcp.md`); a walker 45 to 90 units behind (2026-12-05, `comparisons.py`).
  Over 150 s the NPC's lateness did not grow (2026-11-05, one NPC). Checks: under 200 ms with no line in between,
  under 100 on a line of 20 ms; never over 400 ms for the line's own lateness (`UnitTests "[copy-clock]"`).
- **Catching up:** by a little. Checks: between 0.85 and 1.1 of its pace, back to its usual lateness 3 s after a
  spike of 220 ms (`copy_clock_tests.cpp`).
- **The connections tested** (each way, with up to that much jitter more, and loss): 80 ms + 40; 30 ms + 10 with
  5 % and with 15 % lost; 120 ms + 80 with 10 % lost; 40 ms + 80 in the unit tests; a plain 30, 60, 80 and 300 ms.
  All of `GameTests` by hand at 50 ms + 30 with 5 % lost and 120 ms + 80 with 10 % lost (`scripts/net_check.sh`).

Checked by: R1 as a whole by the two comparisons every test leans on, named in
[the same on every game](same-on-every-game.md) and looser than 5 units for an actor (64 and 50); closer, for a
standing actor's height `GameTests "[physics][copy-step]"`, `UnitTests "[physics][copy-step]"`; for bodies
`GameTests "[physics][corpse-rest]"`, on the duo `ragdoll-lies-as-host`, `frozen-npc-corpse-rests-as-host`,
`kill-moves-by-weapon`; for objects `GameTests "[physics][still]"`, `"[physics][kept-rest]"`, `"[physics][mover]"`,
on the duo the `*-like-vanilla` trials, `host-sets-down-item`, `guest-throw-lands-where-thrown`,
`world-changes-reach-guest`. R2 `GameTests "[copies][copy-clock]"`, `"[copies][copy-clock][wire]"`,
`"[copies][copy-clock][copy-step]"` (the jump), `"[copies][copy-clock][animation][graph-pace]"` (frames of 16.5 to
24 ms on both games, and 60 frames a second against 50), `"[physics][copy-clock]"`, `UnitTests "[copy-clock]"`,
`"[pose-blend]"`, `"[physics][watcher]"`, `"[physics][rising][shake]"`, on the duo `copy-strafes-with-host`,
`copy-poses-every-frame-guest`, `copy-jumps-smoothly-guest`, `copy-leaves-furniture-steady`,
`party-shares-a-horse`, `knockdown-front-and-back` and the `*-like-vanilla` trials (no jump or shake beyond
vanilla's). R3 `GameTests "[copies][copy-clock]"` (the slow, jittery line), `"[copies][copy-clock][net]"`,
`"[animation][replay-start]"` (a turn over a slow line), `"[mounts][riders][hand-back]"`,
`"[dialogue][dialogue-race]"`, `UnitTests "[copy-clock]"` (the jittery line), and the whole of `GameTests` over the
two poor lines when run by hand (`scripts/net_check.sh`, not part of the gate): that run is what checks that
nothing ends differently. R4 `GameTests "[copies][copy-clock]"` (as far behind as the line needs), `UnitTests
"[copy-clock]"` (a late arrival, a game that stalled, the bound), `"[pose-blend]"` (a clock going back),
`GameTests "[physics][ragdoll]"` (a body followed again after a stall). R5 `GameTests "[animation][replay-start]"`
and `UnitTests "[graph-stream]"` (an actor far from its own game's camera, stepped in chunks, ends where the other
game's does), `GameTests "[copies][animation][culled-pose]"`, on the duo `actors-walk-after-arrival`,
`copies_follow_owners_graphs_in_town`. R6 `GameTests "[animation][replay-start][pair-stream]"`,
`"[animation][replay-start][kill-move][pair-stream]"`, `"[combat][kill-move][pair-hold]"`,
`"[combat][friendly-fire][kill-move]"`, `"[mounts][passengers]"`, `"[physics][mover]"` (an object shown in the
hands that carry it), `"[copies][copy-clock][animation]"`, on the duo `host-kill-move`, `client-kill-move`,
`kill-moves-by-weapon`, `kill-move-drops-at-blow`, `party-shares-a-horse`, `guest-drags-host-corpse`,
`copy-strafes-with-host`.

Nothing checks: an actor at rest closer than 50 units, its facing closer than 20 degrees, or a standing creature's
wobble (the `jitter` readout is read by hand); smoothness at 30 frames a second against 144, or at any frame rate
in Skyrim (the duo runs at whatever its frames are, and the fast tests go no further than 60 against 50);
smoothness of an NPC's walk or of any turn on the duo (its measures follow a player's character); any motion over
a poor connection in Skyrim (no duo scenario plays over one); that lateness does not grow (measured once by hand,
over 150 s; the tests run a few seconds, and no scenario fails on how late a thing is); the hour's drift over a
long session; an NPC far from every player, and that nothing pops when a player comes near or turns to look (R5:
the fast tests' "far" is far from its own game's camera); a rider against its horse while they
travel, a carried object against the hand in units, a blow against its victim's reaction on a third game (R6).
Open in `docs/bugs.md`: a creature's wobble (steps of 1.6 to 3.3 units, inside what R1 accepts); an NPC frozen as
it spawns bobbing 30 to 80 units; NPCs shaking as they leave furniture (`copy-leaves-furniture-steady` fails 3 of
3); a strafing player's frame over twice its owner's step after a loss, at some seeds; a body knocked down or
getting up holding its pose for a frame (read, not measured); objects in a pile resting 2 to 15 units apart and
snapping 6 to 13 now and then; a rider or a horse jumping 50 to 67 units in a frame at getting on or off, about 1
run in 5 of `party-shares-a-horse`.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen in the games),
or stated in a note that does not say how. Only what bears on the rule as a whole and no feature file holds.

- **E1. Each game's frames are its own, and uneven.** *Measured 2026-11-23 (duo, the `smoothness` course,
  `actor-movement.md`): both games' frames ran 16.5 to 24 ms, independently of each other. Stated in `physics.md`
  ("A played body is placed"), with its effect measured 2026-10-25: under Wine a frame of 1 ms, then one of 24.*
- **E2. An actor near the camera is posed once a frame, by that game's own frame time** (63587's near path, 63589).
  *Read 2026-11-23 (IDA, 1.7.104). Measured the same day: on its own game every actor's graph ran one update a
  frame; one game's updates, run on the other, came 0 or 2 to a frame in 5 to 12 % of the guest's frames and 19 to
  23 % of the host's.*
- **E3. Havok steps by 1/60 s whatever the frame rate,** sometimes twice in a frame, the rest carried to the next
  (77850, `fMaxTime:HAVOK` 389102, `uMaxNumPhysicsStepsPerUpdate` 389138). *Stated in `physics.md`, "Havok's step"
  (2026-11-01), not said how. Measured there: at 60 frames a second with the step at 0.04 s, 26 more objects of an
  inn stayed awake and one moved 114 units in a minute.*
- **E4. Havok does not repeat itself, in one game alone.** *Stated in `scripts/coop_harness/collision_metrics.py`
  (the vanilla baseline, date not recorded): one vanilla round of a push falls outside twenty others' ranges one
  time in five. Measured in games with no session, as the trials' limits: a vanilla object moves up to 4.8 units
  further in a frame than its speed allows (`docs/bugs.md`, 2026-11-22), turns back up to 6 or 8 times in a push
  (`docs/bugs.md`, date not recorded) and up to 19 while carried into a pile (`body_authority_tests.cpp`,
  2026-11-23).*
- **E5. A standing jump is 74 units up in 0.45 s and down in as long,** 6 to 7 units a frame at most. *Measured
  2026-11-03 (`actor-movement.md`, "A copy in the air"; the frame steps in `scenarios/movement.py`).*
- **E6. A paired animation places and paces its partners in each game that plays it.** `StartPair` 32803 lays both
  out at their marks (32792), an actor in a pair moves by the pair's offset and not its own movement
  (`ApplyMovement` 37356), and the synchronized clip advances only while every partner is at its mark (63050).
  *Read 2026-11-02 (37356, IDA, `actor-movement.md`), 2026-11-11 (63050) and 2026-12-09 (32803, both
  `kill-moves.md`). Measured 2026-11-09: a wolf's kill move waited about 150 ms at its mark on the host's game.*
- **E7. Skyrim itself moves a rider to its saddle in one frame as it gets on.** *Stated in
  `scripts/coop_harness/actions/mounts.py` as measured in a game with no session, 76 to 83 units, date not
  recorded.*

Not listed, said in the feature files, each a bound on how alike or how smooth a thing can be shown: a graph far
from the camera steps in chunks of 0.08 to 0.25 s and a culled skeleton keeps its last pose
([animation](../features/animation.md)'s E7, E8); an NPC its game's player does not see moves on the navmesh with
no collision, one below high process in steps of a few hundred ms with no animation, and a player and an NPC stand
1 to 2 units apart in height on one floor ([movement](../features/movement.md)'s E5, E6, E3); a standing character
wakes and pushes the objects it touches, a get-up is simulated and took different courses in 4 of 11 runs, and a
blast's push is random ([physics](../features/physics.md)'s E2, E6, E8, E4); every game regenerates the actors it
has ([combat](../features/combat.md)'s E7) and counts its own time
([the same on every game](same-on-every-game.md)'s E2). Left out as not read: where the movement job falls in the
frame (inferred), and how often Steam sends (a test's comment gives its default rate; no note measures it).

## Open questions

- **Degrees.** 5 units says nothing of a turn. How many degrees is alike for an actor's facing, a lying body's
  bone and a loose object? The checks use 20, 3 and about 1.
- **How late is too late.** With no limit nothing can fail on lateness. Is there one beyond which it is a fault
  (today's checks pass a walker half a second of its path behind)? And how poor a connection must still play
  smoothly: the worst tested is 120 ms each way with 80 of jitter and 10 % lost. Beyond it: later without end, or
  a pause the player is told about?
- **Putting right.** A thing at rest found more than 5 units off: moved there in sight, or put there at once? Both
  have been tried on objects (`docs/bugs.md`: a bottle 11 units off put back in one frame; gliding kept a pile
  awake).
- **How far is far, and how coarse.** R5 gives no distance and no measure. Skyrim's own are 400 to 800 units for
  an animation and 2,048 or 4,096 for the navmesh; the duo's comparison calls 3,000 from every player out of the
  picture.
- **The lowest frame rate owed.** R2 names 30 and 144. Is smoothness still owed to or from a game at 20 frames a
  second, or one that hitches every few seconds?
- **A blow on the attacker's own game.** Its swing answers at once ([own game first](own-game-first.md)) and its
  victim, another game's, reacts a round trip later: accepted as it plays today, or must the reaction be shown at
  once there?
