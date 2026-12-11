# Animation

How an actor's body looks and moves on a watching game: its idles, steps and turns, its hands, attacks,
furniture, get-ups and dying.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Every animation an actor plays,** whatever started it (a player's keys, its AI, a script, a furniture): the same
  animation, whole, with the prop in its hand and the furniture it works, and where Skyrim picks one at random, the
  same pick.
- **What acts together stays together** ([close enough](../general/close-enough.md) R6): two actors in one animation
  (a kill move) are in step with each other on every game, not each with the game that is right about it.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. For whoever is looking.** An actor animates on every game whose player sees it, whoever else does or does
  not: an NPC the host's player cannot see still animates for the guest who looks at it. An actor nobody looks at
  need not animate.
- **R2. A player is shown in third person,** whatever view it plays in.
- **R3. In the order of the game that is right about it**
  ([the same on every game](../general/same-on-every-game.md) R4). Animations start, change and end in the order
  they do there.
- **R4. Fitting its movement.** It steps as far as it travels and acts where it stood: no sliding, no walking on the
  spot.

Out of scope: random picks an animation mod makes by itself (Open Animation Replacer).

Checked by: the same on every game `GameTests "[animation]"`, `"[actor-state]"`, `"[weapon-draw]"`,
`"[furniture]"`, on the duo `npc-clips-match`, `copies_follow_owners_graphs_in_town`, `sneak-client-player`,
`dive-client-player`, `story-animation-event-reaches-guest`, `copy_holds_furniture_prop`,
`copy-worker-drives-furniture`; arriving later on the duo `seated-owner-copy-sits`,
`hands-survive-reload-host-player`, `death-host-npc`; R3 `GameTests "[copy-clock]"`, on the duo
`npc-counter-copy-falls-back-in`, `quick-sheathe-client-player`, `guest-leaves-crafting-mid-craft`; R4 on the duo
`actors-walk-after-arrival`, `copy-strafes-with-host`. Nothing checks R1 for an actor the host's player cannot see,
or R2.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. What an action does to the actor is done beside its graph.** `PerformAction` 38949 and `ForceAction` 38953
  run 39004 after the graph took or refused the event; it writes the attack state's start, sneak, the sit state,
  block and recoil. A refused move or turn action (action ids 97 to 105) still writes its graph variable there. *Read
  2026-11-18 (IDA, 1.7.104); the refused action's write read 2026-11-08.*
- **E2. The rest is written by the graph's own event handlers as the clip plays.** `weaponDraw` (42824) writes Drawn,
  and nothing else does; the sheathe's end is 37169; the attack state after its start (42810, 42828, 42812 to 42814);
  the sit state on a chair's enter event (42831) and its end in the exit clip (42835 for an NPC, 42837 for the
  player). *Read 2026-11-18 and 2026-11-22 (IDA, 1.7.104).*
- **E3. Each update the engine writes the actor's own values into its graph before the graph decides:** speed,
  direction, turn, pitch, the weapon speeds (63358 polls the channels 37984 made, 63590 writes them). *Read, noted
  2026-11-09 (IDA, journal `agent-smooth-movement.tsv`); measured the same day (a wolf fight on the duo).*
- **E4. A state machine starts in the state a graph variable names at the instant it activates**
  (`ChooseStartStateId` 59405, the bound variable written by 59467). *Read 2026-11-07 (IDA, 1.7.104); the write
  measured (a watchpoint), and with it a wolf turning on the spot on one game while it idled on the other.*
- **E5. Random picks draw from one generator per behaviour graph:** a machine's random start (59406), `random()` in
  expressions (60025), the every-N-events modifier (63213). *Stated in `animation-replay-recovery.md` (2026-11-04),
  not said how; two games picking differently measured (`npc-clips-match`).*
- **E6. A clip binds its file as it activates.** Activated before its file is in, it plays as a clip of 0.0133 s
  (59263) and ends at once. The game that performs an action loads its clips first (39625, 43621). *Read
  2026-11-09; measured (`npc-clips-match`, 2026-11-04).*
- **E7. A graph far from the camera steps in chunks.** 63587: within `fAnimInterpNearDist` (400) it steps every
  frame; farther, a whole interval at once (0.08 to 0.25 s), and the drawn pose is blended between the last two
  (63581). *Read 2026-11-08 and 2026-11-23 (IDA, 1.7.104).*
  Clearing `BSAnimationUpdateData::interpAllowed` (+0x2B, from 37988) steps 63587 every frame while keeping
  camera-distance and visibility LOD (63575); setting `force` (+0x2A, `kForceAnimGraphUpdate`) also forces LOD
  (+0x240) to maximum, and forced actors dropped in midair hovered. *Read and measured 2026-11-09 (IDA, 1.7.104,
  `animation-replay-recovery.md` and journal `agent-copy-idle-graph.tsv`: a forced restrained wolf hovered 72 units
  up; unforced it landed).*
- **E8. A culled actor's skeleton keeps its last pose.** `HighActorCuller::CullActor` 40335 marks it not visible;
  38054 then runs its graph (its events fire) and no pose is written. *Read 2026-11-05 (IDA, 1.7.104); measured the
  same day (duo, Riverwood: a culled NPC ran 1,234 units with its feet still).*
- **E9. Props are the graph's output.** A clip's `AnimObjLoad` and `AnimObjDraw` events load and show an idle's prop
  (handler 42888 calls 43571, handler 42889 calls 43572); a loaded save shows them with no event (43580). *Read
  2026-11-16 (IDA, 1.7.104).* Some idles raise them only as the idle starts. *Measured (duo trace, Riverwood,
  2026-11-16).*
- **E10. A furniture's own graph hears its user's graph events** from the moment `AIProcess::SetSitSleepState` 39912
  makes it a dependent of the actor's graphs (63364, passed on by 63372) until the actor leaves (63366). *Read and
  measured 2026-11-22 (IDA, 1.7.104; Riverwood's sawmill on the duo).*
- **E11. Skyrim's restore of a saved graph starts its machines again.** `SaveDataRestoreFunctor` 65149 ends every
  running transition of a machine it has data for and restarts it; a machine without data goes to its start state.
  Havok's own whole-graph restore (58373) is in the game, called by nothing, and as built sets no node's state (60079
  walks with 59319, which never reads the map of states). *Read 2026-11-09; 58373's result measured on the duo first.*
- **E12. Cloning an `hkbEventsFromRangeModifier` leaves `inputValue` and `lowerBound` uninitialized.**
  `hkbEventsFromRangeModifier::cloneNode` 59727 allocates the clone and calls its copy constructor 59723, which copies
  `enable` and `eventRanges` and resets `wasActiveInPreviousFrame`, but never copies `inputValue` or `lowerBound`.
  While `inputValue` is bound and overwritten on each modify, an unbound `lowerBound` keeps whatever bytes were in the
  allocation, so the same node on two games can compare against different bounds and fire different range events.
  *Read (IDA, 1.7.104, 2026-11-08, journal `agent-copy-idle-graph.tsv`); measured on the duo (NaN on one game, 0 on
  the other).*
- **E13. Get-up clip selection reads the ragdoll's pose directly.** In its update (59576), while in matching mode,
  `hkbPoseMatchingGenerator` 59583 reads the character's ragdoll pose (64153), selects the closest candidate clip and
  updates `currentMatch`, then steps each child's weight toward 1 for `currentMatch` and 0 for the rest. In play mode
  it reads nothing and blends toward `currentMatch` alone. *Read (IDA, 1.7.104, 2026-11-11, `physics.md`, "Knockdown",
  and journal `agent-copy-idle-graph.tsv`).*
- **E14. Foot IK in 63581 copies uninitialized scratch bones when the pose track is off.**
  `BShkbAnimationGraph::LoadState` 63602 calls 63584, which clears both pose outputs (`onFraction` 0) and expects a
  generate pass on the next update. If 63589 runs 63581 without a generate pass while foot IK (+0x249) is on and LOD
  (+0x240) is nonzero, 63581's foot-IK branch allocates an unzeroed scratch output on the scrap heap (63666; `numData
  = capacity`, 59298), copies `generatorOutputs[0]` only where `onFraction > 0` (59284), and copies all `numData`
  scratch bones into `poseLocal` with no `onFraction` check (0x140bccc5a), posing the skeleton (63856) with
  uninitialized values that can produce NaN transforms. Without foot IK, the other branch copies 0 bones. *Read and
  measured (IDA, 1.7.104, 2026-12-04, `audio.md`, "The cause (2026-12-04)").*

Not listed: how the engine queues clip file loads (63969, 63997) and what furniture does to an actor's capsule (40063).
The first constrains how a game asks for clips, not what a player sees; the second is movement's.
