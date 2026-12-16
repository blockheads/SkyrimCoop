# Close enough

One of the general rules: every feature leans on it, and it is written once, here.
[The same on every game](same-on-every-game.md) says what is alike; this rule says how alike, how smoothly and how
late a player sees what another game is right about.

## Requirements

There are no figures here on purpose. Close enough is judged by eye: two games side by side look the same to a
player. That is the developer's call in manual testing; the automated checks' tolerances (in
`scripts/coop_harness/common.py` and `Code/tests/games/Comparisons.cpp`) are tools for catching regressions, not
the requirement, and can be loosened or tightened freely.

- **R1. At rest, it looks the same.** Where an actor stands and how it faces, how a body lies, where a loose object
  or a pile rests: on a watching game it looks where it is on the game that is right about it
  ([the same on every game](same-on-every-game.md) R4). Not exact, but nobody would notice. Nothing at rest moves by
  itself: no bobbing, no creeping off and being put back. A thing found visibly off may be put right with one small
  snap, also in view; it is not glided there.
- **R2. Moving, it looks smooth.** The same path at the same pace, only a little later. No stutter, no step back,
  no shake, no hop, whatever the two games' frame rates. Where Skyrim alone is uneven (an object jolting in a pile,
  a rider put on its saddle), no more uneven than Skyrim alone. A thing moved at once (through a door, by a script)
  is there at once ([movement](../features/movement.md) R1): that is no jump.
- **R3. A poor connection makes it later, never different.** Over a slow, uneven or lossy connection what is shown is
  later, and nothing ends differently ([once](once.md) R1, R4). How smooth it still looks depends on how bad the
  connection is: no smoothness is owed over a bad one. A connection that is lost is a leave
  ([session](../features/session.md) R4).
- **R4. It does not fall further behind.** How late is not set, and how it looks today is fine (decided
  2026-12-10). But it is about as late after an hour as after a minute, and after a hitch it catches up within
  moments, smoothly, never by a jump.
- **R5. Coarser where nobody would see it.** An NPC far from the host's player may be shown more coarsely, whoever
  else is near it (accepted), and an actor nobody is looking at need not animate
  ([animation](../features/animation.md) R1: for whoever looks, it does). When a player comes near or turns to look,
  it is already where it should be, doing what it should: nothing seen popping or catching up.
- **R6. What acts together stays together.** Two things acting together stay in step on a watching game: the
  partners of a paired animation, a rider and its horse, a carried object and the hand holding it, a blow and its
  victim's reaction, an actor's animation and its movement ([animation](../features/animation.md) R4).
  On the attacker's own game its swing answers at once and the victim's reaction may come a round trip later
  (accepted, decided 2026-12-11).

Checked by: R1 as a whole by the two comparisons every test leans on, named in
[the same on every game](same-on-every-game.md); closer, for a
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
Open in `docs/bugs.md`: a creature's wobble (steps of 1.6 to 3.3 units); an NPC frozen as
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
  inn stayed awake and one moved 114 units in a minute. That the playtest saw it in single player at 144 Hz is
  stated, not measured.* So above 60 frames a second a step is longer than its frame, and resting objects wake and
  creep in single player too: a fault of Skyrim's own, out of the mod's scope ([tools](../features/tools.md)).
- **E4. Havok does not repeat itself, in one game alone.** The same push, carry or drop in a game with no session
  ends differently run to run. *Measured 2026-11-15 to 2026-11-22 (`scripts/coop_harness/collision_metrics.py`,
  `baselines/collisions.json`): one vanilla round of a push falls outside twenty others' ranges one time in five,
  and two samples of twenty rounds had 3 to 13 rounds of one outside the other's. Measured in games with no session,
  as the trials' limits: a vanilla object moves up to 4.8 units further in a frame than its speed allows
  (`docs/bugs.md`, 2026-11-22), turns back up to 6 or 8 times in a push (`docs/bugs.md`, date not recorded) and up
  to 19 while carried into a pile (`body_authority_tests.cpp`, 2026-11-23).*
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
