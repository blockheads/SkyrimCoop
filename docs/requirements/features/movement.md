# Movement

Where an actor is and how it gets there, as a watching game sees it: its place, facing and pace, on the
ground, in the air and in water.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Where an actor is:** its place, facing and the floor it stands on. Standing still, it stands still, within the
  wobble [close enough](../general/close-enough.md) allows.
- **How it gets there:** the same path at the same pace, walking, running, sneaking, swimming; a jump or a fall
  rises and falls once.
- **An NPC far from the host's player may be shown more coarsely** ([close enough](../general/close-enough.md) R5).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An actor moved at once is there at once.** Through a door, by fast travel, a script or a respawn: on every
  game it stands at its new place, never seen crossing the distance, and nothing takes it back.
- **R2. It is in the way on every game alike.** An actor that blocks and pushes does so on every game; one Skyrim
  lets others pass through (seated, at its furniture) is passed through on every game.

Checked by: the same on every game `GameTests "[copy-step]"`, `"[physics][copy-step]"` (a player standing still),
`"[copy-clock][copy-step]"` (the jump), on the duo `copy-strafes-with-host`, `copy-jumps-smoothly-guest`,
`copy-leaves-water-with-owner`, `dive-client-player`, `copy-leaves-furniture-steady` (an open bug in `docs/bugs.md`);
R1 `GameTests "[travel][copy-step]"`, on the duo `copies_keep_place_on_arrival`, `teleport-keeps-copies`; R2
`GameTests "[copies][copy-step]"`, on the duo `copy-leaves-furniture-steady`, `guest-holds-into-npc`. Nothing checks
facing, stairs, slopes, sprinting, a fall off a ledge or a creature standing still.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
From `docs/re/systems/actor-movement.md` unless another file is named.

- **E1. An actor's place is its character controller's.** `Actor::Move` 37507 runs Havok's character step (78275,
  78276); after the physics step the controller's place is written to the actor (79185, 38322, 37998, 43691,
  `SetPosition` 19790). *Read 2026-11-02 and 2026-11-05 (IDA). Measured 2026-11-02 (a probe: the actor's place
  unchanged across `Move` while its controller moved).*
  While an actor is in a ragdoll (`Actor::IsInRagdollState` 37491: dead without flags2 `0x10`, knock states 1 to 5 or
  7, or `Actor+0xE8` bit 31, not knock state 6), its transform-delta sink
  (`BSTEventSink<BSTransformDeltaEvent>::ProcessEvent` 37996) moves the actor and its controller directly to keep the
  reference on the ragdoll's root; outside a ragdoll, 37996 only stores root motion in the process for
  `ApplyMovement`. *Read (IDA, 1.7.104, 2026-11-21, `physics.md`, "A lying ragdoll's layer and group",
  `actor-movement.md`, and `ida_notes_1.7.104.tsv`).* Moving a ragdolling actor's reference outside 37996 shows the
  old skeleton pose at the new place. *Stated in a comment in `Code/hooks/Copy/Movement.cpp`, not said how.*
- **E2. On the ground the step moves an actor across, not up.** An upward step given to a standing controller left
  it on the ground, and one put in the air fell by its own gravity. *Measured 2026-11-03
  (`copy-jumps-smoothly-guest` before its fix: 180 ms on the ground while its owner rose, then a fall from 63 units
  in 250 ms).*
- **E3. A player and an NPC stand on different controllers, at different heights.** An NPC's capsule is a simulated
  rigid body (`bUseCharacterRB`, `Character` 37171), the player's and some races' a proxy. *Read 2026-11-05 (IDA,
  1.7.104).* On one floor a player's feet read 0.4 units over it, NPCs' 0.7 to 1.5 under. *Measured 2026-11-23
  (body readouts on the duo).* Out of view nothing fits its feet to the ground: 41447 and 41375 skip 43690. *Read
  2026-12-23 (executable, 1.7.104).*
- **E4. Furniture turns an actor's capsule collision off, and its step with it.** `AIProcess::SetSitSleepState`
  39912 calls 40063 (filter bit 0x8000); at a sit state other than 0 `Move` steps nothing and places the capsule,
  and at 0 it clears the bit before its step (37006). *Read 2026-11-05 (IDA, 1.7.104). Measured the same day: a
  colliding capsule in furniture was pushed out step after step (824 and 134 frames turned back in two rounds,
  against 1 and 0 with collision off).*
  `AIProcess::EnterFurnitureCollision` 40063 also detaches every animation graph from the physics world
  (`IAnimationGraphManagerHolder::SetWorld` 38087 with null), keyframes the actor's 3D (36925), puts its bodies on
  layer 33 in the capsule's collision group (36929), and adds them to the cell's physics world (36922). Because
  `bhkCollisionFilter::CompareFilterInfo` 78553 lets the crosshair's sphere cast (layer 44, from
  `PlayerCharacter::PickCrosshairReference` 40620) pass through a layer-30 capsule with filter bit `0x8000`, a seated
  actor is picked by the crosshair only through those layer-33 bodies; leaving a graph attached to the physics world
  causes `BShkbAnimationGraph::UpdateRagdollPrePhysics` 63562 to drive the bodies dynamic (58291, 58292). *Read and
  measured (IDA, 1.7.104, 2026-11-08 and 2026-11-09, `dialogue.md`, "The crosshair on a seated actor", and journal
  `agent-guest-dialogue.tsv`).*
- **E5. An NPC its game's player does not see moves on the navmesh with its capsule's collision off** (`Move`'s
  first branch, `0x1406AB870`). *Read 2026-11-02 (IDA).* The controller's `kFarAway` flag is set by 37992 when the
  actor's 3D is none or not visible. *Measured in a game with no session (`physics.md`: the player turned away from
  Lydia; date not recorded).* The distances (`fVisibleNavmeshMoveDist` 4096, `fNotVisibleNavmeshMoveDist` 2048) are
  stated in `actor-movement.md`, not said how.
- **E6. An actor below high process moves along its path with no animation** (the Virtual Path Follower, 92556:
  speed by time, a position write), in steps of a few hundred ms; only high actors are in the animation job
  (41466). *Read 2026-11-05 (IDA, 1.7.104). Measured the same day: Riverwood's `13491` stepped 36 times while the
  party was indoors.*
- **E7. Each game works out for itself whether an actor it shows swims,** from how deep that actor stands in water,
  in `Actor::Update` 37348: the controller's swim flag, the swim state, the sheathe, the splash. *Read (the audit of
  37348 in `actor-ai-and-copies.md`, 2026-10-12).*
- **E8. Skyrim itself places NPCs at once around a load:** 37313 (followers through a door 37648, followers 37434,
  package locations 37472, sandbox 29002, fast travel 40445) and 37618 (an actor placed for its package). *Read
  (IDA, noted 2026-11-25); not measured: in the arrivals watched no host NPC moved so.*
- **E9. On a slope Skyrim lowers a standing body until its feet reach the ground.** `applyFootIKErrorFeedback` 43690
  does it after physics, up to 32 units from the controller, part of the way each frame. It skips an actor whose 3D is
  hidden, so a player in first person stands higher there than anyone on show. *Read 2026-12-22 (IDA, 1.7.104).
  Measured the same day on the bank in Riverwood: 20 to 22 units, 16% of the way in a frame at 60 fps.*

Not listed: where the movement job falls in the frame (the order within a frame is inferred, not read), what a
culled actor's skeleton shows (animation's E8), what a standing capsule does to the objects beside it (physics' E2
and E6), and where Skyrim keeps the walkable slope and step height (`terrain.md`: not found).
