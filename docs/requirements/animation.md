# Animation

How an actor's body looks and moves on the games that do not own it: its idles, steps and turns, its hands, attacks,
furniture, get-ups and dying.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. Kill moves and
mounts are also animation and have their own files.

- **R1. An actor looks the same on every game.** Every animation it plays, whatever started it (a player's keys, its
  AI, a script, a furniture): the same animation, whole, with the prop in its hand and the furniture it works, and
  where Skyrim picks one at random, the same pick. Whether or not its owner's player is looking at it.
- **R2. In step with its owner.** Animations start, change and end in the owner's order, as little behind as the
  connection allows and no further behind as time goes on. Two actors in a paired animation stay in step with each
  other.
- **R3. Smoothly.** Its pose moves on with every frame of the game showing it, never held and then jumped, whatever
  the two games' frame rates and connection.
- **R4. Fitting its movement.** It steps as far as it travels and acts where it stood: no sliding, no walking on the
  spot.
- **R5. An actor that appears is already as its owner shows it.** For a player who joins late, a party that arrives,
  an actor back in view or one whose body is built again: seated, mid-loop, drawn, sneaking or lying down at once,
  with no start played again and no standing first.

Checked by: `GameTests "[animation]"`, `"[copy-clock]"`, `"[actor-state]"`, `"[weapon-draw]"`, `"[furniture]"`; on the
duo `npc-clips-match`, `copies_follow_owners_graphs_in_town`, `sneak-client-player`, `dive-client-player`,
`story-animation-event-reaches-guest`, `copy_holds_furniture_prop`, `copy-worker-drives-furniture` (R1),
`npc-counter-copy-falls-back-in`, `quick-sheathe-client-player`, `guest-leaves-crafting-mid-craft` (R2),
`copy-poses-every-frame-guest` (R3), `actors-walk-after-arrival`, `copy-strafes-with-host` (R4),
`seated-owner-copy-sits`, `hands-survive-reload-host-player`, `death-host-npc` (R5). Nothing checks R1 for an actor
its owner's player cannot see.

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
  (59263) and ends at once. An owner's game loads an action's clips before performing it (39625, 43621). *Read
  2026-11-09; measured (`npc-clips-match`, 2026-11-04).*
- **E7. A graph far from the camera steps in chunks.** 63587: within `fAnimInterpNearDist` (400) it steps every
  frame; farther, a whole interval at once (0.08 to 0.25 s), and the drawn pose is blended between the last two
  (63581). *Read 2026-11-08 and 2026-11-23 (IDA, 1.7.104).*
- **E8. A culled actor's skeleton keeps its last pose.** `HighActorCuller::CullActor` 40335 marks it not visible;
  38054 then runs its graph (its events fire) and no pose is written. *Read 2026-11-05 (IDA, 1.7.104); measured the
  same day (duo, Riverwood: a culled NPC ran 1,234 units with its feet still).*
- **E9. Props are the graph's output.** A clip's `AnimObjLoad` and `AnimObjDraw` events load and show an idle's prop
  (handler 42888 calls 43571, handler 42889 calls 43572); a loaded save shows them with no event (43580). *Read 2026-11-16 (IDA, 1.7.104).*
  Some idles raise them only as the idle starts. *Measured (duo trace, Riverwood, 2026-11-16).*
- **E10. A furniture's own graph hears its user's graph events** from the moment `AIProcess::SetSitSleepState` 39912
  makes it a dependent of the actor's graphs (63364, passed on by 63372) until the actor leaves (63366). *Read and
  measured 2026-11-22 (IDA, 1.7.104; Riverwood's sawmill on the duo).*
- **E11. Skyrim's restore of a saved graph starts its machines again.** `SaveDataRestoreFunctor` 65149 ends every
  running transition of a machine it has data for and restarts it; a machine without data goes to its start state.
  Havok's own whole-graph restore (58373) is in the game, called by nothing, and as built sets no node's state (60079
  walks with 59319, which never reads the map of states). *Read 2026-11-09; 58373's result measured on the duo first.*

Not listed: how the engine queues clip file loads (63969, 63997) and what furniture does to an actor's capsule (40063).
The first constrains how a game asks for clips, not what a player sees; the second is movement's.

## Open questions

- **Animation mods' own random picks** (Open Animation Replacer): R1's "same pick" or out of scope? An open bug says
  they differ; the generator is the mod's, not Skyrim's.
- **How alike, how late?** No source gives a limit: today's measures are 150 to 300 ms behind and a leaning NPC's
  hands 5 to 13 units off.
- **A player in first person:** nothing states what the other games show of it; assumed its third-person animation.
- **An actor nobody looks at:** does it have to animate on a game (its sounds, the animation events scripts hear)?
  R1 only covers one that is watched.
- **Head tracking:** filed under dialogue and AI above, but players see it as animation, and it has open bugs.
