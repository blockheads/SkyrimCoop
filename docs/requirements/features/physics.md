# Physics

What Havok simulates that players see or touch: loose objects, and the ragdolls of knocked-down and dead actors.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Where each loose object lies,** and how it faces, once nothing moves it; whatever moved it (a player, an NPC, a
  spell, a trap, a script, its own fall), as the host's game has it; also an object no player has touched.
- **How a body lies,** dead or knocked down, bone by bone.
- **One player holds an object at a time** ([own game first](../general/own-game-first.md) R4): while a player
  carries or drags it, nobody else can grab it or push it; let go, it is anyone's again. An object only pushed or
  knocked is reserved for nobody: it goes as whoever touched it last sent it.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. In motion, everything is seen moving on every game** whose player could see it: an object knocked
  or carried, a body falling, dragged or getting up, bone by bone. Never past where it ends and never back.
  If the writer leaves or goes silent for more than two seconds, the host sets the body down at the last
  confirmed pose. A player whose game stalled can see it move back to that pose on recovery. Landing ends a
  drag of a returning player. The old life stays unavailable until the player stands in a new life.
- **R2. An item a player holds can still be picked up.** **New.** Another player who presses Activate on an item a
  player is carrying takes it into its own inventory, as from the ground, and the carrier's hands are empty. Only
  grabbing and pushing it are held off while it is moved. The pickup ends the carry on every game: the item is
  the taker's, and no game shows it in the carrier's hands or in the world after it. A grab that is held off is not
  a pickup: a player who holds Activate to grab what another carries takes nothing when it lets go.

## Checks

- R1 has cases in `GameTests "[physics]"` for movement, handoff, rest, unloaded models, late arrivals,
  death and get-up. `HostAuthorityTests "[Physics]"` covers pickup exclusion, expired subjects and a drag
  crossing a dead player's landing. `UnitTests "[physics]"` checks ordering, quiet time, script types and playback.
- R2 has game cases in `pickup_flows.cpp`, `stack_pickup_flows.cpp` and `body_motion_flows.cpp` for taking
  a carried item, refusal of a second grab, and pickup after release.
- The loaded `native-physics` scenario follows a tankard from a guest's keyboard grab through release to the
  host's reliable rest. Compare both native poses, orientations and speeds again after one second.
- On Steam 1.7.104, measure time between frames in a crypt with 20–40 settled bodies. Check one full read
  per second per sleeping corpse and an immediate read on wake or grab. Drag a dead player through return
  and take an item afterward. Check traps before and after a host load, including a guest arriving later.

Earlier live scenarios remain porting references. These include `ragdoll-lies-as-host`, `frozen-npc-corpse-rests-as-host`,
`host-sets-down-item`, `guest-bump-moves-host`, `guest-swing-moves-host`, `knockdown-front-and-back`,
`revived-guest-gets-up`, `guest-throw-lands-where-thrown`, `guest-drags-host-corpse`, `fus-ro-dah-host-hits-guest`
and `host-cannot-take-guest-hold`.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
All from `docs/re/systems/physics.md`.

- **E1. Havok sleeps and wakes an island, never one body.** An island sleeps once every body in it passes the
  stillness test (`integrateIslands` 61809, `CanDeactivateFinal` 62264); `hkpEntity::deactivate` 60850 acts on the
  body's whole island; a body coming down on a sleeping pile wakes all of it when the pair is made, before the first
  contact (`addAgent` 62193, `mergeIslands` 61508). *Read 2026-11-16 and 2026-11-22.*
  A body held still in a player's hand also passes the stillness test and sleeps while its mouse springs hold it up,
  until `PlayerCharacter::DestroyMouseSprings` 40557 activates it (`hkpEntity::Activate` 60849) on release. *Read
  (IDA, 1.7.104, 2026-11-16, `physics.md`, "When an island sleeps"). Measured in a game with no session: a wheel held
  still in the hand slept in about 0.5 s (6 counts), then woke and fell on release (26 and 28 units in two rounds).*
- **E2. Awake is not moving.** Skyrim wakes resting objects it never moves: an animated actor's keyframed bones
  activate their island each update (78910, `DriveToPoseByVelocity` 78100, `Activate` 60849), and a standing
  character's proxy activates every loose body it touches each step (62648). *Measured 2026-11-13 in a game with no
  session (the Sleeping Giant's bar bottles, 15 to 18 wakes a minute); each step of the call stack then read.*
- **E3. Every way a player moves a body skips a keyframed one:** walking into it (79133), a swing (38628 scales its
  impulse by `getMass` 60959, 0 for a keyframed motion), a shout (43802), an explosion (43850), a grab
  (`CreateMouseSprings` 40555 refuses motion types 4 and 5). A held Activate whose grab was refused activates on
  release: a pickup (42420). *Read 2026-11-13.*
- **E4. A blast's push is random.** `Explosion::ApplyImpulseToBody` 43854 adds an angular impulse from three
  `GetRandomNumber` calls; a shout's cone (43802) adds a random one too. *Read 2026-11-13.*
- **E5. Placing a body drops its contacts.** `hkpRigidBody::setPositionAndRotation` 60898 redoes the body's
  collision agents and activates it (60918), nothing swept; a body turned from keyframed to dynamic (60908, 61518)
  holds no contact points until a collide step runs. *Read 2026-11-15. Measured (the duo's `push_mixed` trial): a
  wheel put to rest that way, then walked into, rose 30 units in 10 of 13 pushes; vanilla's rose 1 to 3.*
  Updating a body's collision filter (`bhkWorldObject::UpdateCollisionFilter` 77794, `bhkWorld` 77925,
  `hkpWorld::updateCollisionFilterOnEntity` 61321) keeps each agent whose pair still collides at the same collision
  quality, its contact points too; it removes the agent of a pair the filter now refuses, and a pair newly allowed or
  whose quality changed gets a new agent with no contact points until a collide step runs. *Read (IDA, 1.7.104,
  2026-11-15 and 2026-12-11, `physics.md`, "The collision filter", "A rest needs its contacts").*
- **E6. Every character whose controller steps pushes.** `ScaleObjectImpulse` 78304 has no test for the player, and
  the proxy (62648) pushes a loose body that overlaps its capsule out every step, with no motion needed. *Read
  2026-11-15 and 2026-11-22; the creep measured 2026-11-22 (0.3 units/s, 229 activations in 4 s).*
- **E7. A lying ragdoll is on layer 32, in its actor's own group** (`KnockExplosion` 39895, `KillImpl` 37896; back
  to 8 by 39897 and 37613). Layer 32 meets clutter, weapons, props and other lying ragdolls, and no character's
  capsule (Skyrim.esm's `COLL` records). *Read in IDA and in Skyrim.esm 2026-11-21.*
  What a dead actor's hands still hold is also on layer 32 in that same group; `bhkCollisionFilter::CompareFilterInfo`
  78553 keeps same-group bodies apart, while in different groups layer 32 meets layer 32 and the ragdoll's bones
  collide with the held weapon. *Read (IDA, 1.7.104, 2026-11-15 and 2026-11-27, `physics.md`, "The collision filter",
  "Dragging a corpse"). Measured 2026-11-27 (`ragdoll_contacts`: 2 to 11 bone-to-axe pairs when in different groups,
  none in the same group).*
- **E8. Getting up is simulated.** Through knock states 5 and 6 the ragdoll's bodies stay dynamic:
  `hkbRagdollDriver::driveToPose` 58291 drives them toward the clip's pose, and gravity and contacts still move
  them. *Read 2026-11-11. Measured (`knockdown-lies-as-host`, 11 duo runs): two games' get-ups of one actor took
  different courses in 4 runs, its heading, knock state times and clip the same in all.*
  `AIProcess::KnockExplosion` 39895 runs via the task queue when called off the main thread, so knock state can still
  read 0 right after the call. `BeginGetUp` 40150 sets the graph's `iGetUpType` to 1 or 2, plays `kActionGetUp`
  (default object 108) and sets knock state 5, which the knock update (39896) turns into 6; only the graph's
  `GetUpEnd` event (`GetUpEndHandler` 42880, requiring `iGetUpType` 1 or 2) queues `AIProcess::EndKnockState` 39897
  (36918) to return knock state to 0, otherwise the actor stays at 6. `CHANGE_REFR_HAVOK_MOVE` (0x4) is marked when a
  body activates (25857: a woken island, an added entity, a set motion type; an actor's only while it is in its
  ragdoll state) and by `AIProcess::KnockParalyze` 39894 and `Actor::PotentiallyFixRagdollState` 37359 themselves; a
  body that goes on moving marks nothing. *39895 checked in IDA 2026-10-26, 40150/42880/39897 read in IDA 2026-11-18
  (`physics.md`, "Knockdown"); the mark read (IDA, 1.7.104, 2026-12-11, `physics.md`, "When a havok move is
  recorded").* Neither a revived player's next ragdoll nor a lying living actor's get-up necessarily marks it again.
  *Stated in comments in `Code/sync/physics/PhysicsBodies.cpp`, not said how; which of the marking paths either
  passes was not read.*
- **E9. A script's motion type is set in the game that runs the script** (`ObjectReference.SetMotionType` 56232,
  its functor 56332, `NiAVObject::SetMotionType` 77866, then the havok change a save keeps). *Read and measured
  2026-11-24 (a tripwire's rope keyframed in the game that ran the script, dynamic in the other).*
  The detailed Havok record stores a keyframed bit per body. The reader can restore motion 4 without a script call.
  *Read 2026-12-12, Steam 1.7.104, 19537/19538, [script motion and saved bodies](../../re/systems/physics.md).*
- **E10. A ragdoll driver's graph holder is not always an actor.** `BShkbAnimationGraph`'s constructor (63555) stores
  its holder at `+0x210`: the actor from 37979, the reference from `TESObjectREFR::ConstructAnimationGraph` 20108 and
  40753, and null from `SimpleAnimationGraphManagerHolder` 32973 and `WeaponAnimationGraphManagerHolder` 32989. The
  graph's ragdoll step (63562), which calls `hkbRagdollDriver::driveToPose` 58291 and `hkbRagdollDriver::sub_58292`
  58292, tests the physics world and the ragdoll track's weight, never the holder. *Read (IDA, 1.7.104, 2026-12-11,
  `physics.md`, "A graph whose holder is not an actor").* A loaded Long Bow's graph reached the driver. *Stated in a
  comment in `Code/hooks/Havok/CopyRagdollPhysics.cpp` (a crash, 2026-10-28), not said how.*
- **E11. A dead ragdoll's joints stay powered and target that game's animation pose.** While a graph's powered ragdoll
  track (track 6) is on, `hkbRagdollDriver::driveToPose` 58291 calls `hkaRagdollInstance_SetMotorTargetsFromPose`
  64095 (after 58302) to set each joint motor's target angle or rotation from that game's own pose. A dead player's
  ragdoll keeps track 6 at 1.0 even at rest, and a ragdoll placed at another pose and left awake for one physics step
  settled 1 to 7 units and 3 to 25 degrees off it. *Read (IDA, 1.7.104, 2026-12-04, `physics.md`, "A dead ragdoll's
  powered joints"). Measured 2026-12-04 (`kill-moves-by-weapon`, `guest-drags-dead-host`); that the motors' pull
  caused the drift is inferred there, not measured.*
- **E12. A body's 3D node does not always follow its Havok body, and re-writing a followed node drops contacts.**
  `bhkNiCollisionObject::UpdateWorldData` 78378 (from `NiAVObject::Update`) syncs one way by motion type: keyframed
  and fixed bodies (78180, motion 4 or 5) run node-to-body (78178) and never move their 3D node, while dynamic bodies
  run body-to-node (vfunc 0x2B, 78382) only while the node is updated. Even for dynamic bodies, Skyrim sometimes skips
  the body-to-node write and leaves the 3D and reference where they were through rest, with no fixed distance
  threshold; running vfunc 0x2B again on a body whose node already followed drops its contacts. *Read (IDA, 2026-10-24
  and 1.7.104, 2026-11-15, `physics.md`, "The engine's own wake and rest events"). Measured 2026-10-24 and 2026-10-25
  (left behind at 400 and 1550 units, followed at 780 to 2700) and 2026-11-01 (a dropped bucket sank 21 units deeper
  into a head, `physics.md`, "A flying body's node is sometimes left behind").*
- **E13. A ragdoll removed mid-frame is added back by that frame's physics step.** During animation update (63587), any
  graph whose ragdoll's first body is in a world (63564) is listed on `GraphPhysicsStepListener` (63761); at
  `bhkWorld::Step`, `BShkbAnimationGraph::UpdateRagdollPrePhysics` 63562 re-adds every ragdoll body not in the world
  (`hkpWorld_AddEntity` 61304) and runs `hkbRagdollDriver::driveToPose` 58291, and `UpdateRagdollPostPhysics` 63563
  (`hkbRagdollDriver::postPhysics` 58293) drives the skeleton from those bodies (58311) before clearing the list.
  Vanilla removes ragdolls through the task pool (`TaskQueueInterface::QueueRemoveFromWorld` 36924 via
  `RemoveRagdollHandler` 42877, or `AIProcess::EndKnockState` 39897, which returns at once when knock state is 0).
  *Read and measured (IDA, 1.7.104, 2026-11-22, `physics.md`, "A revived player's ragdoll stays in the world"; direct
  removal via 63622 in the window was undone by one 63562 pass, leaving the skeleton on the ragdoll after travel,
  while removal outside the window stayed out).*
- **E14. Each game decides when a knocked-down actor starts getting up.** In lying knock states (1 and 3),
  `AIProcess::UpdateKnockState` 39896 counts the down timer (`middleProcess+0x2B0`) down and, for an actor not dead or
  essential-down (`IsDead` 37483), starts getting up (`BeginGetUp` 40150, setting knock state 5 and then 6) once the
  ragdoll passes the stillness test (37689: root and torso squared speeds under 0.025) or the timer expires. Only the
  graph's `GetUpEnd` event (`GetUpEndHandler` 42880, `AIProcess::EndKnockState` 39897) returns knock state to 0. *Read
  (IDA, 2026-10-25 and 1.7.104, 2026-11-18, `physics.md`, "Knockdown").*
- **E15. A dynamic body poses its bone, in the world or out of it.** `bhkBlendCollisionObject::UpdateBoneFromBody`
  78910 blends the bone's world transform between its animation and its body by the blend strength (`+0x28`: 0 for
  a dynamic motion type, 1 otherwise, set by `SetMotionType` 78912), with no test that the body is in a world;
  `hkbRagdollDriver::driveToPose` 58291 sets a body's motion straight on Havok (60908), not through 78912. The one
  engine end of a living actor's ragdoll read (`AIProcess::EndKnockState` 39897) removes the bodies, then keyframes
  the 3D. *Read (IDA, 1.7.104, 2026-11-28, `kill-moves.md`, "A victim half cut short"). Measured there on the duo:
  an actor whose bodies left the world still dynamic kept its skeleton where they were, while its reference
  walked on.*

Not listed: the grab and the corpse drag themselves (40552, 40555: a dead actor only, by the bone under the
crosshair), the let go (40557) and the fall's push at death (37896). Those are Skyrim's own behaviour, the base.
