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

- **R1. For whoever is looking.** An actor animates on every game whose player sees it, whoever else does or does not:
  an NPC the host's player cannot see still animates for the guest who looks at it. Accepted: an NPC too far from the
  host's player for the host's game to animate it need not animate for a guest near it. An actor nobody looks at is
  [close enough](../general/close-enough.md) R5's.
- **R2. A player is shown in third person,** whatever view it plays in.
- **R3. In the order of the game that is right about it**
  ([the same on every game](../general/same-on-every-game.md) R4, [once](../general/once.md) R3). Animations start,
  change and end in the order they do there.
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
or R2. Today an NPC the host's game keeps below high process (out of its own player's reach) animates for nobody,
a guest beside it included; one in high process animates for a guest while the host's player looks away (E8).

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
  Havok's states do not hold all of a graph. Skyrim's own node classes have no internal state class, and their
  running members are left out of their reflection (`BSTimerModifier::secondsElapsed`,
  `BSEventEveryNEventsModifier::numberOfEventsSeen`, a tweener's start and time). *Read 2026-11-09
  (`animation-replay-recovery.md`, "A node's internal state, by reflection").* `BSCyclicBlendTransitionGenerator`'s
  update (63132) writes its blend value into its blender's `blendParameter`, a plain member no state carries; frozen
  (mode 1 at `+0xA8`), the blender keeps the value of the freeze. In mode 2 or 3 (a cross-blend running or asked
  for) it runs a transition effect between two blenders that only its event handler links (63133); a graph given
  mode 2 without that link reads both generators as null in 59960 (called by 63140) and crashes. *Read 2026-11-09
  and 2026-11-10 (IDA, 1.7.104, journal `agent-copy-idle-graph.tsv`). Measured on the duo: a restored graph blending
  left where its source blended right (2026-11-09), and the crash (2026-11-10).* A graph's deactivate (58331)
  releases its variable set unless the graph keeps it when inactive (`+0x48`). Activating a node enters each
  machine's start state before its state is set, and entering a state raises its enter events (59365) into the
  queue: a graph restored that way held 6 to 13 events where its source's queue was empty. *Read 2026-11-09 (the
  same note, "A graph's whole state"); the counts measured.* A source's queue is empty only after its update: 63583
  drains it there, and 63588 hands the events on. An event sent between updates (63591) enters its states at once, and
  their enter events wait for the next update. A point taken before that update has neither the events nor the props
  they bring (E9), so an owner's point waits for an empty queue. *Read 2026-12-18 (IDA, 1.7.104).* A node's sync info (eight sync points and their count)
  is not zeroed when its node info is made (59327): it is copied from the node's previous entry, else left as the
  memory was. The default sync update (58538) writes a count of 0, but a state machine (59348), behaviour graph
  (58336), behaviour reference (59242) and manual selector (59553) never write their own, so their count can be
  anything, more than the eight a sync info has room for. *Read (IDA, 1.7.104, 2026-12-11,
  `animation-replay-recovery.md`, "A node's sync info").*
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
- **E15. A draw or a sheathe the graph refuses stays asked for.** `Actor::DrawWeaponMagicHands` 37279 keeps the
  weapon state in `actorState1` bits 5 to 7. A sheathe from drawn (3) runs `ActionSheath` through `TESActionData`
  41557: taken, the state is 5; refused, 4. A draw from sheathed (0) runs `ActionDraw`: taken, 2; refused, 1. A
  request the other way first undoes a pending one (4 to 3, 1 to 0), and the write at a clip's end (38979, from E2's
  handlers) is skipped while the opposite request is pending. *Read (IDA, 1.7.104, 2026-11-22 and 2026-12-06,
  `actor-state.md`, "What a copy's start leaves out" and "A copy's sheathe"). Measured 2026-12-06: a sheathe asked
  during a draw read 4 for about 46 frames, until its action was taken.* A pending request asked again runs its
  action again; one the other way only undoes it and plays nothing; a draw asked at 2 or 3 (drawing, drawn) and a
  sheathe asked at 5 or 0 do nothing. 37279 never retries by itself: a non-player's high-process AI
  (`AIProcess::UpdateHighProcessAI` 39637) asks again on each pass while the weapon state is not the one it wants,
  so an actor whose AI does not run keeps a 1 or a 4 until something asks again. *Read (IDA, 1.7.104, 2026-12-11,
  `actor-state.md`, "A pending draw or sheathe asked again").*
- **E16. A queued clip load names its requester's lock and callback by pointer, and keeps neither alive.**
  `AnimationFileManagerSingleton` queues a load (63969, 63968) with the callback and the requester's lock. Its job
  (63980, every frame) ends in 63997, which takes every finished live load's lock with no manager lock held, then
  the manager's lock, calls each callback, and unlocks only the loads still live. A cancel (63971, 63986) compares
  pointers and clears a finished load's live byte. A lock freed while its load is queued is taken in freed memory:
  memory since reused reads as held, 63997 spins, the frame waits for that job (36555) and the game freezes with no
  crash. The engine's own requesters cancel before their lock goes (41692, 39258, 39798); by the order read, a
  cancel that comes after 63997 took the lock leaves it held (not measured). The queue takes no reference on the
  callback (63998): a process's instant-set slot (assigned by 39731) is its only owner, the engine loads an instant
  set only into an empty slot (39291), and an interaction's end (39798) releases a kept set instead of cancelling
  the queued load. So a slot assigned again, or an interaction ended with a set kept, while a load is queued frees
  the callback 63997 then calls. And 63997 calls back holding both locks, where a callback (37373) takes the graph
  manager's lock (32932), which `BSAnimationGraphManager::Update` 63358 holds through a graph's update: a load asked
  for inside a graph's update takes them the other way round, and the two jobs stop each other for good. *Read (IDA,
  1.7.104, 2026-11-17, 2026-11-22 and 2026-11-28, `animation-file-loads.md`). Measured: the freeze (a playtest of
  2026-11-16; on the duo 2026-11-17 with freed memory filled), the deadlock (2026-11-22,
  `guest-ivarstead-jail-mouse`, the watchdog's stacks) and the freed callback's crash at 63997 (2026-11-17,
  2026-11-27, and made certain on the duo 2026-11-28).*

Not listed: what furniture does to an actor's capsule (40063), which is movement's.
