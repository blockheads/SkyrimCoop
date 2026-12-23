# Actor movement and the character controller

How the engine moves an actor each frame, which parts decide where it goes and which give it a physical body,
and what a copy needs. IDs are Address Library IDs for 1.6.1170; "our name" marks names with no community name.
Read 2026-11-02 in IDA (`ApplyMovement` 37356, `Move` 37507, `SetPosition` 37309, `UpdateMovement` 37350).
The jobs around it: `actor-ai-and-copies.md`. Held bodies against capsules: `physics.md`.

## The frame

```
Job_Actor_movement → Actor::UpdateMovement (37350)
  MovementControllerNPC::Update (41717)          decision: paths, packages' goals
  if dt > 0:
    37355
    Actor::ApplyMovement (37356)                 ← copies skip all of it today
      how far: one of
        graph bIsSynced     → the paired animation's offset (`Actor::ApplyMovement`, 39590)
        else                → movementController (+0x150) vfunc 7: direction, speed, turn
                              (bSpeedSynced: speed from the graph's Speed × scale)
                              translation = dir × speed × dt, rotation = turn × dt
        ragdoll/bleedout    → kFollowRagdoll (0x1000) on the controller, no translation
      ModifyMovementData (vfunc 0x11A 37990)      zero if the controller is pinned
      fly states (flags1 & 0x1C0000, not furniture as this said until 2026-11-05): ActorMover (41633)
      if the cell is attached:
        heading and pitch from the rotation
        Actor::Move (vfunc 0xC8, 37507)           ← the physical step, below
        ComputeMotionFeedbackSpeedAndDirection (0x11D)
        UpdateFeedbackGraphSpeedAndDirection (0x11E)  writes the graph's Speed/Direction
      else: TESObjectREFR::SetPosition, no controller
    vfuncs 0x11B, 0x11C(controller), 0xAF(controller), 0xB0, 1406EE240
```

`Actor::Move(dt, localDelta)` (CommonLib name, vfunc 0xC8):

```
if unseen/far (our name MoveOnNavmeshUnseen, 1406AB870):
    walk the navmesh, put the controller there, capsule collision OFF (layer 30, bit 0x8000)
    return                                        (this is what kFarAway, bit 18, gates)
input = {dt, angles, delta rotated by the heading, speed}
rigid-body controller: bhkCharRigidBodyController 78276
proxy controller:      bhkCharacterController 78275  → Havok's character step:
                       collide, slide, support, push bodies (objectInteractionCallback 79133)
state changes → fall / land actions (default objects +488 / +496) through ActorMediator
actor position = controller position × 69.99 (Havok units), land height clamp (> 30 below)
kChaseBip (0x800): follow the ragdoll's pelvis instead
```

`Actor::SetPosition(pos, true)` (37309, our `Actor::ForcePosition`): `TESObjectREFR::SetPosition`, then the
controller warped to `pos` (1406B01D0), its linear velocity zeroed (vfunc 0x38), +0x240 = 0, flag 0x80 cleared.

## Decision or physical presence

| Piece | Kind | A copy |
|---|---|---|
| `MovementControllerNPC` update (41717), its output (vfunc 7) | decision: where the AI goes | its owner's motion instead |
| `bIsSynced` paired offset | decision of the paired animation | its owner's motion |
| `ModifyMovementData` (0x11A) | decision (pinned controller) | not needed |
| `ActorMover` (41633) | decision: fly states (flags1 `0x1C0000`) | its owner's motion |
| Heading/pitch from the turn | presence | its owner's rotation |
| `Actor::Move` (37507): Havok's character step | **presence**: collision, support, pushes bodies | **needed** |
| Fall/land actions in `Move` | decision of the graph | refused on copies (`HookPerformAction`), the owner's replay plays them |
| `MoveOnNavmeshUnseen` (kFarAway) | presence, vanilla's cheap path | same as an NPC |
| Motion feedback (0x11D/0x11E): graph Speed/Direction | decision (graph floats) | would overwrite the replayed floats: skip |

## Why a copy's capsule does not push bodies

Before 2026-11-02 (below, "Copies step") copies skipped all of `ApplyMovement` and were placed each frame by `ForcePosition`. The capsule is at the copy's
position (the warp moves it), but:

- its velocity is zeroed each frame, so the character state never sees motion,
- Havok's character step never runs, so no support (`kSupport`, `kCanJump` off: flags `40200000` vs an NPC's
  `40240500`, `physics.md`), and
- the controller is a phantom: a dynamic body does not collide with it. Only the step's
  `objectInteractionCallback` (79133) pushes bodies away. Without the step nothing stops a held or falling body
  entering the capsule.

So a copy needs `Actor::Move` with its owner's motion, not `ApplyMovement`'s decisions.

## Copies step (2026-11-02)

```
CharacterService (each frame, the owner's interpolated place)
  CopyStep::Choose(lying, at, goal)   Leave (its ragdoll places it), Step, or Place past kSnap 64 units
SkyrimBridge::ApplyRemoteMovement
  Step:  the goal on the actor's extension (CopyGoal), HasCopyGoal
  Place: ForcePosition, as before
Job_Actor_movement -> HookApplyMovement (the copy's ApplyMovement)
  no controller or cell not loaded -> ForcePosition(goal)
  else Actor::Move(dt, goal - position in its own frame)
after the physics step: the engine writes the actor's place from its controller (TESObjectREFR::SetPosition 19790)
  HookSetPosition refuses that on a copy, except while HasCopyGoal
```

- **What `ApplyMovement` passes** (IDA, 0x14066A692): `Move(this, dt, &translation)`, where `dt` is its own
  argument (`xmm10`) and the translation is this frame's step in the actor's frame (x right, y forward, z up). The
  translation is direction × speed × dt, rotated by pitch only when swimming or flying (flags `0x3C000`).
- **The write-back is not in `Move`.** Its probe showed the actor's place unchanged across the call while the
  controller moved. The place is written later from the controller, through `SetPosition`. With our hook refusing
  that write, the controller ran 250 units off on its own (step velocities over 1000) while the copy stood still.
- **Measured** (`guest-holds-into-npc`):
  - the guest's bucket pressed against her copy stops 18.3 to 21 units from her axis, against 19.7 for an owner;
  - before the change it reached 1.8, and her copy's capsule was shoved 43 to 61 units off;
  - her copy's controller stays on her (0.0 off).
- **Tests:** GameTests "A guest's player presses a held plate against a host NPC's copy" (the fake's capsule pushes
  only for a stepped copy: `FakeEngine::Actor::Stepped`); UnitTests `[copy-step]`.
- **A still copy kept the clutter beside it awake** (2026-11-13, `guest-swing-moves-host`): its step was `goal -
  position` every frame, never quite zero (Havok's step lands about 0.04 units short), so its body was given a new
  velocity each frame, and `hkpCharacterRigidBody::setLinearVelocity` (62456) wakes the body's island whenever the
  velocity differs (read in IDA). A still NPC sets none: `bhkCharRigidBodyController::ApplyVelocity` (79201) skips it
  while supported (`kSupport`) and still (read in IDA). Measured with `who_wakes`: a ladle 28 units from the guest's
  copy woke 40 times in 20 s, every time through the copy's body, so it never slept and the guest kept it keyframed
  (unhittable, ungrabbable). Now a copy within `CopyStep::kStill` (0.5 units) of its goal steps by nothing
  (`CopyStep::Translation`): 0 wakes in 20 s, the ladle asleep in both games. Tests: UnitTests "A copy on its owner's
  place steps by nothing", GameTests "A guest's player stands beside a bucket the host knocks" (the fake's step lands
  `kStepShort` short and a non-zero step wakes what is within `kIslandReach`).
- **A stepped copy shoves a player it lands on** (2026-11-03, `follower-lands-on-guest`): the host's Lydia moved
  onto the guest's arrival spot; on the guest's game her copy kept its place and the guest was pushed 27 units out
  (ending 55 to 60 units apart). The arrival stack lets them pass through
  (`docs/design/host-authority-migration.md`, "Arriving together"); the fake models it (`FakeEngine::ShovePlayer`).
- **References:** TES3MP writes a copy's direction into the engine's movement settings, so the engine steps it, and
  snaps it past 40 to 80 units. PLANCK ignores an actor's collision for a moment after a warp. Notes:
  `docs/research/sync-and-testing-references.md`.

## Where a copy's step falls in the frame (2026-11-09)

Read on 1.7.104 (the frame job table at `0x1420B4D00`, `Job_VM_update` 39074, `Job_Actor_movement` 39053,
`Job_Cell_animations` 39067, `UpdateExteriorWorldJob` 18870, `bhkWorld::Step` 77851; names and comments in IDA):

```
frame N, the job table in order
  Job_Actor_movement   UpdateMovement -> our HookApplyMovement: Actor::Move toward
                       the goal set by frame N-1's update (velocity = delta / dt)
  Job_Actor_animation
  Job_VM_update        HookVMUpdate -> World::Update: copies' goals for N+1,
                       Place (ForcePosition) at once
  Job_Cell_animations  13291 -> 18870 -> bhkWorld::Step: Havok integrates the
                       controller velocity over this frame's step
  Job_Ragdoll_post_physics, then render
```

So a stepped copy shows its goal one frame after our update sets it, a placed one the same frame: a constant lag,
but a frame held where a copy switches from Place to Step (a landing). Table order is read; that the entries run in
that order within one frame is inferred from the list's sync entries (to confirm with a frame-counter probe).
`copy-clock.md` ("In the frame") said our update runs before the movement job, from the direct call in
`Main::Update` (0x140658DB5), which runs only with `byte_143230521` set.

## A copy in the air (2026-11-03)

A stepped copy cannot jump. Havok's character step moves it across, but its height is up to its own support
and gravity: an upward step on the ground does nothing. Measured in `copy-jumps-smoothly-host` (now `copy-jumps-smoothly-guest`), before the fix
(heights above the ground, the owner's 74-unit standing jump in 0.9 s):

```
owner  0 → 10 → 27 → 43 → 55 → 64 → 70 → 73.8 → 70 → 61 → 49 → 33 → 13 → 0
copy  -1.8 (180 ms on the ground) → placed at 62.7 (past kSnap 64 off)
      → falls by its own gravity to 0.2 in 250 ms → placed at 71 → falls to 0
```

Two hops a jump, both ways (host's player on a guest, a guest's on the host): the stutter players saw.

```
owner: Movement::OnGround = its controller on the ground (state 0: SkyrimBridge::IsOnGround)
copy:  both snapshots around its playback time on the ground -> Step (Place past kSnap)
       otherwise (take-off to landing, swimming, climbing, flying, any state not met yet) -> Place
       late snapshots off the ground carry it on across, its height held (never into the floor)
```

The step is the exception, used where it was seen to follow faithfully (a controller on the ground, where it
gives a copy's capsule its pushes); a state we have not met falls to Place, right for position, without pushes.

skymp moves its copies with `TranslateTo` (kinematic: no gravity or support) the whole time; we keep the step on
the ground for its pushes. After the fix: copy peaks 73-74 against its owner's 74, turning once in the air.
Tests: GameTests "A jumping player's copy rises and falls with it, never stuck on the ground" (the fake's step
never rises), UnitTests `[copy-step]`, TPTests `ReferencesMoveRequest`; scenarios `copy-jumps-smoothly-host` (now `copy-jumps-smoothly-guest`),
`copy-jumps-smoothly-guest`.

## A copy in furniture (2026-11-05)

Players saw NPC copies vibrate on the guest's game, 0.6 to 1.8 units each frame, going in or out of a chair, bed or wall
lean. Read in IDA (1.7.104); names and comments in the database and `ida_notes_1.7.104.tsv`.

```
NPCs have a bhkCharRigidBodyController (bUseCharacterRB, Character 37171): physics simulates the capsule.
  (the player and flagged races have a proxy controller instead)
each frame   Actor::Move (37507)
               sit state 0:    CharacterStep (78275), velocity = delta / dt
               sit state != 0: StepOrStop (78276) with no step; capsule placed at position + delta
after physics  bhkCharRigidBodyController::postSimulationCallback (79185)
                 -> move-finish (38322) -> 37998 -> 43691: SetPosition(GetPosition(true))
into furniture BGSProcedureSit/Sleep -> AIProcess::SetSitSleepState (39912)
                 -> AIProcess::EnterFurnitureCollision (40063): capsule filter |= 0x8000, collision off
               leaving: SetSitSleepState clears 0x8000; Actor::Move clears it at sit state 0
```

A copy runs no AI, so it never runs `SetSitSleepState`: its sit state comes from its spawn's graph state (both actor state words) and its
owner's replayed actions, and its capsule kept colliding. In its chair or against its wall, physics pushed the capsule out each step. `HookSetPosition`
lets the write-back through while a copy is stepped (`HasCopyGoal`), so the copy moved there, and the next frame pulled
it back to its goal: the shake. The push depends on the furniture's shape, so it repeated every few frames.

The fix: a copy's capsule collides when its owner's does. Each movement snapshot carries `CapsuleCollides` (filter bit
`0x8000` clear on layer 30, `Actor::CapsuleCollides`), and the copy's capsule is turned off with it
(`Actor::SetCapsuleCollision`, 37006). This is not a furniture rule: it follows whatever turned the owner's collision off (furniture 40063, mounting, a
mod), and a copy in a chair no longer shoves a player walking past.

A copy whose owner's capsule collides with nothing is placed, not stepped (`CopyStep::Choose`): out of furniture
`Actor::Move` clears `0x8000` before its step (`0x14068990A`, then 37006), so a step would turn the copy's collision back
on. The engine does not step such an owner either: in furniture `Move` takes its no-step branch, far off it moves on the
navmesh.

**Never on in its own seat.** The engine never has a seated capsule that collides. 39912 clears `0x8000` as it
writes sit state 0. Failing that, `Actor::Move` clears it at sit state 0, in the call that then steps (`0x14068990A`).
The seated branch of `Move` leaves the bit alone: it turns the capsule (78292) and places it. A copy's own sit state ends
some frames after its owner's, with its exit clip. Until 2026-12-22 `Place` turned the collision on as soon as the owner's
was, while the copy still sat inside the furniture. In five traces (Frodnar three times, Embry, Hod) the next step's
seated branch was followed by one physics step that threw the capsule 12 to 47 units straight away from the furniture,
for one frame. Which contact threw it was not read. Now a copy's capsule stays off until the copy leaves the seat itself
(rule `PlaceFor`). A copy that is only placed, such as a passenger who got off into deep water, never takes the step that
turns it on, so its placement does. GameTests: "A copy whose owner has stood up is not thrown from its seat before it
stands itself", "The unseated player can land late, lose the horse or start a new ride".

The capsule is not all 40063 does: it also puts the actor's own 3D's bodies, keyframed, on layer 33 in the world, and the
crosshair takes a seated actor only through them, and it detaches the actor's graphs from the physics world first. Since
2026-11-09 a copy's bodies and graphs mirror its owner's as its capsule does (`Movement::BodiesLayer`, `GraphsStepPhysics`;
`dialogue.md`, "The crosshair on a seated actor").

So an NPC moving far from the host's player (`MoveOnNavmeshUnseen`, past `fVisibleNavmeshMoveDist` 4096 or
`fNotVisibleNavmeshMoveDist` 2048), its collision off, has a copy the guest passes through, as the owner would.

Measured with the `jitter` readout, frames turning back on themselves while in furniture, two rounds of six Riverwood
NPCs sent through their furniture (about 20 s each):

- stepped, collision on (the old code): 824 and 134
- stepped, collision off as the engine does it: 1 and 0
- placed: 0 and 0
- both: 0 and 0; the scenario on two fresh boots: 0 in furniture, at most 3 overall
- owners: none

Collision off alone stops it, so the first fix (placing copies in furniture, keyed on their sit state) was dropped for the
generic one.

The first account here blamed the controller's centre offset `+0xC0`. Its writers are constructors (bhkCharProxy
ControllerCinfo, 0x1410970A0), so it does not change frame to frame. Also ruled out, by measurement or by reading:

- The calendar, sky and clock speed: about 10,000 frames with no hour going back and no weather or speed change. One
  2.45 h jump came in the window after a hot reload's reconnect; none in the 1,805 frames after it. Not seen in play.
- Sync points (#12): 6 loads in 10 s. A graph load cannot shake at frame rate.
- The step's gain: velocity is delta / dt.
- Root motion (37996): stored in the process for `ApplyMovement`; moves the actor directly only in ragdoll.
- `Move`'s sit branch heading: `GetHeading` is `rotation.z`, as `CopyStep::Local`.

Why it appeared now: copies have been stepped since 2026-11-02 (above, "Copies step"). Before that they were placed every
frame, and `HookSetPosition` refused every write-back. The animation merge (#12) is not the cause.

Tests: GameTests "A copy's capsule collides only when its owner's does" (the fake's colliding copies in furniture are
pushed off their goal, and a step out of furniture turns collision back on; fails without the sync or without placing),
UnitTests `[copy-step]`, TPTests `ReferencesMoveRequest` (the new field), scenario
`copy-leaves-furniture-steady`.

**How far, not how often** (measured on 1.7.104, 2026-12-21). Local diagnostic `chair-both-evidence` (run
`20261221-010420`) filmed Embry, Frodnar and Hod on both games, three rounds of `npc-copies`' get-up, with each
frame's position. The owners' own turns backed up at most 1.05 units in any 60 frames. The copies turned back more
often (up to 22 turns), but each by 0.25 to 0.5 units on average and 1.1 at most: 2.9 units in 60 frames at most. Once,
Embry's copy, getting up (its sit state still 4, the owner's already 0), was 47 units away for one frame and back, 31 ms
after our stand-up seat work moved its bones to layer 0 (`Copy 0003550C seat work 1`); the owner stood still. Only 2
turns, so the count missed it. The furniture check now sums how far each turn steps back (in furniture, and in any
60 frames) and fails above 10 units: the shake fixed above was 29 turns of 0.6 to 1.8 units. The one-frame pop was the
seated capsule that collided ("Never on in its own seat", above).

**Getting up** (2026-11-18, read in IDA, 1.7.104; measured on the duo): the owner's exit is an action whose graph
event is `IdleChairExitStart`. Applied to the copy, `ApplyActionGraphEffects` (39004), on its started-action path
(`a3` set), sees `chairExitStart` (and four other exit events) and sets sit state 4, wants to stand, through
`Actor::SetSitSleepStateFromGraph` (39000). Nothing there ends 4: an NPC's 4 ends only in the exit clip's
`ChairFurnitureExitHandler` (42835), which sets 0 from states 1 to 4; the player's `PlayerFurnitureExitHandler` (42837)
sets 0 with no state check. Inferred, not measured: a copy whose graph plays no exit clip after the 4 would stay on 4,
which may be how the 2026-10-27 copy was left there. Measured at QASmoke's cooking spit: the copy went 0, 3
(`IdleCookingSpitEnter`), 0 on the guest's Tab out, after a plain exit and after Tab right after the craft box's Yes
(`guest-leaves-crafting-mid-craft`). The 2026-10-27 copy left on 4 was not seen again.

## A culled actor keeps its pose (2026-11-05)

Read in IDA on 1.7.104 (`owners-walk-slide`: 40335, 106433, 38054, 38009, 37361), checked on the duo. Why the host's
own NPCs seemed to "move without walking" after an arrival: the engine does not pose a skeleton the camera culls.

```
HighActorCuller::CullActor (40335, Precision's CullActors), each high actor, each frame:
  nibble = 2 if its 3D has a fade node | 4 if faded in (+0x130 >= 1e-5)
  if faded in and not yet culled: | 1, occluder test (BSCullingProcess::IsNotOccluded 106433:
                                        occlusion planes and boxes)
      failed -> 3D flags |= kNotVisible (1 << 20), nibble &= ~2
  Actor+0x27C low nibble = nibble     7 drawn, 5 faded in but occluded, 2 not tested
Actor::ModifyAnimationUpdateData (38054), the graph update's data:
  visible = !(3D flags & kNotVisible) or seen within a few frames
  force   = kForceOneAnimgraphUpdate / kForceAnimGraphUpdate (copies) / keyword
  neither -> the graph runs (its events fire, Speed follows the package) but no pose is
             written: the bones keep their last pose while the controller moves the actor
Actor::ProcessTracking (38009): kWasInFrustum (+0xE8 bit 21) = (nibble == 7)
  written only here, and ProcessTracking is gated (37361), so the bit goes stale
```

Measured 2026-11-05 (duo, animation trace with root, feet, cull and movement state): host owners in cull state 5 move
their feet 0.01-0.26 units per unit travelled, drawn ones (2 or 7) 0.74-1.17. Dorthe ran 1,234 units culled with her
foot bones still, while `kWasInFrustum` read true. Copies on the guest stay posed when culled (0.51-1.42): we set
`kForceAnimGraphUpdate` on them. The gait check (`GaitWatch`, `watch_walks`) now counts drawn steps only, and the
observer's pose comparison reads `pose_visibility.drawn` (the 3D's `kNotVisible`) instead of `was_in_frustum`
(`culled-npc-pose-readings.md`). Vanilla control (`ref_steps vanilla=true`, the stand-in started in Riverwood): the
same NPCs walk with steady steps.

## Motion-driven and the Virtual Path Follower (2026-11-05)

Read in IDA on 1.7.104 (every ID below read; measured where it says so). `MovementControllerNPC` (Actor+0x150, `Code/engine/AI/Movement/`) has a movement
state at +0x1C0 and two agent sets, picked through its `IMovementMotionDrivenControl` (+0x128):

```
slot 1 SwitchToLoadedSet (41701)    +0x1C9 = 1: standard path agents (Bethesda's functor name)
slot 2 SwitchToUnloadedSet (41702)  +0x1C9 = 0: the set with the Virtual Path Follower
slot 3 StartAnimationDriven (41704) graph event AnimationDriven (42875): the graph's root motion moves it
slot 4 StartMotionDriven (41703)    graph event MotionDriven (42874): the controller moves it;
                                    unloaded set -> state 10/11, the Virtual Path Follower (Advance 92556):
                                    speed x dt along the path, a position write, no animation
slot 6 IsMotionDriven (41706)       states 1,2,3,7,8,10..14; slot 7 (41707) animation-driven 0,4,5,9
who switches:
  Actor::CreateMovementController (37793)  high -> loaded set, else unloaded
  Actor::MoveToHigh (37621)                -> loaded set + StartMotionDriven
  MoveToMiddleHigh (37624) / MoveToMiddleLow (37623) / MoveToLow (37622) -> unloaded set + StartMotionDriven
  MovementControllerNPC::LoadGame (41716)  saved state 10/11 -> unloaded set
Character::UpdateProcessLevel (37501) <- GetDesiredProcessLevel (37503):
  3D and cell attached -> high; loaded, not attached -> middle-high
```

A middle-high actor is in no animation job (only high actors are, 41466), so the Virtual Path Follower steps it every
few hundred ms while its graph stands. Seen 2026-11-05: Riverwood's 0x13491 went middle-high when the party entered the
Sleeping Giant (the exterior stays loaded, not attached) and stepped 36 times until the party came out. No player can see
it there. Once (unexplained, process level not yet recorded): Gerdur stepped 39 units every 0.46 s with an idle graph
while the party stood in Riverwood; not seen again in 55 s of co-op or 60 s of vanilla traces.

In `20261220-222956-npc-copies`, the guest returned to the Sleeping Giant Inn. The gait
reader still counted both guards on the Whiterun plains as drawn for 111 steps. Both
travelled 232 units with their feet still. In the repeat with cell readings
(`223659`), the guest stood in the inn (133C6). All five readings put both guards
(D8C55 and D8C56) in the detached exterior 9A26, state 4, with their models still
loaded. D8C56 covered 229 to 289 units in each reading without moving its feet.

Read again on Steam 1.7.104. TES::IsCellLoaded (13308) distinguishes a buffered
cell (states 3 to 5) from an attaching or attached one (6 or 7). 37503 reads the
actor's parent cell (+0x60) to choose its process level. 41466 requires state 7 at
cell +0x44 to schedule animation. A clear culling flag on a buffered model can
therefore outlive the last frame in which a player could see the actor.

## KeepOffsetFromActor (2026-11-13)

Papyrus `Actor.KeepOffsetFromActor` (54709) turns its angle offsets from degrees to radians, makes the target a handle
and calls `Actor_SetKeepOffsetFromActor` (0x1406A9C90): the actor's movement controller (`Actor+0x150`) asked for its
`IMovementSetKeepOffsetFromActor` interface gets `{target handle, offset xyz, angle xyz, catch-up radius, follow
radius}`. `MovementPlannerAgentKeepOffset` keeps the same fields (+0x38 handle, +0x3C offset, +0x48 angle, +0x54
catch-up, +0x58 follow; its save and load, 42185/42186). The planner's per-frame step, and so how it turns an actor that
has arrived, is not read yet: `play`'s follow faces the copy itself with the harness's `face` when it stands. Measured
on the duo: beyond the catch-up radius it runs (300-450 units/s), inside it walks (repro-mcp.md, Speeds).

## A copy's pose between its owner's updates (2026-11-23)

Read in IDA on 1.7.104 (63568, 63582, 63587, 63589, 63581 `coop_BShkbAnimationGraph_PoseFromBuffers`, 63575
`coop_BShkbAnimationGraph_ChooseLod`; names and comments in the database; 63568, 63582
and 63589 first read in `agent-copy-idle-graph.tsv`, 63562 and 63563 in `agent-floating-body.tsv`):

```
BShkbAnimationGraph: two generated poses, +0x220 newer, +0x228 older, swapped at each behaviour update (63587)
                     their times to go +0x1E8/+0x1EC, less each frame's dt
63587 near (or interpolation off, +0x2B clear): steps every frame by dt; +0x1E8 = 0, +0x1EC = -FLT_MAX
63587 far, interpolation allowed: steps a whole interval ahead at once (longer with camera distance)
63589 the frame's pose: generated this frame (+0x246) -> 63568; else 63581
63581 one time ahead (>= 0), one past (< 0): weight +0x230 = 1 - t_a / (t_a - t_b), the two poses blended (63582)
      otherwise: the newest pose as it is
```

So a vanilla NPC near the camera poses every frame by its own frame's dt, and a far one steps ahead and blends
between frames. A copy on its owner's stream (`GraphStreamHooks.cpp`) runs its owner's updates whose tick has come,
with interpolation off: a frame with none due shows the last pose unchanged, and the next frame runs two. Measured on
the duo (`smoothness`, the mover in third person, the watcher facing the copy, the trace's `graph_update`): owners ran
one update every frame; the guest's copy of the host ran 0 or 2 in 5-12 % of its frames, the host's copy of the guest
in 19-23 %. Its playback clock stepped by its own frame (within 3 ms) on those frames too: both games' frames vary
(16.5-24 ms here) independently. That the jitter apart is the cause is inferred; GameTests reproduce it from that alone.

Since 2026-11-23 a streamed copy keeps each replayed generate pass's pose (the newer output's track 2) and, after its
replay, writes the pose blended from the two around playback less 1.5 owner frames into that output. 63589 then runs 63581,
which poses the skeleton from it with foot IK. With its ragdoll in the physics world (63564) 63581 leaves the skeleton
to the ragdoll passes (63562 / 63563, reading the same output), and those run only for a graph 63587 registered that
frame (63761, `physics.md`): a ragdolled copy still holds its pose in a frame without an update
([bugs.md](../../bugs.md#a-ragdolled-copy-holds-its-pose-between-updates)). The older output cannot be used as the engine does:
the every-frame path of 63587 empties its pose track after each update, and 63568 refills only the newer
(`docs/design/graph-input-stream.md`, "A pose every frame").

## Others

- Precision hooks the `ApplyMovement` call in `UpdateMovement` (+0xFB) to scale `dt` for hitstop; po3-Tweaks
  hooks the same call to clear a bumped body's collision filter (`ToggleCollision.cpp`).
- skymp drives remote actors with Papyrus `TranslateTo` toward the predicted point plus `KeepOffsetFromActor`
  for the gait (`skymp5-client/src/sync/movementApply.ts`): the engine moves them, it never teleports except
  across cells or past a distance.

## A copy's rest height (2026-11-23, 2026-12-22)

A copy is an NPC with a `bhkCharRigidBodyController`; its owner, a player, has a proxy. On the same floor the rigid body
rests lower: body readouts put a player's feet 0.4 above a layer-30 floor ray and NPCs' 0.7 to 1.5 below. A guest's
copy stood 0.53 under the guest on WarehouseTraps' gas plate, too little for a step up. What reads its place saw it
there: an explosion placed at its feet went under the plate (`docs/design/traps.md`).

So `StandingHeight` gives a stepped copy on its owner's place (within half a unit across, 4 units up or down) its owner's
height. The capsule is not warped. Walking counts: the step lands 0.04 short. Left out: a copy its capsule's collision
holds off its owner's place (furniture, an NPC) or a ledge apart, whose own height is the true one until it catches up.

### Who writes a standing actor's height (read in IDA on 1.7.104)

```
physics, move-finish event   37998 -> 43691   the controller's place; under foot IK the
                                              height stays as it is
after physics                41447 -> 43690   foot IK: height + the graph's correction
                                              else: toward the controller, 15 x the
                                              frame's seconds of the way
```

43690 has the frame's last word. It skips a hidden 3D (flag 0x100000), a seated actor and a ragdoll. It uses the graph's
correction only on the ground (state 0) with controller flag 0x20000 clear, up to 32 units from the controller.

### A slope (measured on the bank in Riverwood, 36 degrees, 2026-12-22)

- The correction there is 20 to 22 units, and a frame takes 16% of what is left (4.1, 3.4, 2.9 units ...). A frame a
  quarter longer took 1.27 times as much, so it goes by time.
- A player in first person is not lowered: their 3D is hidden. Their copy's is.
- The rule used to look at one frame's write. That write was 3.4 to 4.1 units from the owner's height, around its
  limit of 4. In 103 of 104 recorded stands the copy was put back each frame and hung in the air with both feet level.
  When a change of pose made one step larger, it sank the whole way and stayed down.
- Now the rule asks where the feet belong: `from + (to - from) / min(15 x seconds, 1)`. Within 4 units of the owner's
  height that is the same floor. Further off, Skyrim's own foot placement decides (a detour on 43690).
- A ridden horse is always on show, so its driver's game has already lowered it. Its height is set at each write of its
  place (`TESObjectREFR::SetPosition` 19790), not at 43690: its riders take their seats from it between the two. Set at
  43690 only, a passenger sat 15 units over the saddle on the bank (`native-mounts-bank`).

### A body out of view (read in the 1.7.104 executable, 2026-12-23)

- Both jobs after physics (41447 at `0x140789464`, 41375) test the 3D's flag 0x100000 (`kNotVisible`) and pass over
  43690 when it is set. The move-finish write (43691 -> 19790) is then the last: the controller's own height.
- With the correction on 43690 alone, a copy its watcher did not look at stood at its capsule's height, on QASmoke's
  floor 6974.60 under its owner's 6976.35. Of 1778 stored pairs since that change 70 were 1.75 low, 62 of them more than
  75 degrees off the watcher's heading. Of 12042 before it, none.
- Measured live (`QASmoke`, the owner walking a few steps): 84 of 84 readings of a copy out of view were 1.75 low, 8 of 8
  in view were level. A copy already at rest kept its height out of view (60 of 60), likely because 43691 keeps it.
- An explosion placed at such a copy starts under the floor. Its height also kept the copy stepping (physics.md, "A copy
  lower than its owner never stood still").
- `HeldAtWrite`: a copy out of view is held at the write (19790), as a ridden horse is. In view 43690 decides.
- On a slope a body out of view keeps its controller's height until it is seen. Then its feet come down.

## A walk over an outdoor cell border (2026-12-18)

Skyrim changes a walking actor's cell without moving it: `Character::UpdateCellAttachment` (37352, from 37360 for high
actors) reads the cell under the actor's position and queues task 84 (QueueUpdateParentCell). A copy is driven by the
same controller, so its cell follows its steps too.

- **The fault** (native-mounts W2): any change of cell counted as an arrival. Every 4096 units a copy was put on its
  owner's newest point (y -16331 to -16386 in one frame) and stood still for 150 ms until playback caught up. `MoveTo`
  also took a rider off its horse.
- **Before the rewrite** (`dc4d621a2`, `MovementService`): another worldspace or another interior was an arrival. Two
  cells of one worldspace were not compared.
- **Now:** `MovementPort::Borders` answers for two attached, neighbouring outdoor cells of one worldspace. Only that step
  is ordinary, and only under the usual arrival distance. Interpolation names the cell by `GridOf`.
- **2026-12-23:** a copy further behind than that (the host's game stood 171 ms while it loaded the next cells) is put on
  its owner's point with `SetPosition` as inside one cell. `MoveTo` had taken the guest off its horse for a moment.
- A city's worldspace uses Tamriel's coordinates, so its grid alone cannot tell a gate from a border: the port compares
  the worldspaces.
- **What the host accepts** (2026-12-19) is a separate question, because `Borders` needs both cells attached and a guest
  walks over borders far from the host. `Adjoins` compares grid squares, and an interior's positions fall in squares
  too. `CellPort` says whether either cell is known as an interior, and a change of cell with one of them
  needs a teleport. An unload keeps the cell's form (13721 frees its references), so this covers cells far from the host.
- Accepted: two outdoor cells of different worldspaces in neighbouring squares, neither loaded on the host, pass as a
  border. An honest game still sends the teleport there.

## A goal outlives its place (2026-11-24)

On arriving somewhere, copies crossed the screen in a few frames (88 to 160 units each; what caps the
step was not read). A copy steps in the movement job
(`HookApplyMovement` 37356 -> `StepCopy` -> `Actor::Move` 37507) to `ActorExtension::CopyGoal`, which only
`ApplyRemoteMovement` writes. `RunRemoteUpdates` left a copy alone until it had two snapshots, and an arrival leaves it
with none (`InterpolationSystem::Restart`, a spawn: `Setup`). So the job kept stepping the moved copy to the goal of
the cell it had left, and `HookSetPosition` (19790) let that be written back because `HasCopyGoal` was set.

```
guest arrives          copy moved to its owner's new place (MoveActorTo)
movement job           Actor::Move toward the OLD goal, 88 to 160 units a frame
second snapshot        goal new: more than CopyStep::kSnap off, so placed back
```

- **Measured** (the duo, `races`: frames around a race with the goal and the owner's snapshots): guest, coc Riverwood,
  host's player's copy at (17171, -47068), 147 units off its spot, goal (-1377, -490, 321), the Bannered Mare's, with
  one snapshot. After the fix: on its spot in that frame, no goal. With the hold switched
  off again (2026-11-25): NPC `1066DE`'s copy stepped 162 then 77 units on one snapshot, its goal still live.
- **The fix:** with fewer than two snapshots a copy is held where it is (`CharacterService::HoldCopy`, `Place`: it drops
  the goal and zeroes the controller's velocity, 37309), not on a mount or lying. Tests: GameTests "A copy that
  travels stands at its owner's new place", scenario `copies_keep_place_on_arrival`.
- **Late snapshots (2026-11-25).** Movement goes on ENet channel 1, jumps and spawns reliably on channel 0: one stamped
  before a jump can arrive after it, and old -> new then interpolates as a sweep (or an old cell moves `OwnerPlaceComponent`
  back). GameTests "A snapshot older than a copy's jump never takes it back" (injected; not seen on a line).
  - `Restart` and a spawn keep their tick (`NotifyCharacterSpawn::Tick`) as a cutoff (`SnapshotAge`): older places are
    dropped, their actions kept; the host's record of a player too. However late; never ahead of this game's clock;
    0 again when the owner changes (`HoldService`, `GiveUpOwnership`).
  - The other way round, an older jump or spawn keeps newer points and their cell.
  - A spawn built from a copy carries its owner's newest place, cell and tick together (`PlaceFromOwner`).
  - Left: an owner's clock snapping back (`FrameClock`, over 250 ms) right after its own jump holds its copy until the
    clock is past the jump again.
- **The goal dropped at its cause:** `MoveActorTo` clears a copy's goal before the move (`MoveTo` can delete the actor),
  and the hold places a copy at its owner's last place once in its cell. Read in IDA: `BuildJobListFromTable` (35419)
  puts a full barrier (entry 11) between the movement job (10, 39053, which waits for its own list, 69377) and our update
  (23, 39074), so the write never meets the job. `Actor::Disable` (37267) queues; once its task has run 19801 the process is gone and
  41444 skips the actor, so a hidden copy is not stepped from then on. 37313 may queue the controller's warp (36949,
  task 32). `CharacterStep` (78275, read) clamps no velocity; what caps the step is not found.
- **Read, not seen:** the engine itself warps actors near a load, unlike `MoveTo_Impl` with no teleport flag from us:
  37313 (door followers 37648, followers 37434, package locations 37472, sandbox 29002, fast travel 40445) and
  37618 (placing an actor for its package, from `MoveToHigh` 37621). A host NPC warped so after its first snapshot
  would sweep to its new place on guests in one send interval. In the watched arrivals no host NPC jumped in
  one frame (one, `D7505`, was flung 80 units a frame on the host itself), so it has no fix.
  `OnReferenceJump` is where it would go.
- **A copy fitted off the player (seen, 2026-12-20):** `MoveTo_Impl` (56626) warps an actor to our point exactly
  (37313). Entering high process afterwards, from the main loop's temp change list or a queued attach, not inside
  `MoveTo_Impl`, `MoveToHigh` (37621) calls 37618, which fits the actor on the navmesh clear of every high actor and of
  the player. In `npc-copies-exterior` both players land on the same spot, so the guest's copy on the host showed for
  two frames 84 units off and hopped back at our next same-cell `Actor::SetPosition` (37309), which fits nothing. The
  guest's stream never carried that point (probe run 20261220-211301). The copy's first-frame wait now reads the
  landing: a move into another cell is not landed from the read right after our own `MoveTo`, and a waiting copy is
  shown only with its character controller (which follows the fit) and within reach of its target (`StandsAt`). A
  copy already on screen when the fit comes still hops once; only a correction at `MoveToHigh` could prevent that.
  A copy in a cell this game has detached gets no controller: `Actor::InitHavok` (37308) builds it in 37171 only at
  process level 1 or lower and with its cell's state 6 or 7 (attaching or attached). Five copies outside got their
  models as the guest went into the inn and waited out the one-second deadline (npc-copies 20261221-013011). Where
  `MovementPort::Holds` is false, no fit can come, so `StandsAt` takes the copy's place as final.

## The length of a strafe step (Steam 1.7.104, 2026-12-20)

Read in IDA. `BSTimer::Update` (68244) works from elapsed milliseconds or the fixed step.
With at least three samples configured at +0x38 it takes a rolling mean, subtracting the minimum
and the maximum (the latter capped at 50 ms) and dividing by the count minus two. It writes
the unscaled step at +0x1C, then applies the time multiplier at +0x18. `Actor::UpdateMovement`
(37350) passes the step to 37356. In the controller branch of 37356 the translation is the
direction times the speed times that step. Our detour replaces that branch on a copy. It gives
37507 the displacement to the latest playback target. The movement samples and the playback
target were both timed by the interval between calls to `PlaySession::Pump`.

Measured in `20261220-160933-copy-poses-every-frame-guest`, host strafing at 353 units/s.
The guest's copy had 56 speed errors in 284 steady frames. The standard deviation of the
engine frame length was 1.5 ms. The distance travelled divided by 353 varied by 5.1 ms.
That distance correlated with the preceding interval between callbacks (0.76) and barely
with the engine step (0.06). The trace gets its unscaled step from +0x1C in `GraphTrace.cpp`.

A linear replay of the recorded positions with 16 ms sample spacing and the measured delay
of 150 ms gave 55 errors. Pacing just the writer by the engine step left 28, pacing only the
watcher left 18 and pacing both left zero. This calculation leaves out packet loss and the
live delay adjustments. It explains why a test with a fixed interval between callbacks misses
a player speeding up and slowing down while their owner moves steadily.

### The first step after a turn (Steam 1.7.104, 2026-12-20)

Measured on `20261220-202626-copy-poses-every-frame-guest`, guest moving, host watching.
A turn took the copy through a frame with no horizontal step (732). Frame 733 had a
controller speed of 348 units/s over 23.33 ms but went only 4.06 units, half the step.
Frame 734 went 12.60 units in 23 ms, 548 units/s against the owner's 353. The correction
requested all the missing distance at once. In `202109`, frame 521 of the host's course,
a copy went none of its 5.9-unit step after a still frame, then went 11.72 in one frame.

Read in IDA. CharacterStep (78275 at 0x1410652FC) clears controller flag 8 at +0x218 when
the requested translation is close to zero and the vector at +0xA0 is within tolerance.
The flag was clear at 732 and set at 733. For a supported rigid body, 79201 can omit
the velocity write when both velocities are zero. The post-simulation callback 79185
takes its position from the controller. How much of the step the body made is observable
at the next frame. These reads do not establish why it missed exactly half.

### Short walking steps in Riverwood (Steam 1.7.104, 2026-12-20)

In the `204829-npc-copies` trace (`204956-npc-furniture`), the host's Embry turned back
twice. The guest's copy turned back 50 times, all while walking. In 46 of those turns
one of the two frames had zero requested horizontal velocity. In frames 417 to 419 the
copy moved (+0.38, +0.58), (−0.03, −0.03), (+0.18, +0.28). Controller flag 8 cleared
on frame 418. The zero step repeated at 421, 424, 427 and 430. The owner continued
to move about a quarter unit each frame.

The same path through 37507 and 78275 applies here. The copy used to drop any translation
shorter than half a unit before calling 37507. A grounded copy now takes that short step
when the target is moving ahead of it. An unchanged target or a copy already ahead of the
target still gives a zero step, so the clutter beside a standing copy can sleep.
