# Physics bodies (Havok 2010)

What physics sync (`docs/design/physics-sync.md`) reads and drives, checked in IDA on 1.6.1170. Structs:
`Code/engine/Havok/bhkCollision.h`.

## From a reference to its bodies

```
TESObjectREFR -> its 3D (NiNode) -> each node's collisionObject (NiAVObject+0x40, bhkNiCollisionObject)
  -> body (+0x20, bhkWorldObject: a bhkRigidBody or bhkRigidBodyT) -> referencedObject (+0x10, hkpRigidBody)
hkpRigidBody -> world (+0x10, ahkpWorld) -> userData (+0x430, bhkWorld) -> worldLock (+0xC598, BSReadWriteLock)
```

A body's index (`BodyKey::Index`) is its place in a breadth-first walk of the 3D (`RigidBodiesOf`): the same .nif on
every game gives the same order.

## hkpRigidBody

| Offset | Field | Source |
|---|---|---|
| 0x130 | `simulationIsland` (hkpEntity) | CommonLib-NG; `hkpEntity::Activate` (60849) reads it |
| island+0x32 | bits 0-1 `isInActiveIslandsArray`, bits 2-3 `activeMark`: awake when `activeMark` is set | `hkpEntity::Activate`: `(byte[island+0x32] >> 2) & 3` |
| 0x150 | `motion` (hkpMaxSizeMotion) | CommonLib-NG |
| 0x160 | motion type (`hkpMotion::type`, +0x10): 1-3, 6 dynamic, 4 keyframed, 5 fixed, 7 character | `hkpEntity::Activate` skips 5 |
| 0x170 | `motionState.transform`: rotation columns, translation at 0x1A0 (Havok units) | CommonLib-NG |
| 0x1B0 | `sweptTransform`: centre of mass 0/1, rotation 0/1 (0x1D0, 0x1E0: x, y, z, w), local centre of mass (0x1F0) | `applyHardKeyFrame` reads 0x1C0 and 0x1F0 |
| 0x230, 0x240 | linear and angular velocity (motion +0xE0, +0xF0) | CommonLib-NG |

Havok units are the game's times 0.0142875 (`cHavokToGame`); angular velocity is rad/s in both.

## Calls

| Id | Name | Signature on 1.6.1170 | Notes |
|---|---|---|---|
| 62478 | `hkpKeyFrameUtility::applyHardKeyFrame` | `(const hkVector4* pos, const hkQuaternion* rot, float invDt, hkpRigidBody*)` | Velocities that reach the pose by the next step: linear from the target centre of mass (pos + rot·local COM) minus the current, angular from the rotation difference; activates the body. Takes no lock. Not used: see "A played body is placed" |
| 78077 | `bhkRigidBody::SetMotionType` | `bool(bhkRigidBody*, uint32 type)` | **Two arguments on AE** (Precision's SE typedef has four): calls `hkpRigidBody::setMotionType(body, type, activate 1, full check 0, -2)` (60908) under `HavokWorldEnterWrite`. Refuses keyframed/fixed to dynamic for a body without mass |
| 78082 | `bhkRigidBody::SetPositionAndRotation` (vfunc 0x37) | `(bhkRigidBody*, const hkVector4*, const hkQuaternion*)` | The Havok body's pose: `hkpRigidBody::setPositionAndRotation` (60898) under the world's write lock. `bhkRigidBodyT`'s override (78612) first applies its local offset (+0x40 rotation, +0x50 translation) to a node pose; we pass the Havok body's own pose, so the base call |
| 78089, 78090 | `bhkRigidBody::SetLinearVelocity`, `SetAngularVelocity` | `(bhkRigidBody*, const hkVector4*)` | CommonLib-NG |
| 77866 | `NiAVObject::SetMotionType` | `bool(NiAVObject*, type, recurse, force, allowActivate)` | every body under a node (`HoldBodies`) |
| 77928 | `bhkWorld::HavokWorldEnterWrite` | `(bhkWorld*)` | `LockForWrite(worldLock)` when `bUseWorldLock:HAVOK` is set |
| 61359, 61360 | `hkpWorld::add/removeIslandActivationListener` | | the array at `hkpWorld+0x1F8`; not used yet |
| 61366, 61367 | `hkpWorld::add/removeWorldPostSimulationListener` | | `+0x208`; not used yet |

## A loose item a world script keyframes and places

A world script can keyframe a loose item and move its reference: `WeaponRackMidACTIVATOR` keyframes the weapon
(SetMotionType 4) and puts it on the rack (MoveToNode). No dynamic part is left to read, so no track carries it, and
the reference is not a world row (`WorldRefs::Physical` excludes item bases). The host's `NotifyBodySetting` for
motion 4 carries the reference's place (`HostBodies::Settings`, the pure `PlaceToSend`): read once a second, sent only
when it changed, never for a body a player's track already carries. The script's MoveToNode queues a MoveToFunctor
(56202, run by 56101) whose `MoveTo_Impl` (56626) disables and enables the reference: a new 3D, nearly always still
keyframed, right after the SetMotionType. It can come later than the move: WarehouseTraps' soul gems (`MagicTrap`
keyframes each, then moves it into its holder) were read without one, and those the host then gave up lay where they
had fallen on the guest (four of six traced, 2026-12-23). So the host remembers a motion 4 setting while the item has
no 3D that can be read and withdraws it from the guests, as a player may have taken the item. What the new 3D is
decides the rest (`AfterNew3D`): keyframed, the host sends the setting again with the new place. Dynamic (motion 3:
one gem in 2 of 8 traced arrivals, E607F and E6075, 2026-12-23; why is not read), the script no longer holds it: the
host tells the guests so (motion 1) and sends its place, as a rest or while it falls as a live track, since theirs would stay keyframed where they fell
and take no rest. Both messages are reliable and in order, and a guest applies a setting before it reads its bodies,
so its own is free when the rest is played. One without a 3D then, or still keyframed, keeps the rest until it is free
(GameTests "An item a script moved rests where the host has it, also when its new 3D is free"). Nothing carries such a
gem: it stays 128 above the trap's marker because it sleeps, on both games. The reference's move mark cannot do that,
as it lasts one frame and the 3D may not be there yet. Each game puts its keyframed item there (`PlaceHere`,
`Simulation::PlaceKeyframed`, within its own cell), and the body follows its node (78378 below). A new setting or the
item leaving the world (taken) ends it. Found in two-players-race-for-horse 20261220-113051: the host's sword and bow
hung on the rack, the guest's lay 110 units below.

A keyframe moves no part: `NiAVObject::SetMotionType` (77866) visits each collision object (77883) and only sets its
body's motion (`NiAVObject__SetMotionType_BodyVisitor`, bhkWorldObject vfunc +0x170). A part that fell while dynamic
wrote its node where it fell, and keyframed it stays there, following that node. So the setting also carries each
collision part's node place within its parent (`PartPlace`, in collision order), and a game whose parts are elsewhere
puts each node at the host's and resets the bodies to them (`BSFadeNode::UpdateCollisionObject` 78383); parts of
another model (a different count) are left alone. Found in two-players-race-for-horse 20261220-140939 (and 12-17
135830, 12-19 174420): beehive F50EE's bottom (`HiveBottom_c01`) loaded dynamic and fell on both games; the host's
script keyframed the hive and its bottom came back to the hive (216), but the guest's stayed on the ground (-134),
keyframed and asleep, with no other setting sent. What put the host's bottom back is not yet read.

## A loose item that falls over ground still loading (read and measured on 1.7.104, 2026-12-23)

19826 (`TESObjectREFR__UpdateFromCollisionNode`) moves a reference after its falling body. It looks up the cell under
the new place (13717, called at `0x1402f484c`). With none in memory it gives up on the fall:

```text
reference   back to the position it had before this call (its angle still follows the body)
node local  the same position
body        SetMotionType 4 (collision vfunc +0x170), left where it was, and drawn there
```

Seen on Whiterun's goblet D27B0 (6, -2 on the grid): each game's goblet tumbled 64 units on the first load of the market
and stayed keyframed on the floor, its reference on the shelf. It crossed into column 7, whose cells were not in memory
for as long as the players stood in the market (13641 returned none for 16 s). Where it lands differs from load to load.
A save carries the reference, so a guest who joins has it on the shelf. No body track can carry a keyframed body, so
nothing repaired it.

`Simulation::FollowNode` remembers the item, its motion type and the cell it fell into, also through the end of the old
world after a load: the item fell while the new one loaded. Each game puts it back where 19826 left its reference, also
one the party had moved, at its plugin's angle (`GetStartingAngle`), and leaves it keyframed. Once that cell is loaded it
gets its motion type back (`NextStep`). The host announces both like a script's SetMotionType, so guests and later
joiners follow it. A guest whose ground is loaded first waits for the host's.

19826 skips that lookup while an interior is current (`TES+0xC0`, checked at `0x1402f47fc`). An interior's item that moves
while none is current would be looked up on the outdoor grid and keyframed too. No worldspace names its ground, so
`NextStep` asks for the item's own cell instead. Read in the disassembly, never seen in a game.

## A loose item settles as its cell loads, on each game by itself (measured on 1.7.104, 2026-12-23)

Items placed a little above their shelf or on an edge fall as the cell loads, before the player has the controls. 19826
moves each reference once, with CHANGE_REFR_MOVE and CHANGE_REFR_HAVOK_MOVE, and the body is asleep by then.

```text
QASmoke's ladle 32AFE    coc: x 2558.9 to 2558.6. The save loaded, or the cell again: to 2559.0, later 2559.2.
Morvunskar's EC4B8       starts at z 352.4 on both games. The host's ends at 345.8, the guest's at 348.5.
Morvunskar's EC4B9       starts at z 353.1 on both games. The host's ends at 341.0, the guest's at 349.8.
```

The books are leveled: each game's own pick falls, a different book (`form-state.md`, 20232). A load moves the ladle
again from where the last one left it. Two ways the guest never asked the host where such an item lies:

- During a load nothing listens to the marks (`Simulation::Active`).
- The host's pick rebuilds a book's 3D in the frame after its fall, so the mark came with nothing to read. The new 3D
  sleeps where the reference is and marks nothing.

`Simulation` keeps both (`Unread`) and reads each as changed once it can. An id goes when its item is gone or its 3D has
no loose body, and all go as a load starts. The guest asks once, and the host answers once it can read its own
(`HostBodies::AnswerLate`). An item that fell only on the host is not covered: nothing on the guest asks.

## A keyframed body and its node

A body and its node sync one way, by motion type (`bhkNiCollisionObject::UpdateWorldData` 78378, run by
`NiAVObject::Update` when the collision object has `kSyncOnUpdate` 0x80; checked in IDA 2026-10-24):

```
collision flags at +0x18: 0x1 active, 0x4 notify, 0x8 set local, 0x20 use velocity (from the update's 0x2000),
                          0x40 reset, 0x80 sync on update; clutter (the ladles) has 0xAD
keyframed or fixed (78180: motion type 4 or 5)  -> node to body (78178): with use velocity, keyframed toward the node
                                                    (78100), else put there (SetPositionAndRotation, vfunc 0x37)
otherwise (dynamic)                             -> body to node: vfunc 0x2B (bhkCollisionObject 0x140E972C0) reads
                                                    the body's pose, then 78382 writes the node's world (and local,
                                                    with set local) and, with notify, calls the moved-reference
                                                    handler (0x1402EDDD0, which moves the reference)
```

So a keyframed body moved by `applyHardKeyFrame` never moves its node: the guest's ladle body followed the host's
while its 3D and reference stayed at the last rest until the next rest's move row (found 2026-10-24 by sampling
`world_state`'s `collision` against `position_3d` and `pose`). `GuestEngine::DriveBody` therefore calls vfunc 0x2B
itself after each drive (`FollowBody`), then `NiAVObject::Update` (70251, flags 0) for the node's children and
bounds; that update puts the keyframed body where it already is, which keeps the keyframe's velocities. HIGGS does the
reverse (`UpdateKeyframedNode`: the node set, then updated with 0x2000, the body keyframed toward it), and refreshes
the shadow scene node's list, since a keyframed node is not "dynamic"; not done here yet.

## A played body is placed, not keyframed over the frame

`applyHardKeyFrame` with `invDt` as one over the frame's time gives the velocity that reaches the pose in that time,
but Havok then moves the body by its own step (16 ms, sometimes two in a frame). Under Wine a frame can take 1 ms and
the next 24 ms: after the short one the velocity is many times too high and the body overshoots by 10-12 units, and
the next frame pulls it back (measured 2026-10-25 with the harness's `body_trace`: the guest's 3D one frame off by
11 units and back, two or three times per knocked ladle). Both games' followers (`GuestEngine::DriveBody`,
`HostEngine::DriveBody` for a guest's held body) therefore put the body at the pose each frame (`PlaceBody`:
SetPositionAndRotation 78082, then the pose's velocities, so it still pushes what it touches), and its node there.

## A flying body's node is sometimes left behind

On the host, a knocked body sometimes flies while its 3D and its reference stay where they were, through its rest:
the engine's body to node write (78382, from the collision object's `UpdateWorldData`, 78179 and 78378, flags
`0xAD`) does not run for it. First seen 2026-10-24 with the player about 3000 units away (300 away it followed), and
taken for a distance cut; measured 2026-10-25 it is none. A probe (the client's fireball knocks the host's ladles,
the host's own write off, the host's player placed at a distance) found the 3D left behind at 400 units in two runs
and followed at every distance from 780 to 2700; in a third run of the same knocks it followed at 400 and was left at
1550. No INI setting names a havok or physics distance. The cause is untraced; the island activation (25849, 25857)
moves the 3D under the cell's `DynamicNode` either directly or through the task queue, which is where to look next.

`PhysicsBodies` (host) therefore writes an awake reference body's node from its body (`FollowBody`, the engine's own
dynamic write), wherever the players are, but only when the node is off its body (more than 1 unit or 0.01 rad;
followed, the node's world sits on the body to 0.1 unit and its rotation matrix, read as is, is the body's
quaternion). Writing a followed body's node again re-places the body, which loses its contacts: a dropped bucket
went 21 units deeper into a head than in a game without a session (2026-11-01, `docs/design/physics-sync.md`,
"Matches a game without co-op"). That holds with the node's `NiAVObject::Update` and the collision object's
`kNotify` both left out: the write (vfunc 0x2B) itself does it.

### A sleep and wake can leave it off the DynamicNode (1.7.104, 2026-12-06)

- Read: an island's sleep callback (25850) takes each body's 3D out of its cell's DynamicNode
  (`TESObjectCELL::GetDynamicNode` 19339: the cell 3D's child 4) and hands it to 19413, which attaches it elsewhere in
  the cell (read at the call only). The wake callback (25849, 25857) puts it back.
- Measured (`guest_pile_release_falls`): the host's copy of a let go wheel read asleep for one frame and woke into its
  fall. From that frame its node was not updated, up to 26 units over its body for 0.8 s.
- Inferred: only the DynamicNode's subtree is updated each frame, and that wake reached no activation listener. Why it
  did not is not read.

### Steering aims the centre of mass (read on 1.7.104, 2026-12-07)

```text
applyHardKeyFrame 62478:  linear = (target + R * local centre (+0x1F0) - centre (+0x1C0)) / dt
bhkWorld::Step 77851:     after the frame's substeps, every active keyframed body is activated and its velocities
                          zeroed, but on layers 8, 32 and 33: a velocity lasts one frame's step
bhkRigidBodyT 78612:      node pose -> local rotation (+0x40), local translation (+0x50, Havok units) -> body pose
```

- Havok moves a body's centre of mass and turns the body about it. A steer that aims the origin also moves a turning
  body by w x (origin - centre).
- A `bhkRigidBodyT`'s node and body differ by that local offset. Map the node through it before comparing the two.

## Still in an awake island (measured, 2026-11-24)

WarehouseTraps' falling rocks land in one island with the log trap's ropes (15 to 28 bodies), which never stop
moving, so Havok never sleeps it. A body trace of rock 79979 on the host: still from 6.7 s (its own stillness count
36 by 8.6 s, island active), nudged at 8.9 s, then its body slid 17 units while its 3D stayed at the old rest. The
host had sent that rest by the rock's own stillness and stopped watching it; the nudge came with no wake (its island
was awake all along), so no frames, no new rest, and no node repair: the guest placed the old rest, the host's own 3D
stood there too, and its physics lay elsewhere (33 units in another run). `PhysicsBodies` now keeps a reference that
rested in an awake island watched (its rest sent once), until its island sleeps: a nudge sends frames and a new rest,
and its node is repaired (GameTests "A bucket at rest in an island kept awake is nudged again").

**A player standing against one of the rocks keeps the island awake, and that is Skyrim's own** (measured 2026-12-23,
`warehouse-rocks-hurt-host`, activation stacks on both games). The fallen rocks and the tripped tripwire's rope share an
island. Left alone it sleeps 7.5 to 11 s after the trap (3 of 3). With the host's player put 52 units from rock 7997E it
was awake 95 % of 20 s in both rounds, though nothing moved, and slept within two frames of the player leaving. The
caller is the player's own move: `Actor::Move` 37507, `CharacterStep` 78275, `StepProxy` 79149,
`hkpCharacterProxy::updateRigidBodyInteractions` 62648, `hkpEntity::Activate` 60849. The guest's copies are awake because
they play the host's. A scenario that compares bodies at rest has its players stand clear of them first.

## A script's motion type (read and measured, 2026-11-24)

`ObjectReference.SetMotionType` (56232) queues a `SetMotionTypeFunctor` after render; its run (56332) calls
`NiAVObject::SetMotionType` (77866: recursive, not forced, so a fixed peg stays fixed) on the reference's 3D, then
`AddChange(4)`, the havok change a save keeps. It runs where the script runs: the host. `Tripwire` and `PhysicsTrap`
keyframe their bodies in `OnCellAttach`; on a guest they stayed their model's dynamic (traced: the tripwire's rope
motion 3 on the guest against 4 on the host, the hanging rocks the same), so the guest's player pushed a tripwire's
rope and took it, and anything waking a hanging rock there would have dropped it. A hook on 56332 remembers each
reference's scripted type (`ScriptMotion`); the host's rows carry it (`kMotion`, read with the reference its havok
change marks; live once for each script call, always with a cell's state: a falling rock's row had gone out 57
times, re-applied each time), and a guest applies it as 56332 does, at once and at each cell load. Measured: the guest's tripwire,
rocks and mace keyframed before their traps fire; `warehouse_traps_hurt_both`'s end comparison went from 8 references
apart to 6, the rocks within a unit. Left: a tripped tripwire's rope keeps moving on both games (2 to 30 units/s past
15 s), not yet compared with a game without a session.

## A load forgets a script's motion type (read and measured, 2026-11-29)

After the host loaded a save from before WarehouseTraps' rocks fell (the MCP's `retry`), the host's rocks hung
keyframed again, the guest's were put back at the hanging spot but dynamic and fell anew ("this game moved the host's
79974 by itself"). Read and measured:

- **The save puts the rocks back itself** (measured; how, inferred). The save lists each rock (`0x2000004`:
  promoted, havok change). No script call followed the host's load (a log in 56332's hook showed none), yet the
  host's rocks hung keyframed at their place, and the guest's at theirs. Read: the location kind's reader
  (`BGSLoadFormBuffer__LoadRefLocationOfKind`, 523922) queues the havok change's blob (`BGSSaveLoadGame__StoreLoadedBlob`
  35587, `queuedSubBuffersMap` +0x208, kind 2) for the reference. Inferred, not read: that this blob, applied to
  the body later, is what brings back the place and the motion type (its consumer was not found).
- **What a load reverts** (read). `Thread::LoadGame_HookTarget` (35600) takes every form the save lists out of the
  running game's change map (`BGSSaveLoadChangesMap__GetFlags` 35504 / `__Remove` 35510), and `RevertFormsNotInSave`
  (35566) reverts what is left (`TESForm::Revert`, vfunc 0x90): that pass skips a form changed here with no
  change-map entry.
  `TESObjectREFR::Revert` (19532) leaves the position alone (it clears the moved-once bit, loaded data +0x28 bit 0x10).
- **The stale row was ours.** The host's cell state for the rejoining guest still carried `motion 79974 1`, the
  trap's dynamic type from before the load: `ScriptMotion` was cleared only in our `Load_Impl` (35728) and quickload
  (35769) hooks, and the party's and a join's loads (`BGSSaveLoadManager::Load`) call the real 35728 around them.
  The guest applied the row, and its rocks went dynamic.
- **Now every load forgets.** `PrepareForLoad` (35779) is called only by 35600, after the save's plugin list checks
  out: menu loads, quickload, Continue (35772, which bypasses 35728 too) and ours all pass it. Our hook there clears
  `ScriptMotion` and the deferred destruction rows (`ReferenceStates::ForgetDeferred`); the two per-path calls went.
  GameTests "After the host loads a save from before a trap fired"; scenario `guest-rocks-after-host-load`.

## A taken body keeps its own group's rule (read and measured, 2026-11-24)

Two bodies of one nonzero group never collide (78553): a rope's links, a chain's, a ragdoll's bones. Taking a body
wrote one shared moving group on it and `BodyGroups::Decide` made any two moving bodies collide, so a rope this game
took had its links collide with each other every step: a tripped tripwire's rope a guest took spun at 20 to 30 rad/s
past 30 s on both games (the host playing its frames), where a game without a session, or the host tripping it (the
moving group is written only once something is played), stills it in 5 s. First taken for a pile with two simulators.
Now each group a game moves gets its own moving group (`BodyGroups::MovingGroups`): the same group again is the
engine's to say, different ones collide as before. Measured: the guest-tripped rope still and asleep on both games 10 s
after the trip.

## Motion type and kSetLocal

Waking a body runs the engine's island activation listener (25857), which takes its reference's extra data lock
(19556) under the world's write lock; `ExtraDataList::RemoveExtraData` takes them the other way round (77803). A free
at a rest therefore never wakes the body: `hkpRigidBody::setMotionType` (60908) without activation, under the world
lock and 78077's spin lock (411545).

`bhkCollisionObject::SetMotionType` (78182, the collision object's vfunc 0x2E; checked 2026-10-24) calls
`bhkRigidBody::SetMotionType` (78077) and then sets the collision object's `kSetLocal` (0x8) for a dynamic motion
and clears it otherwise. `NiAVObject::SetMotionType` (77866) reaches it for every collision object under a node
(visitor 77883, callback at `0x14202C618`). 78077 alone leaves the flags. Without `kSetLocal`, the body to node write
(78382) sets only the node's world transform, and the node's next update puts it back from its local one: a body
keyframed by 77866 (`HoldBodies`) and freed by 78077 alone showed its 3D frozen at its start while its body flew
(found 2026-10-24 by `guest-cast-moves-host`'s readout: "3D 0 off its start and 124 from its body"; flags 0xA5
against clutter's 0xAD). So a body is freed through 78182 (`FreeBody`), and `FollowBody` sets `kSetLocal` for its own
write. 78077 also takes a global recursive spin lock (`0x14328DEF8` owner, `0x14328DEFC` count) around
`hkpRigidBody::setMotionType` (60908, activation 1).

A body freed at a rest is put to sleep (`hkpEntity::deactivate` 60850: its island's marks cleared, the world told),
else a pose Havok had deactivated mid-rock (a ladle) rolls off again when it wakes.

## A player's push

The character proxy gives a dynamic body it walks into an impulse each step. `bhkCharProxyController`'s
`hkpCharacterProxyListener::objectInteractionCallback` (79133, vfunc 5; checked 2026-10-24) forwards to the
controller's own (`0x140EA1600`), which scales the result's impulse (`hkpCharacterObjectInteractionResult`
+0x00, its point +0x10) by the body's layer (x2, x3 for layer 10 when light, x0.1 for layers 6 and 14) and zeroes it
for a body without mass or heavier than `0x14202C8B8`; the body is the event's +0x30. Havok applies the result after
the callback, so a hook after the original reads what the body gets (`PlayerHands`). The listener is 0x10 before its
`bhkCharacterController` (the player's: `MiddleProcess+0x250`). A keyframed or fixed body gets no interaction (it is
a wall to the proxy), so a guest frees its bodies at rest for its player. The host applies a guest's push with
`hkpEntity::activate` (60849) and the motion's `applyPointImpulse` (hkpMotion vfunc 0x14; `hkpBoxMotion` 61737:
linear velocity += impulse x inverse mass, angular from the point's lever arm), Havok units, under the world's
write lock. `contactPointAddedCallback` (79131) fires for every new contact, the floor included: not a push.

A copy is moved by SetPosition and pushes nothing (`guest-bump-moves-host`, measured 2026-10-24: its copy came within
14 units of the host's ladle).

## A swing's hit (read in IDA 2026-11-13)

A melee swing's hit frame (`HitFrameHandler::Handle` 42828 -> 38603) calls
`Actor::CalculateCurrentHitTargetForWeaponSwing` (38628, `0x1406CD850`). It shape-casts the swing
(`hkpAllCdPointCollector`); an actor it meets is returned as the target. A dynamic body that is not an actor gets a
knock in place (read in IDA):

```text
38628, the swing meets a body (collector's first hit; its reference may be none)
  impulse = swing direction x min(cap 0x1420A6668, weapon weight + 3) x 0x1420A6650
            scaled down by mass / 0x1420A6680 for a lighter body (hkpMotion::getMass 60959)
            x 0x1420A6698 for layers 8, 32, 33; x 0.0142875 to Havok units
  world write lock -> hkpEntity::Activate -> motion's applyPointImpulse (vfunc 0x14, call at +0x6BE)
                      (impulse, the hit's contact point)
  TESHitEvent for the reference (ScriptEventSourceHolder+0x5D8)
```

Where the swing reaches (read in IDA 2026-11-13): 38628 gets its start and look from `GetEyeVector` (Actor vfunc
0xC2, no camera offset). `Actor::GetEyeVector` (37479) looks along the heading only (z 0); `PlayerCharacter`'s
(40505) starts at the first-person camera node and looks along heading and pitch. `LinearCastFrom` (25931) sweeps the
shared collector's sphere (`GetAllCdPointCollector` 25925 -> 25930: radius `fHitCasterSizeSmall`, 12) from there for
the reach (`fObjectHitWeaponReach` 150; anim types 5-6 `fObjectHitTwoHandReach` 112; hand to hand
`fObjectHitH2HReach` 64; no weapon `iActivatePickLength`), ignoring the swinger's group (25932). The hits are sorted
nearest first (60336) and the swing takes the first: for an object flat on a floor or table that is often the surface
under it. The harness's `swing_cast`, `aim_swing` and `last_swing` read this same cast (below).

It runs only in the swinger's own game: the host's copy of a guest's swing hits nothing
(`guest-swing-moves-host`, measured 2026-11-13: the guest's bucket woke, the host's never did). So before the
fix the guest's own physics moved it alone, `GuestHands` asked the host's pose a second later and the bucket
snapped back. `PlayerHands` now replaces the `call [rax+0A0h]` at +0x6BE with a call to its own (which calls
the motion's) and wraps 38628 to know whose swing it is: the player's hits go to the host as pushes
(`BodyPushRequest`), applied alike there.

A hit on a body the host's frames move (keyframed on the guest: knocked, rolling, or woken) moves nothing in either
game: a keyframed motion's inverse mass is 0, so `getMass` (60959) reads 0 and 38628 scales the impulse to 0
(read in IDA; measured on the duo with `last_swing`: the swing met the ladle with the line-up's look, no hit recorded,
the ladle stayed at 0.0 units/s). The host kept a ladle awake (0.0-0.09 units/s) with the guest's copy beside it, so
the guest's stayed keyframed and unhittable: the copy's own step woke it each frame (fixed 2026-11-13, below, "Woken
still"). A body really moving on the host's frames is no longer keyframed on the guest, so the swing knocks it
(2026-11-13, `docs/design/physics-sync.md`, "One rule").

## Every hand skips a keyframed body (read in IDA 2026-11-13)

Each way a player moves a body ignores one keyframed (motion type 4), so a body played keyframed is out of reach:

- walking into it: the character proxy gives it no interaction (79133, "A player's push");
- a swing: 38628 scales the impulse by `getMass` (60959), 0 for a keyframed motion ("A swing's hit");
- a shout: `ConeProjectile::ProcessHits` (43802, our name) pushes a hit body only when `hkpMotion::IsDynamicType`
  (78109, our name, read: motion types 1-3 and 6) or its layer is 20, through `bhkRigidBody::SetLinearImpulse`
  (78091) and a random angular impulse;
- an explosion: `Explosion::ApplyHavokImpulses` (43850, our name) runs once over the bodies its phantom
  (`Explosion+0xC0`) overlaps, with the same gate, then `Explosion::ApplyImpulseToBody` (43854): linear impulse from
  the blast's centre, scaled by mass, and a random angular one (`GetRandomNumber` three times), so two games' blasts
  never match;
- a grab: `CreateMouseSprings` (40555) refuses types 4 and 5 ("Grabbing").

Each knows its cause where it pushes: an explosion its `actorOwner` (`+0xF8`) and `actorCause` (`+0x108`,
`GetActorCause` 43846), a shout its projectile's shooter, a swing its swinger.

Contacts: the engine adds contact listeners only through `bhkWorldObject::AddContactListener` (77843, our name), which
calls `hkpWorld::addContactListener` (61383: the array at `hkpWorld+0x258`); Precision registers its own the same way
after `requireCollisionCallbackUtil` (61437) and hears every contact point with both bodies.

Sleep (read in IDA 2026-11-13 unless marked):

- `FOIslandActivationListener::islandDeactivatedCallback` (25850) is the engine's work when Havok deactivates an
  island. Per body it calls `PopTemporaryMass`, does the 3D's bookkeeping through the task queue, sets references
  flagged in their extra data to fixed (`NiAVObject::SetMotionType` 77866, 5), and keyframes large debris (layer 20;
  78077, 4).
- `hkpEntity::deactivate` (60850) clears the island's marks. It calls `moveIslandBetweenActiveLists` (61513, our
  name), which moves the island between the world's active (`+0x40`) and inactive (`+0x50`) arrays through 61511
  (island bookkeeping), then `markIslandInactive` (61523, our name, the mirror of `markIslandActive` 61525). That
  clears the activation bits and queues the island on the world's list at `+0x60`. Last, it resets each body's sleep
  reference (`+0x25C`, `+0x26C`; Havok's per-body deactivation reference, inferred from its motion layout).
- None of these calls the island listeners (world `+0x1F8`). They run where the world drains `+0x60`, not found yet
  (IDA's byte search returned nothing).

Havok sleeps an island only when all its bodies are quiet, which is why one animated body keeps its neighbours awake
("Woken still"). Since a reference's rest now comes from its own stillness, the two games differ here:

- On the host, 25850's work waits for Havok's island sleep, as in a game without co-op: beside a leaning Orgnar,
  never.
- On a guest, placing the host's rest calls 60850 (`BodyBridge::SettleFound`), as before this change. That queues the
  island inactive at once. Whether 25850 then runs for it is not read.
- Seen on the duo: the guest's object stays dynamic and its pose matches (`object-rests-beside-orgnar`). A reference
  that 25850 makes fixed on sleep could still end up fixed on the guest and dynamic on the host; that is not
  measured.

## Rays

`bhkWorld::PickObject` (vtable 0x33, 77860; checked 2026-10-24): a `bhkPickData` (CommonLib-NG, 0xD0) with `from` and
`to` in Havok units and the ray's layer in the input's filter info (+0x24, low 7 bits); with no collector, the closest
hit lands in the output (`hitFraction` +0x40, `rootCollidable` +0x80). It takes the world's read lock, and refuses
when the frame's pick budget is spent (`pickFailed` +0xC0). The world: `TESObjectCELL::GetbhkWorld` (18995). A hit's
reference: `TESHavokUtilities::FindCollidableRef` (26003); its layer: the collidable's filter info (+0x2C). Used by the
test harness only (`ray`, `surroundings`, the checked `place`).

## When a body is awake

The engine records a reference's havok move (change flag 0x4, `TESForm::AddChange`) every frame its body moves
(`PhysicsBodies` watches the change funnel for it). Each update the host reads those references' bodies; a body is
awake while its island's `activeMark` is set, and a reference rests when none of its dynamic bodies is awake (Havok
deactivates an island after `kNumInactiveFramesToDeactivate` quiet frames and zeroes its velocities).

Since 2026-11-13 a reference's body also rests once it keeps one pose for 300 ms (`BodyPrediction::Still`): its
island can stay active for good beside an animated body ("Woken still"), measured with a cheese wheel on Orgnar's bar
(`object-rests-beside-orgnar`: the host's body awake, no island sleep in 6 of 7 drops).

Havok's own listeners (island activation, post simulation) would say the same per island; they need an object with
Havok's vtable registered on each world as the player changes worlds. Not needed while the funnel's event and the
island's mark answer it.

## Order in a frame

The job list at `0x142011ba0` runs the cell animations and then `Job_Ragdoll_post_physics` (39068) after the physics
step; our update runs in the Papyrus VM's (`SkyrimVM::ProcessRegisteredUpdates` 53926, from `Main::Update` 36564).
The step itself (read 2026-11-09 on 1.7.104): `Job_Cell_animations` (39067), the job table's entry after
`Job_VM_update`, runs `TES::RunCellAnimationsAndPhysics` (13291, our name), which queues `UpdateExteriorWorldJob`
(18870) and that calls `bhkWorld::Step` (77851, our name: bhkWorld vfunc 50, Precision's pre-physics hook). The
physics substep count comes from `UpdateTimeManager` (`uMaxNumPhysicsStepsPerUpdate:HAVOK` 389138). Our playback of
bodies runs earlier still: `MainLoopTasks` drain in `HookMainLoop`, before `Main::Update` (36564), so a played body is
placed at its pose before the frame's step, and its node is drawn there (keyframed: node to body).

## Havok's step (S4, 2026-11-01)

`UpdateTimeManager` calls `0x14104AB70` (77850 on Steam 1.7.104) each frame with the frame's seconds: the step is
`fMaxTime:HAVOK` (389102, default 1/60; `fMaxTimeComplex` 389144 while a complex scene runs) times the clock's
multiplier, and the time to simulate is `min(leftover + frame, uMaxNumPhysicsStepsPerUpdate (389138, 3) × step)`, the
rest carried to the next frame. `bhkWorld::Step` 77851 puts Havok's frame marker that far ahead (61414) and takes whole
steps until the simulation is there (61415), so vanilla steps by 1/60 whatever the frame rate. Above 60 fps the step is
longer than the frame and resting clutter wakes and creeps: the playtest's "objects float across the room", seen in
single player at 144 Hz and with Skyrim Together. At 60 fps with `fMaxTime` 0.04 (2.4 frames, as 1/60 is at 144 fps) 26
more objects in the Sleeping Giant Inn stayed awake, one moved 114 units in a minute.

Before that call we set `fMaxTime` to the frame when it is shorter than 1/60 (`Coop::HavokStep`,
`Code/adapters/World/FrameGuards.cpp`), as HIGGS `UpdatePhysicsTimesHook`, HavokFix and SSE Display Tweaks do. A longer
frame keeps Skyrim's step. Until 2026-12-22 ours split it into equal steps, as HIGGS does. The game's clock counts whole
milliseconds, so at 60 fps the step went between one of 16 ms and two of 8.5 ms from frame to frame, and settling
ragdolls kept being kicked up. Measured on 30 bandits killed in one game (kicks: 6 bodies or more
gain 5 units/s upward in one frame, more than 1.5 s after the death):

| Step | Kicks per awake second | Asleep after, median |
|---|---|---|
| Split (ours until then) | 4.9 | 4.9 s |
| Skyrim's (hook left out) | 1.3 | 3.9 s |
| The shorter of the frame and 1/60 | 1.1 | 3.3 s |
| Always the frame | 3.1 | 4.4 s |

So the step stays constant and a longer frame leaves a remainder. A body is then shown up to a step behind its capsule:
`CopyTranslation` allows for that.

One body in 30 can stay awake far longer (7 s with Skyrim's step, 16 s with ours): wait for a corpse to lie still, never
for its bodies to sleep.

Such a corpse really moves until it sleeps, so its owner cannot hand it over as still any earlier. In 243 traces of killed
wolves and bandits (2026-12-18 to 23, on the owner's game) it slept after 4.0 s (bandits) or 5.5 s (wolves) at the
median, 14.4 s at most, and 5 of them after more than 10 s. None kept every bone within 3 units for 3 s before that.

The frame has to be the unscaled one (`BSTimer` +0x1C). 77850 gets +0x18, already times the clock's multiplier, and
multiplies the step again. With the step taken from +0x18, physics at speed 0.2 ran at 0.6 to 0.8 of game time (measured:
3 steps of frame × 0.04) and the rest is carried over (read). From +0x1C it keeps up (measured).

On Steam 1.7.104, 36577 calls 77850 at 0x140659DB6 with the frame seconds and a complex flag. The callee reads the setting data at +8
from 389102 or 389144 and stores the scaled result in the frame timer. At 0x140659DA8 the caller
sets R8B, then sets DL and calls at 0x140659DB6. The current callee tests only DL and consumes
the frame's seconds in XMM0. Preserve all three arguments for the original and any wrapper.

The ordinary and complex values must remain in effect after the call. The direct references
to 389102+8 (0x1420D1780) on Steam 1.7.104 are as follows.

| Instruction | Use |
|---|---|
| 0x140743997 | 40438 passes the step to the cell animation and physics update during travel |
| 0x141048AF0 | 524257 copies the setting |
| 0x141048DAC, 0x141048DBC | 77830 reads and clamps it |
| 0x14104AB88 | 77850 reads the ordinary step |
| 0x14104AE37 | 77851 uses the step to derive the substep ratio |
| 0x14104F39D | 77921 seeds the simulation interval |
| 0x141050200 | 77932 reads it again for the ratio |

389144+8 (0x1420D1918) has one direct reader at 0x14104ABB1 in 77850. The settings themselves
also have registration and teardown references. Keep both step settings updated, preserving
the original complex-to-ordinary ratio. A scoped override would give the later readers a
different step. This list covers direct references in the executable, excluding mod code.
`UnitTests` `[havok-step]` (no duo flow: bugs.md, "S4 has no
Skyrim check"); no GameTests flow (the fake has no physics).

## Grabbing

`PlayerCharacter::StartGrabObject` (40552, `0x14073ec70`; checked in IDA 2026-10-24): with no grab going (`+0xAFC`
zero), takes the crosshair's reference (`CrosshairPickData` +4), its 3D's collision object's rigid body, and if the
body's mass is at most the limit (`dword_142006168`) sets up the mouse springs (40555), then tests the springs' count.
`PlayerCharacter::DestroyMouseSprings` (40557, `0x1407414b0`): for each spring, removes it and activates its body
under the world's write lock, then looks up the held reference at `+0x8D0`, sends a script event for it and sets
the handle invalid. **The grab data sits 8 bytes later on 1.6.1170 than CommonLib-NG's comments** (its SE layout):
the springs (`BSTSmallArray<hkRefPtr<bhkMouseSpringAction>, 4>`) at `+0x8A0` (capacity), `+0x8A8` (data), `+0x8C8`
(count); `grabbedObject` at `+0x8D0`, not `0x8C8` (`PlayerCharacter::grabbedObject`; `world_state`'s player status
`grabbed`). Holding Activate past `fZKeyDelay:Controls` grabs; letting go drops it with its motion (read on 1.7.104,
2026-11-14: `DestroyMouseSprings` takes each spring off with its vfunc 0x150 and only `hkpEntity::Activate`s the body,
velocities untouched, so it flies on as the spring left it (the hand's speed: inferred); physics-sync.md, "The mover's until its rest"): vanilla has no
throw for a grabbed object (no `fZKey...Throw` setting; telekinesis has its own). The harness holds Activate as the
`activate` button. `StartGrabObject` needs the body in a world (`bhkSerializable` vfunc 0x27 `GetWorld1`) and light
enough (a keyframed body's mass reads 0); `PlayerCharacter::CreateMouseSprings` (40555, our name, `0x140752630`; read
on 1.7.104, 2026-11-13) sets the grab mode (`+0xB04`: 1 the player's, 2 telekinesis) and then refuses a body whose
motion type (`hkpRigidBody+0x160`) is 4 (keyframed) or 5 (fixed): `DestroyMouseSprings` at `0x140752ea3`. So a guest
grabs a resting body (dynamic, asleep), not one the host's frames still move (a hook freeing it first was removed,
`docs/progress.md`, loose ends).

The hold each frame (read on 1.7.104, 2026-12-06): `PlayerCharacter::UpdateGrab_40556` (40556) aims each spring
(`hkpMouseSpringAction` 62469) at the eye (`PlayerCharacter::GetEyeVector` 40505: the first-person camera node) plus
the look direction times the grab distance (`+0x8E0`), shortened by a ray's hits on other references. The grab lets go
(40557) when the spring's pivot on the body is over 96 units from its target, or the player stands on the held body.
A third let-go (read on 1.7.104, 2026-12-20, `0x140753b89`): under the world's write lock it walks the held body's
constraints, and for each whose data is a contact (type 11) takes the other body's mass; the largest, divided by the
held body's own mass, is the touching mass ratio. The grab also lets go when the stretch is over
`fZKeyMaxContactDistance` and that ratio is over `fZKeyMaxContactMassRatio` (`getgs` in the duo: 10 and 4; neither is
in the game's data). A fixed or keyframed toucher has mass 0 and never drops it. Measured on the host's own player
(`20261220-110548`): a bucket swung 79.5 degrees at 30 degrees/s into a restrained Lydia stopped 19.4 units from her
axis and stayed in the hand to the end, about 35 units behind the hand's target, so her controller's capsule does
not count as a heavy toucher there.

The first let-go, in full (`0x140754090`, returning to `0x140754095`): the held reference's handle no longer
resolves; or the first grab spring is null; or the spring's action has no body, or the body no wrapper; or the
player's controller has the held body as its support body (78287, set only by the proxy's
`processConstraintsCallback` 79130) with exactly one supporting constraint. The last is the one that fires: in all
seven let-gos logged from that site (`guest-push-mixed-like-vanilla`, 2026-12-23 and 28, five by the host's player and
two by the guest's) the springs, the body and its wrapper were there and the player stood on the held body alone. So a
player who walks onto what it carries drops it. That the bucket which fell while pressed against Lydia's copy
(`20261220-044108`, `20261220-114915`, `20261220-114254`) had slid under the guest the same way is inferred: the site
was the same, and it has not come back since 2026-12-21.
Measured over 40 vanilla rounds: the wheel hung at z 6996 to 6998 or at 7002 to 7003, with the head 0.5 units apart, in
sessions alike. That the idle animation's phase moves it is inferred. A wheel held still reads 6 to 10 units/s down
(measured) without moving: gravity's step undone by the spring (inferred).

`ActivateHandler::ProcessButton` (42420, `0x1407b2660`; read 2026-11-13): a press marks an activation pending
(`+0x18`); held past `fZKeyDelay:Controls` (0.2 s by default) once, `StartGrabObject`; on release, a grab going (mode 1) lets go, else
the pending activation runs (`ActivatePickRef`): a refused grab turns a held E into a pickup, and an owned item's
pickup is a theft (`StealAlarm` 37422, `crime.md`). A grab holds the object where
the crosshair was (carried looking down at the floor, it hangs just off it); turning the player at once
(`setangle`) drops it, as does jamming it against something that does not give.

**Activate and handoff, rechecked in IDA on Steam 1.7.104 on 2026-12-11.** After the first hold attempt,
42420 sets the handler byte at `+0x19`. Both that byte and the pending byte at `+0x18` clear on release.
A failed attempt can leave the pending byte set. The first change to the attempted byte is the point to
consume a placed item's pending tap. A normal short press never reaches that change. StartGrabObject
(40552, `0x140751870`) reads the crosshair handle at `+4`. ReleaseGrab (40553, `0x140751a30`) takes the
player alone and calls DestroyMouseSprings for **any** nonzero mode at player `+0xB04`. Check mode 1 and
the actual held identity immediately before releasing. These are code reads. The rewritten hooks still
need the final live check for a refused hold, a new tap and a change of held object.
The [placed pickup run](../../design/testing.md#local-pickup-path) on 2026-12-12 verified activation
through 19796 and the resulting transfers. The command enters below 42420 and cannot test button timing.

## Dragging a corpse (read in IDA on 1.7.104, 2026-11-27)

Vanilla's corpse drag is the hand grab above, nothing of its own:

```
ActivateHandler::ProcessButton (42420)  E held past fZKeyDelay:Controls, no grab going
  PlayerCharacter::StartGrabObject (40552)
    the crosshair ref (CrosshairPickData+4); refused if its ExtraFlags (extra 0xA0) has kBlockPlayerActivate (2)
    its 3D's (vfunc 0x70) collision object's rigid body: in a world (vfunc 0x27), mass <= the limit
    PlayerCharacter::CreateMouseSprings (40555)
      an actor (form type 62) only if dead: vfunc 0x99 IsDead(1) (or byte_1420B7200); a living one is refused
      the spring's body: the crosshair's picked body (CrosshairPickData+32), for a corpse the ragdoll bone under it,
      anchored at its hit point (+16); refused for a keyframed (4) or fixed (5) motion
      a corpse's spring is softer: the fGrabbedActor* settings, scaled by its 3D's size
release: ReleaseGrab (40553, our name) -> DestroyMouseSprings (40557)
```

So any game's player can drag any dead actor's body shown there, a copy's too, as long as its bones are dynamic (a
copy's ragdoll is steered by velocity, not keyframed, so the grab takes it). Measured on the duo
(`host-drags-dead-guest`, 2026-11-27): the host's player held the dead guest's copy, but the host's rules never heard
of it (`HostService::TakeBodies` keyed only the host's own actors' ragdolls), so the guest's own body never moved and
the copy was put back at the guest's rest. Once the host heard of it, the grab still let go after 1.3 s: the copy's
bones (dynamic, awake, the crosshair's picked body was ragdoll bone 16: harness `ragdoll`'s `picked`) moved 0.2 units
in the hand. They sat in our played group (`BodyGroups::kPlayed`, `BodyBridge::Find`), and with the `PlayerCollision`
hook off (`BodyGroups::Decide` in 78553) the same drag held for 2 s and moved the guest's own body 46 units (measured;
which pair of colliders and which `Decide` result pins them was not traced: inferred from the hook switch alone). A guest's taken corpse already left that group
(`BodyBridge::SetMoving`); the host's hold now does the same.

What else the copy's bones met (measured 2026-11-27, harness `ragdoll_contacts`: each bone's Havok collision entries
with the partner's layer, group, motion and node): lying dead, the host's own corpse paired its bones with each other
(50 pairs) and the floor; the dead guest's copy had no bone-to-bone pairs (played against played passes) but 2 to 11
pairs with `WeaponAxe/Weapon (00013790)`: the war axe a dead player keeps in its hand (`death-drops.md`), dynamic
(motion 3), layer 32, still in the copy's own group (D0) while its bones were in the played group. In one group the
engine never pairs an actor's bones with what it holds; in two, they collide, and the bones grind on the axe they hold.
Now the held bodies (`HeldBodiesOf`: the 3D's bodies not in the ragdoll) follow the ragdoll's group in `BodyBridge`.
After it, held in the host's hand the copy paired as the host's own corpse does (52 bone pairs, the floor, no axe).

A corpse's spring is weaker the heavier the corpse (read in IDA, `CreateMouseSprings` 40555): its max force is
`fZKeyMaxForce` x a scale falling from `fZKeyMaxForceScaleHigh` (1.0) at `fZKeyMaxForceWeightLow` (0) to
`fZKeyMaxForceScaleLow` (0.2) at `fZKeyMaxForceWeightHigh` (150 in game), by `NiAVObject::GetTotalMass` (26020, our
name: every body under its 3D, recursively), then x0.2 for a ragdoll. Armor has no bodies; what the hands hold does.
Measured: a dead player 82.4 of ragdoll plus 20.0 of the war axe it keeps
(`death-drops.md`), 102.4, scale 0.45; a bandit's corpse 80 plus 10, scale 0.52; the player stripped 82.4, 0.56.
The hold (40556) scales its pull by the same mass, lighter pulling harder. What the hands hold is what stalls a drag
(measured 2026-12-05 in one game with no session, bandits `3DE53`, 1 s pulls): stripped
(80), 6 of 6 moved 46 to 69 units; with 9 of held gear 30 to 65; with 25 and 35 (a shield or a two-hander) 9.4 and 0.7.
A dead player keeps its weapon in hand (`death-drops.md`), so its corpse dragged like a geared NPC's: on the duo the
guest pulled the dead host 0 to 20 units in a second, and 59 to 62 (4 of 4) with the host's axe taken first. Its
weight was already left out (`DeathDrops::HeldIsBody`, hook on 26020); now the kept weapon's bodies leave collision
too (`kNonCollidable`, 15, set after `KillImpl` 37896, whose `NiAVObject::SetCollisionLayer` 77998 put the whole 3D on
32 after its drop call; `ClearDeathState` 37613 puts the 3D back on 8). An NPC's corpse is as in vanilla.
Weightless was tried and is wrong: the held mass is also the dragger's slowdown (40555 stores it at `+0x8DC`, read by
the movement speed), and the hold lets go once the spring stretches past 96 units (40556, `0x140753aa2`): at weight 0
the dragger walked off at full speed and lost the body after 0.5 s.

Where the hand holds matters as much (measured 2026-12-05, `guest-drags-dead-host`, the dragger across the trunk
walking back): by a spine bone (1, 2, 3) the body moved 69, 37 and 24 units; by the pelvis (0) 1 to 2 units, every
time, the grab held. Pulled sideways by the pelvis the body pivots on it. The harness aims at the spine
(`TRUNK_BONES`). Lifting (looking up at 20 degrees a second)
stays noisy round to round, the vanilla bandit's included (held 3 of 3, then 1 of 2 on another boot). Now (`docs/progress.md`): the host keys a copy's ragdoll
and takes it while its player holds or moves it, any player may claim a dead actor's bodies (`HostBodies::MayClaim`), and the dead
player's own game plays the dragger's states on its own body without claiming them back (`GuestBodies`). A dead
player respawns 10 s after the party leaves combat (`HostDeath`), which ends a drag.

A drag against a wall barely moves the body (measured 2026-12-04, harness `ragdoll_contacts` while held): the two
players' home spots in QASmoke are in an archway, and a dead player fell there lay with 7 to 18 contacts on
`NorRmSmWallSideExSm01`; held by the pelvis and pulled a second, it moved 0 to 12 units on the dragger's own game, and
the owner's body moved the same. Fallen in the hall (`kill_player` now stages the victim there), most drags move it
25 to 30 units; 2 of 6 still moved it 0 to 8 units with the dragger walking 73 units and the grab held, on the
dragger's own game: its kept weapon and a pelvis grab (above). The owner's body followed the dragger's copy in every run.

A mover's rest of a corpse is put whole, and ends with it (2026-12-04). The rest a dragger's game sends for another
game's corpse came to the owner's game bone by bone (3, 13, 4, then 5 of 18 bodies, the host's log), and bones
this game still simulated waited while the others were put: 5 bodies were put alone, apart from the rest of the
body. Those 5 stayed queued (`BodyService`'s `m_ragdollRests`, retried by `Apply` every update until something
erases them; which path erases or refills them after the owner's own rest was not traced) past the player's respawn
and steered its next corpse back to the old spot (`step 5` at the next death; the copy kept the rest declared before
it, 24 units off). Now an actor's rest waits while this game simulates any bone of it, held ones included
(`Keeper::SimulatesActor`), and `BodyBridge::RestRagdoll` drops one for this game's own actor up again (a standing
copy keeps its owner's: a knocked owner's rest takes it down).

- **Held bones count too** (Codex review of #215). A grab claims only the dynamic bones (`GuestEngine::ReadHeld` reads
  `Dynamic`), and taking a bone drops its queued rest (`GuestBodies::Took`). So a bone not taken kept its queued rest
  and was put while the hand still pulled the others (GameTests: 32 puts in a 30-frame drag before, none after).
- **Every claimed bone is cleared by the host's rejection.** `HostBodies::OnStates` rejects each bone a superseded
  guest streams, so a grab's claims all end there; GameTests' late-joiner flow sent bone 0's rejection only.

Aiming at the trunk (duo 2026-12-05, harness `camera` and `ragdoll`'s `picked`): from the head side, looking along a
lying body, the crosshair ray to the pelvis meets the spine or an arm first (picked bone 6), and the grab springs
that bone. The drag flows now stand across the body's long axis from the pelvis, on the body's own floor: a spot
beside the QASmoke stage put the host 92 units up, 199 units from the body and out of reach.

## Woken still: awake is not moving (2026-11-13)

Skyrim wakes resting clutter it never moves. The Sleeping Giant's bar bottles (33284, 33287, 33288, 3327A, 3328A) wake
15-18 times a minute and sleep where they were. Found with the harness probe `activate_watch` (MCP verb `who_wakes`:
hooks on `hkpEntity::Activate` 60849 and `markIslandActive` 61525, each hit with its call stack and the body it went
through), in a game with no session. The stack was measured; each step below was then read in IDA and named:

```
ProcessActorAnimSG (an actor's animation job, job thread)
  Character::RunPendingNodeUpdate (37371): its node update when pending
    Character::UpdateNode (37976): the 3D's NiAVObject::Update, flags 0x2001 -> NiNode::UpdateDownwardPass
      bhkBlendCollisionObject vfunc +0x160 (78910): its keyframed body to its bone
        bhkCollisionObject (78178) -> bhkRigidBody::DriveToPoseByVelocity (78100)
          bhkRigidBody::SetLinearVelocity (78089): hkpEntity::Activate (60849), under the world's write lock
            hkpWorldOperationUtil::markIslandActive (61525) on that body's island
```

- The body is Orgnar's (13486, motion type 4, keyframed by his animation) while he leans on the counter (sit state 3,
  `IdleCounterStart`, 17 of 18 ragdoll bodies awake). It shares the bottles' simulation island, so each update
  re-activates them (measured: every wake of the bottles went through 13486).
- A character standing against clutter does it too, through its proxy: `hkpCharacterProxy` 62648 calls `Activate` and
  `applyPointImpulse` on every non-keyframed body in its manifold each `CharacterStep`, whatever the impulse (measured:
  the player at the bar, 85 wakes in 45 s).
- Not ours: with our physics, actor, animation and reference hooks left out (`SKYRIMCOOP_DISABLE_HOOKS`: HavokStepFix,
  PlayerHands, PlayerCollision, CopyRagdollPhysics, Actor, KnockState, Animation, References, TESObjectREFR,
  MeleeStagger, Projectile, CopyAiState, PlayerCharacter) the rate is the same (23 in 90 s). Not every hook file is
  gated, and a game without our plugin cannot run the probe.
- A woken body can get a velocity burst from its contacts and go nowhere (a bottle tilted on the bar's edge).
- `clutter-rests-at-any-frame-rate` (2026-12-02) failed 2 of 5 shuffled runs on these: the bar's seven (the five
  bottles, `3133D`, `3133E`) awake through a whole 20 s window at either step (once at the matched one: 15 against 8).
  `who_wakes` at fMaxTime 0.04: 26 wakes in 40 s, all through 13486; Orgnar frozen, none. The scenario freezes the
  inn's NPCs. With `HavokStepFix` left out it still passes (nothing woke or moved at 0.04 on the duo): bugs.md, "The
  clutter flow cannot fail on S4".

Before the fix the host's `PhysicsBodies` took "island active" for "moving": every wake sent the guest frames, which
keyframed its bottle (`BodyService: follows the owner's ...`) until the rest, and the grab refuses a keyframed body
(above): a held E was a pickup, a theft in front of Orgnar. Now a reference sends frames only once a body has left
where it woke (`BodyPrediction::LeftRest`: 2 units, 0.05 rad); its rest still goes (`docs/design/physics-sync.md`,
"Woken still"). Measured on the duo: before, two held-E grabs of 33288 and 33287 timed out after 3 s and the
release picked them up; after, each took in 0.22 s (`guest-grabs-orgnar-bottle`).

A copy standing still did the same through its own body until 2026-11-13: our step gave it a new velocity each
frame, which woke its island (`hkpCharacterRigidBody::setLinearVelocity` 62456). A body that had moved and stopped
beside a guest's copy then never slept, so the host never sent its rest and the guest kept it keyframed (see
`actor-movement.md`, "Copies step": a still copy now steps by nothing).

## What stops a held body (2026-11-01)

Probed in the duo (harness `ragdoll`, which also reads the character controller's flags and filter, and `ray`):

- A standing NPC's ragdoll bodies are not in the world (18 bodies, `in_world` false, on the host and on the copy).
  What a ray meets is the character controller's capsule (layer 30), its top 128 units over the feet, in both games.
- A grabbed object (the mouse spring on a dynamic body) stops on that capsule in vanilla: the host's own grab of a
  bucket stays at 166 over Lydia's feet however far its player looks down, then drops.
- The controller keeps bodies out as it integrates (its proxy's object interactions, 79133). A copy's controller
  reads flags `40200000` where the host's NPC reads `40240500`: no `kSupport` (bit 8), `kCanJump` (10) or
  `kFarAway` (18), as copies skip `Actor::ApplyMovement` (37356, `HookApplyMovement`), whose movement integrates it.
- A keyframed body put at a pose each frame (`SetPositionAndRotation` 78082) meets nothing; a simulated body steered
  by its velocity (78089/78090) is stopped like the grab's.

## kFarAway

`bhkCharacterController` flag bit 18 (`kFarAway`, CommonLibSSE-NG) is set by `Actor::UpdateFadeSettings` (37992)
when the actor's `Get3D2` (TESObjectREFR vfunc 0x70) is none or has `kNotVisible` (NiAVObject flags bit 20): an NPC
the camera does not see. In a game without a session, turning the player away from Lydia sets it (40200500 to
40240500) and back clears it; a bucket dropped on her head rests the same either way.

## Knockdown

Checked in IDA 2026-10-25 for a downed player held in its ragdoll (`Games/Skyrim/KnockDown`, removed 2026-10-26 when
real death replaced it, `docs/design/death.md`); the engine's side holds for any living actor's knockdown.

- `AIProcess::KnockExplosion` / PushActorAway (39895, `0x140710c80`; process, actor, source point, force): refused
  for a dead or dying actor, a restrained one (life state 6), a race with `kImmobile` or `kNoKnockdowns`, or when
  `Character` vfunc 0xC5 (40292: the byte at `Actor+0x27A`, set by vfunc 0xC4 40295) is zero. With the graph's
  ragdoll (below) it adds the ragdoll to the world and sets the knock state (`ActorState` flags1 bits 25-27) to 2,
  explode lead-in; without one it only makes the 3D dynamic.
- `KnockExplosion` and `KnockParalyze` (39894) end by playing the default object ActionRagdoll (index 107) on the
  actor (`0x1407360D0`): the graph's "Ragdoll" input comes in the same call that sets the knock state. A copy on its
  owner's stream goes down when that action arrives (`KnockReplay::GoesDown`, `BodyBridge::KnockDown`); knocked only
  by its owner's first body frame it was 40-70 ms late, its graph in its ragdoll state with no ragdoll under it.
- The knock update (39896, `0x140711020`; process, actor, from `Actor::UpdateAnimation` and the animation jobs):
  - lead-in (2, 4): once the graph has its ragdoll, ragdoll-driven, state 1 (explode) or 3 (out), and the
    down timer (`middleProcess+0x2B0`) set from `dword_142006858`;
  - lying (1, 3): counts the timer down; gets up (5 queued, 6 getting up, 0) once the ragdoll is still (37689: its
    root's and torso's squared speeds under 0.025) or the timer runs out. It stays down while `IsDead(false)`
    (37483), which counts essential down (life state 7), and state 3 also stays while essential down.
- **A warp ends a knockdown** (2026-12-31). `EndKnockState` (39897) takes the ragdoll out of the world and sets state 0. It
  runs as task 14 after `GetUpEnd`, and first of all in `Actor::WarpTo` (37313). `MoveToMiddleHigh` (37624) and 39433 call
  it too. A knock and a warp in the same frame leave the actor standing at state 0 with its graph in the ragdoll state.
  Skyrim's AI warps an actor on a job thread (`Actor::UpdateMovement` 37350, `MovementControllerNPC` 41717, then
  `Actor::WarpToPathingLocation` 37877). A Lydia moved onto the stage got one such warp, 0.2 to 0.9 s after a move (5 of 5).
- **A copy's knock update is skipped from its owner's knock until its owner rises** (2026-12-18, seen in 16 probed
  `shout-disintegrates-lying-host` runs, 4 failed). A ragdoll that has just gone limp passes 37689, so the second update
  after the knock raises it: 3 and 28 ms after ours, on an animation worker, before any body frame had read the copy as
  lying. The hold was rebuilt each body frame from that read, so it came too late, and a frame without a read dropped it.
  - `FollowFall` (`sync/physics/rules/Playback.cpp`) now decides it. A fall starts with our knock, from the owner's body
    or from its graph's Ragdoll event. It lasts through frames that could not read the ragdoll. It ends with the owner's
    rise, when the knock state leaves 1 to 4, when the copy is dead or no copy, and when a read copy gets no order any
    more (its owner's body is gone). A fall only the graph event told of is given up after 2 s without the owner's lying
    body (`kToldFallMs`): the owner's GetUpBegin would end it, but a load or a teleport can reset its graph without one.
    Skyrim then raises the copy as it would alone. So no copy lies for good. (That case is read, not seen live.)
  - A copy knocked by this game alone (an explosion here, its owner standing) is no fall: Skyrim raises it.
  - The worker's read: the falls are written and read on the frame thread only. Each body frame publishes the lying
    copies in an immutable `Jobs` (`WorkerView`: a release store of the stamp after the snapshot, an acquire load in
    `Pin`), and 39896's hook pins one for the call. A knock and its hold are in the same frame's snapshot, for a graph
    event too: the animation pass runs before the physics pass. What is left is the time from the knock to the publish
    at the end of that pass: two knock updates would have to run inside it (the first only ends the lead-in). Not seen.
  - Its lifetime: the hook only compares the `Actor*` Skyrim passes with the published ones and never follows ours. A copy
    destroyed between frames leaves a pointer until the next publish. Only a new actor at that address, itself in state 1
    or 3 within that one frame, could match, and it would lie one frame longer. A load withdraws the view (`Detach`).
- "The graph has its ragdoll": every graph of the actor's manager asked `BShkbAnimationGraph` vfunc 1 (63620):
  its `hkbRagdollDriver` (`+0xF0`) has a ragdoll instance. **A bleeding-out player has none**: knocked after it went
  down (the TESEnterBleedoutEvent), it stays in lead-in for good. Knocked first, it lies through its bleedout. So the
  knock comes in `Actor::SetLifeState` (37612, `0x140680740`; actor, state), before a living player's state
  becomes 7 or 8, with one knock update run there to take the ragdoll while it still exists.
- While the player bleeds out the knock update is not run for it at all (it lies on, the engine's
  essential-down hold); the stillness test (37689) never passes for it either. Its rest is read from its ragdoll's
  bodies instead: all asleep (their islands inactive), as for any body at rest.
- A copy is not bleeding out: its knock update runs, except while its owner's fall holds it (above). Its
  replayed actions carry the owner's flags1 (`AnimationSystem::PlayReplayedAction`) but not the knock bits (since
  2026-10-26): set from an owner's action, a copy's knock state went to lying or getting up with its ragdoll never
  added to the world (its bodies read motion 0 at the origin).
- Knocking a copy down (checked 2026-10-26, `BodyBridge::KnockedDown`): `KnockExplosion` refuses a dead actor, an
  immobile or no-knockdown race, a restrained one, and one whose high process reads 9 at `+0x2D8`
  (`Character` 37485). It ragdolls only when `Character` vfunc 0xC5 (40292) reads true: the byte at `Actor+0x27A`
  (`knockRagdolls`, set by vfunc 0xC4 40295), else it pushes the character controller. Copies read 1. Off the main
  thread it goes through the task queue, so the knock state can still read 0 right after the call.
- A knocked down actor's ragdoll bodies stay dynamic while it gets up (knock states 5 and 6); its animation drives
  them again, toward its pose, not onto it (Getting up, below).
- **Getting up** (read in IDA 2026-11-11; knock states 5 and 6). What poses the actor then:
  - The graph plays the get-up clip its pose matcher picked (`hkbPoseMatchingGenerator` 59583).
  - `hkbGetUpModifier::modify` (59766), on its first modify, reads the ragdoll's world pose and writes the output's
    worldFromModel so the clip starts where the ragdoll lies (three bones: root, other, another); after that it only
    turns worldFromModel's up to the ground normal. It keeps nothing another node reads.
  - `hkbRagdollDriver::driveToPose` (58291) reads the output's powered and rigid body ragdoll controls and drives the
    ragdoll's bodies toward the output's pose. The bodies stay dynamic (motion types 2 and 3 through state 6):
    gravity and contacts still move them, and the skeleton shows the bodies.
  - So the pose shown while getting up is each game's own physics, as while lying. Measured (duo, `RagdollTrace`
    of `knockdown-lies-as-host`, 11 runs): the head either rises steadily from 2.5 s after the get-up starts, or
    stays 52-60 units above the floor at one place of the room (about -980, 2105 in QASmoke) and comes free 2 to 3 s
    later, or only when the get-up ends. Owners show both; in 4 of 11 runs owner and copy took different ones. The
    actor's heading, its knock state times and its clip were the same on both games in every run.
  - `PhysicsBodies` therefore reads a living actor's ragdoll through states 1 to 6 (`KnockReplay::BodiesSimulated`),
    and a copy steers to those frames until it stands (`BodyBridge`, `CopyRagdollPhysics` after 58291). Standing
    (state 0) the bodies cannot be read (they have left the world): the last frame read is the rest.
  - Its limbs shake while it gets up (forearm and hand reversing every physics step, 8-12 units, on the host's own
    Lydia about 0.8 s into state 6), so those frames carry no velocity: a copy blends between poses.
  - How it starts and ends (read in IDA 2026-11-18). `BeginGetUp` (40150; actor, send action) sets the graph's
    `iGetUpType` to 1 or 2, plays `kActionGetUp` (default object 108) and sets state 5; the knock update turns 5
    into 6. Only the graph ends it: its `GetUpEnd` event reaches `GetUpEndHandler` (42880), which for `iGetUpType`
    1 or 2 queues task 14 (`TaskQueueInterface::QueueEndKnockState`, 36918), and the task runs
    `AIProcess::EndKnockState` (39897: ragdoll keyframed or out of the world, knock state 0, the player's
    bleedout camera left). A graph that never sends `GetUpEnd` leaves the actor at 6 for good.
- **A kill move's victim copy keeps its ragdoll** (read in IDA and measured 2026-11-18). The victim state sends the
  graph event `AddRagdollToWorld` at the pair's start (`AddRagdollHandler` 42873: the 3D's collision, its ragdoll's
  bodies included, into the cell's world, biped layer 8; `RemoveRagdollHandler` 42877 takes it out with
  `TaskQueueInterface::QueueRemoveFromWorld` 36924). The owner's victim lies in its powered ragdoll (motions 2/3)
  for the whole clip. Its copy, on its own body for the pair, added its ragdoll about 200 ms before the owner's
  stream did. The copy mirrored its owner's body layer (`SkyrimBridge::SetCopyPhysics`, for seated and mounted
  copies): layer 0 calls the same 36924, so the copy's ragdoll was out of the world for the whole clip (traced
  `bodies_layer` 0 → 8 → 0, bodies unreadable). At death it went in again, keyframed for one frame and then
  dynamic, and was steered 20 units from the clip's pose to the owner's. In 1 of 2 runs two bones were off for that
  one frame: the "flickers" of `kill-move-kills-guest`. A copy in a kill move now keeps its bodies
  (`ReplayState::TakesOwnerBodies`), as one lying in its ragdoll already did.
  Handed back to its owner's layer, they are keyframed as they leave (`Actor::SetBodiesLayer`, as 39897): dynamic
  bodies out of the world hold their bones (78910). kill-moves.md, "A victim half cut short".
- **Resurrect and the knock state** (read in IDA 2026-11-18). `Actor::Resurrect` (37321) zeroes `ActorState1`
  (`ActorState::ResetForResurrect`, 38989), so a revived actor's knock state is 0. It also plays
  `kActionResetAnimationGraph` (106) while the actor is still dead (an NPC copy's dead graph refused it:
  `docs/design/small-bugs.md`, NPC resurrection). `Actor::DoReset3D` (40255) rebuilds the worn models only, not the
  graph.
- **A copy at its owner's rest (2026-11-11).** Setting a body's velocity (78089/78090) wakes it, so a copy steered
  to its owner's rest on every step never sleeps. Its bodies cannot all be brought there one by one either: with the
  others still off, about three of a ragdoll's 18 to 22 are held a little away by their joints. All put at the owner's
  poses in one step they fit, and Havok lets them sleep about half a second later (`BodyPrediction::StepToRest`).
- **A dead ragdoll's powered joints (read in IDA on 1.7.104, measured 2026-12-04).** Read: `hkbRagdollDriver::driveToPose`
  (58291) keeps `+0xC7` powered and `+0xC8` rigid body from the graph's output; with a positive bone count, `+0xC7`
  set and a nonzero result from 58302 (the jump at `0x140AC80C4`), it calls 64095 at `0x140AC80D0`, which reaches
  `hkaRagdollInstance_SetMotorTargetsFromPose` (0x140BF07E0, our name): each joint motor's target from that game's
  own animation pose (a limited hinge's target angle, a ragdoll constraint's target rotation). Measured (harness
  `ragdoll`'s `driver`): a dead player's ragdoll, owner and copy, at rest with the powered track (6) at 1.0 and the
  rigid body track (4) at 0; a copy put at its owner's rest and left awake for one physics step (the old place
  step) slept 1 to 7 units and 3 to 25 degrees off it (`kill-moves-by-weapon`, `guest-drags-dead-host`). Inferred,
  not measured: that the motors' pull made that drift (their targets and impulses were not read). Now a ragdoll's rest is put again and slept in the same
  update (`RestPlacer::kPutAsleep`), with no step between them; a reference's still gets the step its contacts need
  (A rest needs its contacts, below).
- Moving the actor (the party's travel, PositionPlayer) leaves its ragdoll's bodies where they lie; getting up then
  puts the actor back at its ragdoll. The bodies can be moved with it (78082, motion types kept; the removed
  `KnockDown::Carry` did).
  `BShkbAnimationGraph` vfunc 5 (63624) only resets the driver (`hkbRagdollDriver::reset` 58294), it does not move
  the bodies.
- A moved root throws a ragdoll in flight (measured 2026-12-28, trace `20261228-170539-host-kills-player`). After a slow
  frame a dead player's copy was placed 60 units on, in its owner's flight, and its root moved 66 units there too. In
  the next step all 18 bodies had the root's move over 19 ms as extra speed (3,300 forward, 2,960 up): it flew 82
  units and slid back. So a place in flight leaves the root (`Bodies`). Skyrim moves a dead actor's reference and
  controller onto its ragdoll itself (37996), 0.1 to 1.5 s after the death, and throws nothing. Our `SetPosition`
  (37309) also writes the model's root node, which likely throws the bodies (not traced).
- The fall's push (checked 2026-10-26): `Actor::KillImpl` gives a dying actor's ragdoll the force a projectile
  recorded (`HighProcessData` `+0x27C` direction, `+0x288` force, 1.0 when none), through `Character` 38630 (an
  `AddExplosionImpulse` from 1024-2048 units back along it, scaled by `fDeathForceSpellImpactMult`). Only the
  projectile impact handler (`0x1407EC3F0`, from arrows, cones and missiles) records it, and only for a hit that
  kills: never for the essential player. Otherwise the body moves on at `fDeathForceForceMin` (Skyrim.esm: 4 units/s),
  the way its controller was going, or standing, forward along its heading (`NiAVObject` 26008, the 3D's bodies'
  velocity in game units). A real death gets this push from the engine itself.
- Real death instead (`docs/design/death.md`, "Real death"): the reload is `PlayerCharacter` 40748 counting
  `fPlayerDeathReloadTime` down while dying or dead. `Actor::Resurrect` (37321) dispels every effect (abilities too)
  and leaves the player's skeleton in the death ragdoll and its camera in the bleedout state (11); the revive there
  puts all of them back.

## The engine's own wake and rest events (read in IDA on 1.7.104, 2026-11-15)

`FOIslandActivationListener` is the engine's `hkpIslandActivationListener`; both callbacks get the island.

```text
islandActivatedCallback (25849), each body not keyframed, fixed or character
  hkpRigidBody::OnActivated (25857, our name; also from entityAdded and entitySetMotionType)
    the reference's havok move (AddChange 0x4; an actor's only in its ragdoll state)
    its 3D moved under the cell's DynamicNode (cell 3D's child 4; an actor's child 0), direct or by the task queue
islandDeactivatedCallback (25850), each body
    the telekinesis listener and a temporary mass taken off (26026, PopTemporaryMass 26024)
    its 3D taken back out of the DynamicNode, one node update queued
    a layer-20 body goes keyframed, its node written from the body once (78382)
```

- These are the wake and rest events `PhysicsBodies` now infers from the change funnel and each island's mark.
- Why a node can be left behind (inferred from the code, not measured): a dynamic body's node is written only inside
  its own `NiAVObject::Update` (`bhkNiCollisionObject::UpdateWorldData` 78378), so only while something updates it
  each frame, which is what the DynamicNode is for. 78378 also obeys a thread-local mode (TLS+2536): 3 no sync,
  2 no node to body, 1 no body to node. A body woken by a path that skips 25857, or whose move to the DynamicNode
  waits in the task queue, flies with its node standing.
- `hkpRigidBody::setPositionAndRotation` (60898) is a teleport: the motion is set, then
  `hkpEntity_updateMovedBodyInfo` (60918) updates the broadphase, redoes the body's collision agents and activates
  it. Nothing is swept. A small teleport keeps the contact points it had (seen on a wheel put back on its rest).
- The character push has no player test: `bhkCharacterController::ScaleObjectImpulse` (our name, 78304, from
  79133) runs for every controller that steps, so a stepping copy pushes the bodies it walks into. It zeroes the
  impulse for a body with no mass (keyframed) or at `fCharacterPushMassLimit` (389158) and above, scales by
  layer (14 x0.1; 10 x3 when under half the limit, else x0.1; others x2) and caps impulse/mass at 1000.
- A temporary mass is telekinesis only: `TelekinesisEffect::LaunchGrabbed` (our name, 35052) is
  `PushTemporaryMass`'s one caller. The player's hand grab changes no mass.

## The collision filter (read in IDA on 1.7.104, 2026-11-15)

`bhkCollisionFilter::CompareFilterInfo` (78553, Precision's name; we hook it in `PlayerCollision.cpp`) decides
whether two bodies' filter infos collide; every Havok collision and query asks it.

```text
filter info (hkpRigidBody+0x4C, its collidable's +0x2C)
  bits 0-6 layer    bits 8-12 part    0x4000 no collision at all    0x8000 biped part    bits 16-31 group

either has 0x4000 (and a's layer is not 44)   no collision
either group is 0                             collide (the layer matrix is not asked)
same nonzero group                            only biped parts that are not neighbours, or layers 8/32/33 by the
                                              part matrix (+80); anything else: no collision
different groups                              the layer matrix (+464, 64 bits per layer); a layer-30 capsule with
                                              0x8000 meets only the layers in the mask at +976
```

- A body's group is written by `NiAVObject::SetCollisionLayerAndGroup` (77999, CommonLibSSE-NG): its walk
  (78011) sets layer and group in each rigid body's filter info when nonzero (it cannot clear a group), then
  calls `bhkWorldObject::UpdateCollisionFilter` (77794, our name; `bhkWorld` 77925 inside, PLANCK's
  `UpdateCollisionFilterOnWorldObject`), which makes the world re-evaluate that body's collisions.
- So a group of our own on the bodies another game moves, and a rule for it in the hook we already have, is how a
  played object can meet the world and not other objects (HIGGS puts a held object in the player's group the same
  way). Built 2026-11-15: `sync/physics/BodyGroups.h`, `SetBodyGroup` (the filter info written under the world's write
  lock, then 77794), `docs/design/physics-sync.md`, "One simulator per pile".

## A rest needs its contacts (read in IDA on 1.7.104, 2026-11-15)

`hkpRigidBody::setMotionType` (60908) runs `hkpWorldOperationUtil::setRigidBodyMotionType` (61518).
Only a change to or from fixed takes the body out of its island and adds it again with the activation asked.
Keyframed to dynamic takes the short branch: the motion object is swapped (61519) and the entity's collision filter is
updated (`hkpWorld::updateCollisionFilterOnEntity`, 61321), which makes the agents its new quality type needs: a keyframed body has none with fixed
geometry. Those agents hold no contact points until a collide step runs on the body.

What 61321 does with the agents a body has (read 2026-12-11, IDA 1.7.104; 77794 reaches it through 77925, under the
world's write lock when `bUseWorldLock_HAVOK` is set, with a full check): it keeps each agent whose pair the filter
still allows at the same collision quality, contact points and all; it removes an agent whose pair the filter now
refuses, and replaces one whose quality changed with a new agent (no contact points); the broadphase is asked again,
and a pair the filter now allows gets a new agent too. So a group write that leaves the floor pair allowed keeps
the floor's contacts; only a quality change (as from keyframed to dynamic) or a pair newly allowed starts with none.

So a body keyframed, put at a pose, set dynamic and deactivated at once (60850) sleeps on a floor Havok has no
contact with (read). Inferred, not read in the contact solver: a character's push has a downward part (the capsule's
round end on the object's top edge), which the floor's contact normally cancels; without it the body sinks for one
step and the next throws it up. Measured: the velocities below.

Seen in the duo (`push_mixed`, the guest walking into a cheese wheel the host's rest had placed): the wheel left at
(366, -44, 100) units/s and rose 30 units in 10 of 13 pushes, once after a first frame at -250 down. Vanilla's and
the host's own left at (508, -67, -7) and rose 1 to 3, in 40 of 40. Ruled out by switching each off: `HavokStepFix`,
the collision classes. The two players' controllers read the same; the wheel's pose matched in both games to 0.05
degrees.

With rests left awake the guest's wheel left at (509, -67, -2) in 6 of 6. Left awake to settle, though, the game
that placed the rest simulates it, reports it moving, and both games take a pile for their own: it shook in both (82
turn-backs on a kettle), and with no fallback at all a pile never settled.

So `BodyBridge::Rest` (`BodyPrediction::PlaceRest`) puts a simulated body at its rest awake and still for one
physics step, which is the collide step that finds its contacts, and puts it to sleep the next frame
(`SleepBody`, `hkpEntity::deactivate` 60850, which keeps the agents). The keyframe round trip is left for a body a
hold keyframed, and for one that left its rest within that step: that one does not stay there by itself and is held
asleep as before.

A body already asleep within `kSameDistance` of the rest gets only the sleep step (`RestPlacer`). That step gives its
played group back too, as the glide and place steps do (2026-12-04): `SetClass(kNone)` rewrites its filter info and
calls `bhkWorldObject::UpdateCollisionFilter` (77794, read 2026-11-15) before `SleepBody` reaches 60850 (read). Before,
it stayed in the played group after its rest, as though another game's frames still moved it (seen in GameTests' plate
case in `physics_flows.cpp`, not in the duo).

## A pile sleeps together (read in IDA on 1.7.104, 2026-11-16)

`hkpEntity::deactivate` (60850) acts on the body's island, not the body: a split check pending on the island splits
it first (61513), so only bodies touching it stay together; then every entity in the island gets its motion's
deactivation counters (+0x25C, +0x26C) set and the island is marked inactive (`markIslandInactive`, 61523: clears
its active mark, queues it on the world's dirty island list). There is no sleeping one body among others.

So a rest put into a pile (`SleepBody`) sleeps the pile only when every body in it is dynamic, nearly still and not
one this game moves, plays or holds; otherwise it waits for Havok (`BodyPrediction::RestSlept`, 2 s at most).
Sleeping the island regardless froze the guest's own carried object, still for a moment in its hands against the
pile (it jumped 75 units).

### A jointed group is placed whole and asleep (measured on 1.7.104, 2026-12-18)

A container with a ragdoll model (MQ206's `DesecratedStormCloak`, CONT EBE06: 11 parts) is not held on a written pose
by its joints. After a place and its collide step, the guest's chain sat 0.4 to 0.9 degrees off the host's rest, and
steering it (`SteerGroup`) never closed that gap. With an exact pose required to sleep, the guest steered both corpses
in every frame (their parts' velocities were 20 times the gap toward the rest). The island stayed awake while the
host's slept, and the chain drifted up to 6 degrees.

Sleeping it near the rest instead (within 1 unit and 0.05 rad) left bones up to 2.5 degrees off. A place's collide
step could move the chain further, and steering brought it back to the edge of that tolerance. So a jointed group,
like a dead actor's ragdoll, gets its whole pose and its sleep in one step (`PlaceAsleep`). Within 2 s of the rest
(`kSettleMs`), a group the joints moved off the pose is placed asleep again (an island kept awake, say by a player
standing on it). After that it settles as it lies. Its own parts' settling does not count against the island's
stillness. A later flight wakes it by steering. A single body has no joints, so it still gets a collide step and is
steered until it is on the rest. Jointed means dead, or a loose group with more than one part (`JointedGroup`).
A living actor's ragdoll has many parts too, but a knocked-down copy is held where its owner lies until the owner
rises: placing it asleep broke fus-ro-dah-guest-hits-host (1c104b1c9).

Skyrim alone keeps the vision's corpses moving. Last motion in seconds after they appear (2026-12-18): 1019A9 and
1019DE 37.2 to 38.4 in three boots of one game and 37.8 on the host in a session, the others 0.9 to 36.4. Their island
woke at 38.9 s with no event on them, while Hakon and the dragon hit each other (MQ206 stage 35 at 29 s, 40 at 41 s, 42
at 55 s). In 13 of the 24 runs from 2026-12-18 to 21, 3 of the 11 passes among them, one to five of them were still
awake on the host 15 s into the end comparison, so it only notes a loose thing still moving on the host. Waiting instead
does not work: two runs still had them awake after 30 s.

A player sees the corpses snap to the host's rest during the vision's first seconds (the host's rests arrive over
about 2.5 s while its ragdolls settle). That is the same as a dead actor's ragdoll rest today.

A place can also wake a group's island-mate (measured over four vision rounds, eight corpses traced in both games). A
new rest for 1019DE placed it against 1019A9, which woke in the same frame. The island slept with 1019DE's place
0.7 s later, leaving 1019A9 asleep 2.35 degrees off its own rest. That is under the `moved` test's 2.9 degrees, so
nothing placed it again. Now a settled jointed group that is asleep and off its track's rest (0.5 units, 0.01 rad) is
placed again (`BodyTask::Repair`), up to `kRestRepairs` (3) times per rest, then left as it lies. It waits for the
island to sleep, so it never fights a woken island or a player standing on it. The bound covers two groups that keep
waking each other.

### A single body placed among touching copies is shoved (measured on 1.7.104, 2026-12-20)

`guest-push-mixed-like-vanilla` at 5b1ff32be (run 20261220-225502), host `drop_on_bottles` round 3 (trace
20261220-230407; times are the trace's ms). Every body rested on both games by 52905.

- Before its rest, the guest's copy of bottle 1 (34C5D) was steered every frame from the host's non-rest record (action
  30759). The touch held it 0.06 units and about 0.01 rad off the host's pose. It stayed awake there while the host's
  bottle slept.
- The rests reached the guest 50 to 90 ms apart, because the host had not tied them into one pile (`ReadyPiles` links
  only bodies it plays, by the contacts it reads). The places were bottle 2 at 53664, the cabbage at 53713 and bottle 1
  at 53755. At 53664 the asleep bottles 3 to 6 woke.
- Bottle 1 got `Place`, then `PlaceAsleep`, exactly on the host's rest. The island refused the sleep. Over 54078 to
  54268, under repeated `Sleep` writes, it was pushed +2.4 y and +4 z. It slept at 54925, 3.7 units from the host's.
- `carry_into_pile` round 3 (230058) shows the same after its rests arrived at 66796 (the bucket ended 5.5 off and
  bottle 64B3D 3.1).

Why only sleeps followed: after its one exact `PlaceAsleep`, a single loose body is `final` for that rest. From then
on, `KeepRest` tries only its sleep within `kSettleMs`, and a push from a neighbour it woke was never undone.

Now a final body pushed off its rest (beyond `SamePose`) is put back asleep once it lies still (`KeepRest`). Three
limits bound this:

- It happens only within the rest's own window, and a correction never restarts the window.
- At most `kRestCorrections` (2) corrections are made per rest.
- Never for a held or moving body, nor for a rest of another action.

A wake recovered while settled on the same rest stays under that window and count. Without this, a push outlasting
the window restarted the cycle every 1.5 s. Beside a body still moving, held or never sleeping, it ends as it was
pushed.

The GameTests fake models the contact. A place wakes the bodies the placed body touches. A body placed while a touching
body is awake off a placed pose (steered, moving, held or pushed) is pushed in the steps after. A touching body placed
and not moved since does not push.

### A guest's rock shoved after its window stays off (warehouse_traps_hurt_both, read 2026-12-21)

`warehouse_traps_hurt_both` failed 4 of 6 runs on 2026-12-21 with one or two fallen rocks asleep on both games 2 to
7 units and 1.6 to 7.2 degrees apart, a different rock each run. Each rock is one loose body; the host writes them
(two probe runs, every rock rested on both games). Read in the code, not seen live (both probes passed): a rock the
guest had put exactly on its rest and that had settled, shoved after its window on the guest alone (by the host's
second-spring rocks played there, or a capsule), was never put back. A settled body is read on the 1 s poll; the
first saw it moved, and the same-rest wake above kept the old window, so `KeepRest` only let it sleep and
was past its window. It settled where it lay, its anchor there, and nothing compared it to the rest
again. The host cannot keep such a push: it writes loose bodies, so a push there is new motion with a new rest.

Now the settled repair that puts a jointed group asleep off its rest back on it covers one loose body too
(`KeepRest`): asleep and beyond `SamePose` of the track's rest, it is placed asleep on it, at most `kRestRepairs`
(3) times a rest. A repair, like a correction, keeps the rest's window and its count, so beside a body that never
sleeps a rest gets at most its place, 2 corrections and 3 repairs. The fake's `selfSleep` lets Havok sleep a body
once a push with no write of ours ends.

### A rest granted while its own player pushes snaps the object back (push_mixed, 2026-12-21)

`guest-push-mixed-like-vanilla` 20261221-032028, round 3, the host walking: `RestPiles` sent the host's rest for a
barrel 1 s after staging, in the last frame before the walker's capsule reached it. The grant (action 344, writer
host) landed the next frame with the barrel already 15 units along. A granted rest resets the watch, so the body is
settling, and while settling `ObserveBody` took every touch for its own place's contact. The host's own push was never
recorded: `FollowRest` steered the barrel back against the push, then placed it on the rest (the 56-unit snap after
0.18 s). The guest never received a motion, so its copy, pushed natively, was put back on the rest too (251 units).

Now, on the game that wrote a loose rest, its player's push that moves the body off that rest is a touch even while
the rest settles, so it starts new motion. A viewer's touch while settling, and any touch on the rest, still count as
the rest's own contact. `RestPiles` needed no change: the frame it sent the rest was untouched and still.

### A guest's push as the host's rest arrives snaps the object back (push_mixed, 2026-12-21)

`guest-push-mixed-like-vanilla` 20261221-071704, round 1, the guest walking: the barrel sat on the host's staging
flight (action 188, 0.02 units from it on the guest). At +0.335 s the guest's player pushed it 8.2 units and sent a
touch against action 188; the host's own rest (action 191, same pose) landed first and refused it. On the next frame
(+0.353 s, barrel 14.6 units off the rest) the guest held action 191 as a settling rest written by the host, so the
`ownRest` exception above still ignored the guest's push. `FollowRest` steered it back at 200 u/s until it crossed
64 units, then placed it back on the rest (a 63.6-unit jump on the pusher's own game). The same race reached 38.4
units on object 1 (`64B3F`) in 20261221-045212 after the barrel had shifted it ahead of the player's capsule.

A distance cut from the rest cannot tell a real push from a stale touch: a push can exceed a small cap (38.4 units in
045212) while a short host placement can sit inside it. Instead, `Playback` remembers the 3D model whose untouched
read (or place) already sat on the track's pose (`ReachedRead`), kept across a new track or sample at the same pose
(`ReachedTrack`, 1 unit and 0.05 rad, cleared when the track moves elsewhere or the body unloads). While a rest
settles, any game whose current model has already reached that rest treats a touch that moves the body off it as
`BodyChange::Touch` (replacing `ownRest`). A touch on an unreached rest (a host placement not yet shown here), or
still on the rest, stays ignored.

A knock by a body this game moves is the same (`BodyChange::Spread`). 20261221-143758: the host pushed the barrel into
object 1 as object 1's own rest was granted; its motion was sent 0.32 s and 77 units late and the guest's copy ran after
it (363 units/s over ten frames, the owner's 283). 20261221-144848: the wheel in the guest's hand knocked another off a
settling rest, which steered it back at 200 u/s and placed it (a 22-unit step).

### A copy spread a still body's first push over the keepalive gap (push_mixed, 2026-12-21)

`guest-push-mixed-like-vanilla` 20261221-045209: in every round a copy's 10-frame peak ran 10-27% under its owner's.
A still body is sent only every 250 ms (`SendBody`); the first moving sample goes out at once, but the point before it
is that keepalive, 16-1145 ms older (most 100-560 ms). `BodyAt` interpolated the push's first step across that gap:
in 045233 the owner went from still to 507 u/s at 0.286 s, the copy crept at 54-85 u/s for about 130 ms and then
caught up (peak 290 against 339). Now a moving sample that follows a still point by more than a send interval (45 ms)
is played from that still pose one frame (16 ms) before it (`HoldStill`).

A push from a rest opens a new track instead, and its first point can arrive before it is due: 20261221-151756, the
guest's bucket, the point 8.5 units off the rest reached the host 0.13 s early. Before its first point, `BodyAt` plays
that point, so the copy crept there in six frames (170 u/s decaying), stalled until the next was due and then ramped
up: a 10-frame peak of 271 against its owner's 377. A still loose copy now waits where it is until a moving track's
first point is due (`AwaitFirstPoint`). The GameTests flow needs the host's delay learned from an earlier push, as
live; a guest whose packets take 5 frames each way still stalls for the claim's round trip (not seen live).

### A copy grabbed on another game falls until its hold shows (measured on 1.7.104, 2026-12-21)

Trace: `guest-push-mixed-like-vanilla` at 3f81fb344, host `pile_carry_release`, rounds 20261221-001421 and 001430
(the trace's ms below).

- The guest's copies of both wheels were steered from the host's record (action 37098, not resting). At 61911 the
  host's grip (action 37162) reached the guest. Its first held pose was due on the playback clock 130 ms later, at
  62042.
- `Bodies::OnItem` forgot the copy's record when the grip arrived. The held branch writes nothing before a shown
  pose. So the awake wheel had no write for 130 ms.
- Both copies were in our played group. `BodyGroups::Decide` passes played against played, so wheel 0 did not hold
  wheel 1 up. Wheel 1 fell freely: 6991.5 to 6986.9, reaching -75.9 units/s, which is Havok's gravity (about 686
  units/s²).
- The first held pose then put it back with `Sleep` (`SupportHold`). That is the "put to sleep while moving" the
  check counts, once per round. It comes from the grab, not the release.

Now another game's grip forgets the copy's record only once its hold plays here (`PlaysHold`: the holder's own grip,
or a shown pose). Until then, the record's steer keeps holding the copy up. The GameTests fake models the fall: a body
resting on another, awake with no write while both are played, falls at gravity.

## A reference follows its own node (read in IDA and measured on 1.7.104, 2026-12-18)

Each frame a dynamic body moves, the engine's node update also moves its reference:

```text
UpdateCellNode (66C180) > NiNode::UpdateTransformAndBounds > NiAVObject::UpdateWorldData
  bhkCollisionObject 78179 > 105CE50 > 78382: the node written from the body
    collision object +0x18 & 4 (kNotify): g_collisionNodeMoved (143337738) = 19826 (ours: UpdateFromCollisionNode),
    aChanged 1 position, 2 rotation, 3 both
      SetPosition (19790) and SetAngle (19786): AddChange CHANGE_REFR_MOVE (0x2), not recorded after the first
      a reference below its cell's land (-128) or water is moved back (SetStartingPosition, vtable+672)
```

- Single clutter has the notify flag too: the Dwemer spoons drew 16 and 5 of these during one fall (change_log stacks).
- Our `SetAngle` detour reports every call as a move, so a body moving itself looked placed each frame it turned. On
  the host that made each frame of a tumbling body a new rest (`Place`); MQ206's corpses streamed one rest a frame and
  the guest placed each.
- `FollowNode` (19826) marks its calls. The adapter reports `followed` (every mark came from it) and `followApart`
  (how far the reference ended from its node). `ReferencePlaced` counts a mark outside it, or a follow that left the
  reference more than 1 unit from its node (the rescue), as a placement. A script's `SetPosition` stays one.

## When an island sleeps (read in IDA on 1.7.104, 2026-11-16)

Havok sleeps an island in two steps. Read in IDA (names ours, from Havok 2010's; 62263 and 62314 read for their
calls and the stillness writes, the rest whole): each function below; measured with
the harness's `body_trace` (`sleep`: each body's counts, fastest speeds and island size) in a game with no session
and on the duo.

```text
each physics step, hkpContinuousSimulation__integrateIslands (61809), every active island:
  62260 (0x140B838A0; with constraints 62314 -> 62263) integrates its bodies and counts their stillness:
    motion+0x11 ++; every 4th step reference 0 is checked, every 16th reference 1
    a check: w of the reference = max(w, |v|^2 + min(r,1)^2 |w|^2)   (entity+0x25C, +0x26C)
             moved off it (the class's maxDistSqrd / maxRotSqrd)  -> reference reset here, w 0, its count 0
             else                                                -> its count + 1 (entity+0x162, +0x164, low 7 bits)
  the island's least max(count0, count1) over 5 -> markIslandInactive (61523): only queued (world+0x60)
then hkpWorldOperationUtil__cleanupDirtyIslands (61522) drains the queue:
  hkpWorldOperationUtil__deactivateIslandIfStill (61507)
    hkRigidMotionUtilCanDeactivateFinal (62264, 0x140B869C0): for every body
      (|v|^2 + min(r,1)^2 |w|^2) / 4 - 0.01  <=  w of its reference with the higher count
    all pass -> asleep, every velocity zeroed, the deactivation listeners (61778)
    one fails -> active again
```

- The last test is what keeps a moving body awake: a falling or carried body goes faster than it went at its last
  check. Under about 14 units/s it passes whatever its w (the 0.01).
- So a rocking body can sleep moving, at under twice the speed of its last check. Measured (duo, 2026-12-07): the host's
  copy of a let go wheel slept at 21 units/s, its check's fastest 32, and our steer woke it the next sample. A wheel
  sliding off the pile slept at 24 with counts 6 and 2. Check the counts when investigating a moving sleep.
  The collision checks' `slept_moving` counts only a sleep that was not Havok's own: a count of 5 or less, or a
  reference of HK_REAL_MAX (60850's). `pile_carry_release` `20261221-050206` and `-050247`: a let go wheel rocking
  at 21 and 23 units/s moved 0.07 and 0.3 units into Havok's sleep on counts 6, references 0.5 and 0.6.
- `hkpEntity::Activate` (60849) zeroes the counts only when it wakes a sleeping island. The let go
  (`DestroyMouseSprings` 40557) only activates. Measured in a game with no session: a wheel held still in the hand
  reaches 6 counts and Havok sleeps it there (an island of one, about 0.5 s); the let go wakes it, its counts start
  at 0, and it falls (26 and 28 units in two rounds).
- `hkpEntity::deactivate` (60850) writes HK_REAL_MAX into both w of every body in the island and queues it. That
  passes the last test whatever the bodies do, and stays until each body moves off its reference. 60850 queues the
  island straight away: the counts of the first step are never asked. Measured on the duo
  before 2026-11-16: the guest's wheel put at the host's rest read w 3.4e38, a vanilla one 0.03.

What froze a let go wheel (the playtest of 2026-11-16, then `pile_carry_release` on the duo):

```text
guest: its player knocks pile wheels (its own); one rests, its rest goes to the host
host:  puts the rest a step awake (BodyPrediction::PlaceRest), it settles about a unit: a move row back
guest: GuestWorldState applied the row -> PlaceAtHostRest keyframes the wheel, FreePlaced frees it asleep (60850)
       -> its whole island asleep, HK_REAL_MAX passing the last test: the wheel the player carried (47 units/s)
          or had just let go (falling at 90 units/s) beside it stopped dead in the air
```

Seen in the playtest's logs (a row for 1C0C8 at 02.195, the let go 1C0CA and its neighbour asleep 32 ms later, 25
units over the pile) and in the duo's traces (each of three sleeps of the carried wheel 30 ms after a pile wheel's
row). Fixed both ways (`docs/design/physics-sync.md`, "A rest's move row comes back"): our island sleeps
(`DeactivateIsland` in `bhkCollision.cpp`, for `SleepBody` and a free asleep) refuse an island with a body that is not
dynamic and still (`BodyPrediction::StillToSleep`: the counts 60850 skips; a body sliding at a steady speed would pass
the last test alone) and put each body's w back after 60850, so Havok's own last test has its say too; and the guest
skips the row of its own rest.

## A body landing on a sleeping pile (read in IDA on 1.7.104, 2026-11-22)

What vanilla does when a let go or dropped object comes down on clutter asleep. Names ours, from Havok 2010's; each
function below read whole and commented in the database (`docs/re/journal/1.7.104/agent-physics-piles-drop.tsv`).

```text
the falling body's AABB overlaps a pile body's (broadphase pair), and the filter (78553) lets the pair through
  hkpWorldAgentUtil::addAgent (62193, 0x140B7ED40)
    neither fixed, different islands -> hkpWorldOperationUtil::mergeIslands (61508)
      now, or queued as world operation 13 while the world is locked (world+0xF8)
      internalMergeTwoIslands (61509): the smaller island's entities, agents and constraints into the larger
        one active, one asleep -> internalActivateIsland (61506) on the sleeping one first
          the island to the world's active list, EVERY body's stillness counts zeroed (entity+0x162, +0x164)
          activation listeners (61777): FOIslandActivationListener 25849 -> OnActivated 25857 per body
            -> each reference's havok move (AddChange 0x4), its 3D under the DynamicNode
then the narrowphase agent is made in the merged island's track (+0x98)
```

- **A pile wakes whole, when the pair is made**: the merge is in `addAgent`, before the pair's narrowphase agent
  exists (read: the call order in 62193), so every body of the sleeping island is awake, and each of its references
  records a havok move, no later than the first contact. How long before (the broadphase AABB is larger than the
  shape) was not measured. Awake is not moved ("Woken still").
- **A pair the filter refuses never merges**: no agent, so no merge and no wake. A played body (our group,
  `BodyGroups`) coming down on loose objects nobody moves wakes none of them (read: `BodyGroups::Decide` and 78553; that it then passes through them is inferred, on the host
  it is steered onto its mover's frames anyway).
- **The merged island sleeps as one again** ("When an island sleeps"): `cleanupDirtyIslands` (61522) asks
  `deactivateIslandIfStill` (61507), and `hkRigidMotionUtilCanDeactivateFinal` (62264) fails at the first body still
  moving, so the pile stays awake until the dropped one is still too. Islands split again only on a split check
  (61513, from 60850 or the world's own).
- The let go itself (`PlayerCharacter::DestroyMouseSprings` 40557, read again): each spring's vfunc +0x150 takes it
  out of the world, then `hkpEntity::Activate` (60849) on its body under the world's write lock; nothing writes a
  velocity.

## What a body touches (read in IDA on 1.7.104, 2026-11-23)

`hkpWorldAgentUtil::addAgent` (62193) ends in `hkAgentNnMachine_CreateAgent` (64648, our name from Havok 2010's),
which makes the pair's agent entry (+0x18 and +0x20 its two collidables) and appends it to both bodies'
`hkpLinkedCollidable` collision entries: collidable +0x70 data, +0x78 count, 16 bytes each (agent entry, partner
collidable). From a rigid body that is +0x90 and +0x98 (its collidable sits at +0x20). So a body's entries are the
bodies whose AABBs overlap it and the filter (78553) let through: the pairs that merged its island, without the
small islands `cleanupDirtyIslands` (61522) merges that never touch. Not read: where an entry is removed. Used by
`BodyBridge::ReadTouching` (`TouchingOf`); an overlap is not a touch, so a paired body is taken only once it moves
(`PairedPoses`; measured on the duo 2026-11-23: a held bottle on Orgnar's bar paired with every bottle beside it).

A rest put awake on a body the game left asleep in a pose it cannot hold awake falls (measured 2026-11-23, the
Sleeping Giant's rack weapons on the guest). Why is inferred, not read: our island sleep (`DeactivateIsland`) skips the
body's own stillness, so it reports asleep, and Havok's last test (62264, "When an island sleeps") can wake the island
again. Such a rest (placed by the host's game: `BodyState::Placed`) is held there instead: keyframed, then 60908 without
activation (`HoldAt`), each update until read asleep there, since a moving neighbour refuses the island's sleep (ours:
`DeactivateIsland`; that this is the rack's case is inferred).

A mask on Orgnar's back snapped on the guest (a playtest, 2026-11-23): not reproduced. The scenario that stood for it
dropped a basket (`601A5`) that slid off him or was put inside his head, and its measurements are dropped. Read: an NPC's
capsule can be a rigid body (`bhkCharRigidBodyController` 79206), which a turn activates (62458: its angular velocity set when
it changes). Measured, Orgnar leaning on his bar: his copy's animated
bodies (motion 4) are 2 to 4 units higher in the chest, its feet and hands 5 to 13 off the host's; not tied to the mask.

## A body put into a capsule creeps out (read in IDA on 1.7.104, measured 2026-11-22)

`hkpCharacterProxy`'s push of the bodies in its manifold (62648, named `hkpCharacterProxy__updateRigidBodyInteractions`
in the database; from the proxy's integrate 62646, inside `Actor::ApplyMovement` 37356, every character step). Read
whole:

```text
each manifold contact whose body is not keyframed or fixed (motion type 4, 5)
  impulse = -0.9 * (the two's relative speed along the contact normal)
  contact distance < 0 (the body is inside the capsule)  -> + distance * (1 / timestep) * 0.4
  -> the object interaction callback (62654 -> 79133, ScaleObjectImpulse 78304)
  -> hkpEntity::Activate (60849), applyPointImpulse
```

- The second term needs no motion: a body overlapping a standing character's capsule is activated and pushed out
  every step until it is clear (read). Why vanilla did not show it in 20 rounds is inferred, not read: walked into,
  a body is moved by the first term before it overlaps.
- Measured on the duo (harness `activate_watch`): the guest's player, carrying, walked into a
  cheese wheel and shifted it 1.6 units; the host's rest of it was put back, into the capsule; 229 activations in 4 s,
  every one through that wheel from 62648, and the wheel crept out at 0.3 units/s with the six wheels touching it
  (their island never slept: `body_trace` read counts of 6 to 11 with the island marked asleep for a
  frame and awake the next; that 62264 is what refused each time is inferred from 61507's two branches, its return
  was not watched). 20 vanilla rounds: none.
- So nothing may put a body back where this game's own character has pushed it from: the fix is in who reports the
  shift (`docs/design/physics-sync.md`, "A drop onto a pile").

## A lying ragdoll's layer and group (read in IDA on 1.7.104 and in Skyrim.esm, 2026-11-21)

For piece 10 of `docs/design/one-simulator.md`; journal `docs/re/journal/1.7.104/agent-piece-10.tsv`.

```text
the ragdoll enters the world       AddRagdollHandler (42873) -> task 18 (QueueAddToWorld 36922)
                                   -> bhkWorld vfunc +0x1A8 (world, 3D, recurse, 1, group, 0)
                                   group: the actor's character controller's (its filter info's high 16 bits)
the actor is knocked down          KnockExplosion (39895): NiAVObject::SetCollisionLayer (77998) of the 3D to 32
the actor dies                     Actor::KillImpl (37896): the same call, 32
up again / resurrected             EndKnockState (39897), GetUpEndHandler (42880), ClearDeathState (37613): back to 8
```

So a body lying in its ragdoll is on layer 32 (`L_DEADBIP`) in its actor's own group (read). What layer 32 meets is
data, not code: Skyrim.esm's `COLL` records (read with a script from the game's Skyrim.esm):

```text
L_DEADBIP (32) meets   static, anim static, terrain, ground, trees, water, triggers, traps
                       clutter (4), weapon (5), props (10), small and large debris (19, 20)
                       other L_DEADBIP (another actor's: a different group)
                       projectiles, spells, the item picker (40), line of sight (41)
             not       L_BIPED (8), L_CHARCONTROLLER (30), L_BIPED_NO_CC (33)
L_BIPED (8) meets      the world only: no clutter, no weapons, no other bipeds
```

- A character never pushes a corpse with its capsule (30 against 32: no), in any game. The harness's floor probe
  (`GetBodyPose`, a layer-30 ray) still hit a corpse under a player's feet and read the player 30 to 40 units sunk
  (measured, 2026-11-21): it looks past actors' bodies now.
- A lying ragdoll pushes loose objects and other lying ragdolls, and is stopped by them. A copy's ragdoll does
  that in its own game too, where its owner's never touched them.
- `Actor::IsInRagdollState` (37491): true when `Actor+0xE8` bit 31 is set, when dead (vfunc 0x99) without flags2
  `0x10`, at knock state 1 to 5 or 7, or with flags1 bits 21-24 at 3; knock state 6 (getting up) alone does not make it
  true (read). The transform delta sink (37996) keeps the actor on its ragdoll's root only while it is true.

Not read: Havok's constraint solver for a ragdoll's joints; what `hkbRagdollDriver::driveToPose` does for a dead
actor's bodies each update (the owner's ragdoll sleeps under it, so it does not wake them: measured, 2026-11-12).

## A translating reference (read in IDA on 1.7.104, 2026-11-21)

Papyrus `TranslateTo` / `SplineTranslateTo` (56237) give the reference an `ExtraRefrPath` (extra 161), mark change
`0x80000000` and add its handle to its cell's list (`TESObjectCELL::AddTranslateObject` 19417). `TESObjectCELL__UpdateTranslatingRefs` (18898)
walks that list for each attached cell every frame: `ExtraRefrPath__Advance` (12810) by this game's frame seconds,
then `SetPosition`, `SetAngle`. That is all that moves a critter (`critterMoth`, `Critter.psc`): the game whose VM
ran the script moves it, on its own clock; no other game is told. `Critter.psc` also places two landing markers for
itself (`PlaceAtMe(LandingMarkerForm)`: Skyrim.esm's `C2D47` for 13 critters, `22201` for one) and moves them with
`SetPosition`.

In a session the host's change log records each of those `SetPosition` moves, so a host critter's move row goes to
the guests every frame of its path, reliable, and is what moves its guest copy (Josh's playtest, 2026-11-26: four
fish, about 60 rows a second each). Both games log live moves at debug since 2026-11-27 (`WorldStateLog::LogLive`).
Relaying the path itself (the `TranslateTo` call, run on each game's clock) would send one row per path instead:
`docs/ideas.md`.

The harness tells a critter by its script: the VM's `FindBoundObject` (104792, vfunc 0x1C) visits the handle's bound
objects (104880) and, unless asked for an exact match, walks each one's class up its parents (104912), so a lookup of
`Critter` finds `critterMoth` (read).

Change flag `0x8000000` is `CHANGE_REFR_LEVELED_INVENTORY`: `InventoryChanges__AddLeveledEntries` (16128) sets it
when a leveled list's roll is added to a reference's inventory. Each game rolls its own.

## A revived player's ragdoll stays in the world (read and measured, 2026-11-22)

Measured (fresh duos; a plain `player.kill` does it, no kill move needed): a living player has no ragdoll instance
(0 bodies). After a death and our revive, its 18 bodies are in the world, dynamic (motions 2/3), the driver's
rigid-body controller on (output track 4 at 1.0, track 8 at 1.0 with no bone above 1), and every bone under
`NPC Root` on the bodies. After `coc Riverwood` the actor stood at (17226, -47203, -128) and `NPC COM` at
(-168, 1706, 2125) by the bodies: bugs.md's "pelvis 2,100 above its feet", 48,000 units off in x/y too.
For comparison: a living NPC (the host's Lydia) has the same tracks, but her ragdoll is out of the world and her
driver's controllers are off; the host's player after a knockdown and vanilla get-up has no ragdoll instance at all.

Read in IDA (1.7.104):

```
each frame (job table, actor-movement.md "Where a copy's step falls in the frame")
  Job_Actor_animation  graph update 63587: 63564 (a world, its ragdoll's first body in one)
                         -> GraphPhysicsStepListener::AddGraph 63761 (static listener 385965)
  Job_VM_update        our World::Update
  Job_Cell_animations  bhkWorld::Step
    listener prePhysics  -> UpdateRagdollPrePhysics 63562: every body not in the world added (hkpWorld_AddEntity 61304),
                            then hkbRagdollDriver::driveToPose 58291: powered (+0xC7) = track 6 on,
                            rigid body (+0xC8) = track 4 on; with one on, a body not marked keyframed
                            (track 8 > 1 or track 9) is set dynamic
    listener postPhysics -> UpdateRagdollPostPhysics 63563 -> hkbRagdollDriver::postPhysics 58293:
                            a controller on -> the skeleton takes the ragdoll's pose (58311)
                            the list is cleared after each step
```

- So a graph runs the ragdoll passes in a frame only if its ragdoll was in the world at its update, and a pass
  then puts back any body that left the world since.
- Our revive (`PlayerCharacter::Revive`, from `World::Update`) took the ragdoll out with
  `RemoveRagdollFromWorld` 63622 between the listing and the step. Measured with the harness's `ragdoll_adds`
  (watches on the add visitor 32953 and on 63562, each counting a call only if the player's ragdoll was out of the
  world before it and in after; rerun 2026-11-22 after the review fixed 63562's detour to pass its two floats):
  with that removal in the revive, the only visitor add was the death's (`KillImpl`), and exactly one 63562 pass put
  the ragdoll back, at the revive. The same direct removal from the harness's poll (`HookMainLoop`, the frame's start,
  outside the window) stayed out: 0 bodies in the world, no re-add.
- Vanilla ends a ragdoll from the task pool (`TaskQueueInterface::Push` 36993): the graph's `RemoveRagdoll`
  event (`RemoveRagdollHandler` 42877) queues `QueueRemoveFromWorld` 36924 on the 3D (or removes at once when
  `ShouldUseTaskQueue` 39033 says no, 77864; no motion type change), and `GetUpEnd` queues task 14,
  `AIProcess::EndKnockState` 39897 (every graph's ragdoll out, the 3D keyframed on layer 8, knock state 0). 39897
  returns at once with knock state 0, which `Resurrect` already set, so a revive cannot use it.
- So the revive no longer takes it out itself: `DeathService` asks `IPlayerBridge::EndPlayerRagdoll`, which queues
  36924 on the 3D (`QueueRagdollOutOfWorld`), as `RemoveRagdollHandler` does. Measured after the fix:
  `revived-guest-stands-after-travel` stands in Riverwood; `kill-moves-cross` then `host-rides-horse` passes.
  That the task pool drains outside the listing-to-step window is inferred from vanilla's get-up and those runs.
- A queued task runs at once (36993) only while `gEnableTaskPoolThread` (381120) is off: `TESDataHandler::ClearData`
  (13754, before a load) saves, clears and restores it, and the quit teardown (36551) clears it for good. A revive
  runs from our update after the respawn's arrival, never inside either (read in IDA).
- Driver layout: CommonLibSSE-NG `hkbRagdollDriver` (from activeragdoll); the output tracks are
  `hkbGeneratorOutputTracks` in `Havok/BShkbAnimationGraph.h`.

## A graph's ragdoll passes (1.7.104, 2026-12-07)

Read:

```text
graph update 63587, its ragdoll in a world (63564) and +0x243 clear (LoadState sets it)
  58290                     the driver's controller (+0xC7, +0xC8) and pose (+0xCA, +0xCB) flags cleared
  AddGraph 63761            onto the one listener (385965)
  bhkWorldM 77924           the listener among the world's step listeners, once
each Havok step
  prePhysics 63551          -> 63562 on each listed graph -> driveToPose 58291 or driveWithoutAnimation 58292
  postPhysics 63552         -> 63563 on each -> 58293 -> 58311: the skeleton from the ragdoll; then the list emptied
```

- Nothing else lists a graph. In a frame without its 63587 its bodies are not driven and its skeleton stays, while
  Havok moves the bodies.
- Measured (`knockdown-front-and-back`, 78 traces): a copy with none of its owner's updates due kept its 18 bones still
  while its bodies moved in 1,342 frames, 4% of its ragdoll's (the host's own Lydia: 10), and moved double in the next.
  With the graph listed in those frames by 63587's own block: 0 of 3,507.
- prePhysics passes its second float unchanged to 58291 and 58292 (read). That it is the step's time is inferred.

### One loose body ends exactly on its rest (measured on 1.7.104, 2026-12-18)

A rest for one loose body (clutter, MQ206's bloody skull MSTT 3E6A1) was placed for its collide step and then
steered for as long as it was off the pose (`SamePose`: 0.5 units, 0.01 rad). A contact that held it about 1 degree
turned kept it steered at about 33 writes a second for good (elder-scroll, 14 s until the end comparison), and the
Bannered Mare's guest kept eight such host rests steered every frame, with 23 neighbours in their islands awake.
A body slept inside `SamePose` (0.36 degrees) could still fail the comparison's node pose (0.01 a matrix element).

dc4d621a2's `RestPlacer` glided for 500 ms, placed once, then held the reference exactly at the rest (keyframed,
freed asleep) until it read asleep there or 2 s passed. `FollowRest` now does the same for one loose body
(`SingleBody`): placed (its collide step), steered within `kSettleMs`, then one `PlaceAsleep` at the exact rest
when it is within `SamePose` or the window ends. From that place only its sleep is tried, for `kSettleMs` counted
from it (an island that refuses the sleep), never a second place. A new rest, a new model or a real move from
`Settled` (the `moved` path, which a guest's own push turns into a request to the host) starts it again.

`SamePose` and the comparison can still disagree on: a single body a contact moves after its one place while its
island refuses the sleep for 2 s; a jointed group left as it lies after its window and its three repairs; a living
knocked-down ragdoll, slept within `SamePose` (it is not compared by node pose).

### A ragdoll is driven in every Havok step

- Read: with the output's rigid body track on (4, driver `+0xC8`), 58291 calls
  `hkaRagdollRigidBodyController_driveToPose` (64100, our name), which calls
  `hkaKeyFrameHierarchyUtility_applyKeyFrame` (65268, our name). That 65268 pulls each body toward this game's own
  animation pose is from its caller and Havok's reference: 65268 itself is not read.
- Measured (2026-12-06): most game frames made two calls of 58291, back to back. Lying, the driver was powered.
  Getting up (knock state 6), its rigid body controller was on. A copy steered in the first step only turned back 6 to
  8 times a second, 1.3 units either way, against its owner's 3 or 4.
- So a steer of a copy's ragdoll has to hold in every step of the frame, moved on by the steps' time.

### The get-up's first frame

- Measured (owners and copies, 2026-12-07): in the frame the knock state goes 5 to 6 the skeleton is drawn turned about
  its pelvis, for that frame only. Bones move up to 17 units, its shape under 1.6, the 3D root not at all. The turn is
  19 to 24 degrees after a push from behind and 1 to 4 after others, on a copy more or less than on its owner.
- The powered track goes 1 to 0 and the rigid body track 0 to 1 in that frame, so 58311's blend does not run.
- Inferred: the pose is drawn with the worldFromModel that `hkbGetUpModifier`'s first modify (59766) just rewrote.

### A killed actor's fall is claimed with the kill (read in IDA and measured on 1.7.104, 2026-12-18)

`Actor::KillImpl` (37896) does the whole death in one call: it sends `ActorKill::Event` (38338), starts the ragdoll
(37186, or the death action) and sets the life state. It returns early for a deferred kill, a dead actor or an essential
one. So the owner first knows of a death when that call returns, and the ragdoll flies from then on.

The owner's claim on the body needs the host to know the actor is dead. That used to wait for the actor's record, read
every 100 ms. In `ragdoll-lies-as-host` (3 of 3 failed) the copy's first goal was the owner's body 54 and 129 ms into its
fall in the two runs where it matched one exactly. The copy, still standing, was 62 to 85 units behind, so it was placed.
A place moves the bodies, and the skeleton was drawn on them one frame later: 73 to 87 units between body and bone.

Now `ActorCopies::RecordDeath` notes the actor after 37896, `Copies::Capture` reads the actors at once instead of at the
next 100 ms, and `Bodies` claims the fall in the same pass. The reliable channel keeps the two in order. The 100 ms read
stays for a death that did not come through 37896.

What reacts to a record turning dead has its facts. The report is a full read made after 37896 returned, so it has the
emptied hands, the dropped weapon and the death items. The killer comes from `ActorKill::Event`, sent inside 37896: the
host holds that credit until the record is dead (`Combat::Update`) and sends it right after the record, as before.

A copy whose ragdoll still starts late takes up the flight over 0.2 s (`TakeUp`, from dc4d621a2's `RagdollStart`).
`SteerGroup` already limited how fast a distance is closed, but turned a limb onto its goal within 50 ms. 64 units or more
behind, it is still placed, as dc4d621a2 did.

### A thrown body crosses an outdoor cell border (measured on the duo, 2026-12-20)

`ragdoll-lies-as-host-hillside`, 3 of 3: a killed bandit slid down the slope over y -69632, the border of two outdoor
cells. Its reference follows its first body, and its cell changed in the frame the body crossed. The body rules wanted
the cell of the last sample, so the host refused every sample after the border and the rest itself. After 2 s without
one it closed the flight on the last pose before the border: the corpse lay 126 to 190 units apart on the two games.

A step between two neighbouring outdoor cells now counts as motion (`Adjoins`, the rule a walking actor already had).
The interpolated root names its cell by its position. A far cell or a room is still refused.

Tests: GameTests "A body thrown over an outdoor cell border lies where its owner's does" (`ragdoll_motion_flows.cpp`);
UnitTests "A moving body may step into the next outdoor cell, never into a far one or a room".

## A thrown actor gets up where it lay (2026-12-20)

A fall has its own stream, so the actor's walk track stays where the fall began. The owner's next walk message follows
its get-up by a few frames. In those frames the copy was placed back at the start of the fall, 172 and 400 units away in
two recorded knockdowns of Lydia, and the skeleton jumped 75 and 412 units. The stand notice carries the root where the
owner stands, and the copy's walk track now starts there.

While the owner rises, its reference falls to the floor through its character controller and its bones stay on the
ragdoll. The copy's reference stays at the height where its rise began: 3 to 6 units up on a flat floor, 65 when she lay
off a ledge. Placing it (`SetPosition`) before it stood carried the bodies and bones as far down for up to three frames,
in all 23 recorded get-ups. A copy within 16 units of its owner's spot is now placed when its knock state clears. One frame
later was too late: its pose stood on the raised reference, 64 units up, for that frame. One whose owner is elsewhere is
placed at once.

Until then it is driven like a standing copy, so it turns with its owner. It was held still at first: a copy whose get-up
ran longer than its owner's kept its old facing for up to 6 s (2026-12-31, Lydia turned 90 times, 10 of them wrong for
5 s).

Tests: GameTests "A thrown actor's copy gets up where its owner does, never back where the fall began" and "A copy still
getting up is not placed until it stands, so its body never sinks". UnitTests "A copy still getting up where its owner
stands turns with it and is not placed".

## A graph whose holder is not an actor (2026-12-11, IDA 1.7.104, read)

`BShkbAnimationGraph`'s constructor (63555) stores its holder at +0x210. The holder is the actor from 37979, the
reference from `TESObjectREFR::ConstructAnimationGraph` (20108) and 40753, and null from
`SimpleAnimationGraphManagerHolder` (32973) and `WeaponAnimationGraphManagerHolder` (32989). The graph's ragdoll step
(63562), which calls the driver's 58291 and 58292, tests only the physics world (+0x238) and the ragdoll track's
weight, never the holder. That a loaded Long Bow's graph reached the driver (the crash of 2026-10-28) was measured
then, not read here.

## When a havok move is recorded (2026-12-11, IDA 1.7.104, read)

`hkpRigidBody::OnActivated` (25857) records the move (`AddChange` 0x4) only when its flag argument is set and the
reference is not an actor or the actor is in its ragdoll state (`Actor::IsInRagdollState`). It runs when an island
wakes (25849), an entity is added and a motion type is set: nothing records a move while an awake body goes on
moving. Other callers of `AddChange(4)` read: `AIProcess::KnockParalyze` (39894, before it adds the ragdoll) and
`Actor::PotentiallyFixRagdollState` (37359); by search also `Actor::KillImpl`, `Actor::KillDying`,
`PlayerCharacter::StartGrabObject` and the script `SetMotionType` functor. Which of these a revived player's next
ragdoll or a lying actor's get-up passes was not read.

## Script motion and saved bodies (Steam 1.7.104, read 2026-12-12)

The November observations above used the old reference rows. Physics now owns the sole 56332 hook.
At `0x140a49210`, 56232 accepts 1–4 and 6. With 3D present, 56332 calls recursive, unforced
`NiAVObject::SetMotionType` at `0x140a51861` and records the Havok change at `0x140a51871`.

* On unload 35570 calls 35715 at `0x140616633`. The location writer calls 19534 at `0x140621010`.
  19533/19536 count bodies, and the 77883 walk visits 19537 for each collision. In the detailed format
  (group flag 4), the per-body status byte written at `0x1402e2433` has bit 1 set for a keyframed
  body (motion 4, wrapper flag 0x200 clear, test at `0x1402e240c`).
* 523922 queues the saved data through 35587 at `0x140621895`. The matching Havok reader 19535
  initializes motion on the 3D at `0x1402e1ad3`. Its per-body reader 19538 reads status at
  `0x1402e26c7`, tests bit 1 at `0x1402e26d8` and sets motion 4 at `0x1402e26e5`.
  This explains how keyframing can survive without another script call. I did not trace dispatch
  from the queued blob. These fields do not encode the original type and activation arguments.

Let Skyrim restore the host. Forward the script command to guests for that host model only.
Expire it on observed unload or replacement, without forcing a different type onto a loaded guest.
A model pointer reused between observations can mask replacement. Check WarehouseTraps before and
after a host reload, with a guest still in the cell and with a fresh join.

## A saved body's pose and a hanging chain after a load (Steam 1.7.104, read 2026-12-18)

The per-body reader 19538 (`0x1402e2520`) restores more than the status byte. Unless the status says to take
the reference's own transform (group bit 2), it reads the body's saved position (12 bytes) and rotation
quaternion (16 bytes). When that position lies within 4096 units of the reference, it sets them on the rigid
body (vfuncs 432 and 424, the position scaled by 0.0142875). Status bit 1 still makes the body keyframed, and
flag 1 means its linear and angular velocities follow. So a load puts each body of a reference with a havok
change (`CHANGE_REFR_HAVOK_MOVE`, written by 19534 and 19537 per body, queued by 523922 through 35587, read by
19535) back at its saved pose. A reference without that change gets its bodies from the model.

Seen with the hanging plant C9FE7 (FLOR 38B0C, trace `20261218-063508-plant`): a keyframed root, b_Upper and
b_Lower. After the guest loaded the host's image, the chain was asleep at the guest's own pose, 2.2 units from the
host's. Two later loads of the same image kept each game's own pose (b_Lower x: host -611.89, guest -614.07 then
-614.10). The guest has no track for it, so nothing asks.

Read again on 2026-12-20 (`20261220-121356-names-in-every-case-suite`, the scenario with the plant read at every
checkpoint). `world_state` lists three bodies: b_Neck (motion 5, fixed), b_Upper (2) and b_Lower (3). On the
party's first arrival the host's game held a rest for it (writer the host, action 609) and the guest's bodies lay
on the host's pose (b_Lower x -611.89 against -611.88). The host's game dropped that rest within a second and the
guest kept it until it left the session. After each of the guest's three later arrivals (a rejoin, the party's
load, a restarted game) the guest had no track, no write of ours and `moved` false, and its b_Lower lay 1.88, 2.36
and 1.85 units from the host's (x -613.71, -614.12, -613.67). So the distance changes from load to load, on both
sides of 2 units.

Open:
- Whether the host's image has a havok change for C9FE7. It most likely does not, since a saved pose would have
  matched. We have no reader for an ESS change form to confirm it.
- Why two games build the same chain from one model and settle it 2.2 units apart.
- Parked (decision-small-details.md): an arrival exchange that would put such bodies on the host's pose. The
  guest lists a shared cell's sleeping loose bodies, the host answers those its own game has elsewhere: one
  request of about 6.8 KB for the Bannered Mare's 247 (positions exact, rotations in 47 bits within 1.5e-4 rad;
  a pose hash flagged 71 to 86 of the 247 as different against 13 real). Built and tested offline on
  `agent/suite-two-arrival-wip` (51b5ff9df), not merged: nobody sees a chain 2 units off, clutter 0.3 units off, both
  asleep, neither ever moved. The end comparison checks that a loose thing is there and lies within half a metre
  (`LOOSE_APART`), however it leans.

## Worker velocity writes (Steam 1.7.104, read 2026-12-12)

77851 takes the world write lock when `bUseWorldLock_HAVOK` is enabled (`0x14104ad52`), invokes
pre-physics listeners at `0x14104b01b` and unlocks at `0x14104b3cd`. 63551 takes a graph-list read
lock at `0x140bc986d` and calls 63562 at `0x140bc98a5`. The driver calls are at `0x140bca9ee`
and `0x140bcaa96`. After the driver, `Driven` uses Skyrim's 78089/78090 setters with their own
conditional world write entry and exit (`0x141058dea`/`0x141058e1d` and `0x141058eba`/`0x141058eed`).
The graph lock alone gives no world write protection. No additional plugin lock spans the driver.

## Items the loaded image created (Steam 1.7.104, read 2026-12-18)

- A loose item a save made before the party (a Dwemer spoon knocked off a table, FF000F87 in LateAfterElderKnowledge)
  has an FF form number and no party drop row, so neither game had a name for it. Each game moved it alone.
- Every game loads the same image, so the same FF number names the same item there. After each world replacement and
  at the host's first start, `NameImageReferences` walks the form table (`gFormMap` 400507 under `gFormMapLock`
  400517 for read, as `LookupFormByID` 14617 reads it) and names each FF item reference no drop holds
  `ImageId(form)` = `0xFF800000'<form>`. The key is (form, handle), so a later reference reusing the number does
  not inherit the name (`ResolveDrop` checks the handle). A quest-aliased reference keeps its quest and alias name.
  A party drop's own binding replaces the image's name for the same reference, never the reverse.
- A game that joined later loaded a newer image. Names the host's image never had are refused by the host
  (`HostAuthorityTests "[image]"`).
- Physics takes these names as placed bodies (`PlacedBody` admits `ImageSubject`): a spoon the guest's own physics
  knocks asks the host and returns to the host's rest (`GameTests "[physics][image]"`).
- An item dropped or placed while the party plays has its drop's name (`DropId`, `0xFF000000'<action>`), and physics
  takes that too (`SessionDrop`). Until 2026-12-18 it did not: each game had the item where it first fell, and a
  later push, carry-over or move by the host stayed in one game (guest-holds-into-npc, guest-push-mixed-like-vanilla:
  the host streamed no body sample for it). `GameTests "[physics][drops]"`.


## A standing copy in a resting body's island (Steam 1.7.104, read 2026-12-21)

- **Read in IDA:** `hkpCharacterRigidBody::ctor` (`62447`, `0x140b985e0`) constructs an NPC/copy's
  `bhkCharRigidBodyController` rigid body with `m_motionType = 7` (`kCharacter`, `0x140b986bd`) and
  `m_qualityType = 8` (`0x140b986c5`). The local player (`0x14`) uses `bhkCharProxyController` (a phantom, not a
  rigid body in a simulation island).
- **Havok's own sleep test:** `hkpWorldOperationUtil::deactivateIslandIfStill` (`61507`, `0x140b5ed40`) calls
  `hkRigidMotionUtilCanDeactivateFinal` (`62264`, `0x140b869c0`), which tests each entity's speed and angular speed
  against its deactivation reference without checking `IsDynamic()`: a still `kCharacter` body sleeps with its island.
- **Waking after sleep (read in IDA):** on a walk, `bhkCharRigidBodyController::ApplyVelocity` (`79201`) calls
  `SetLinearVelocityImpl` (`79198`) -> `hkpCharacterRigidBody::setLinearVelocity` (`62456`, `0x140b99710`), which
  calls `hkpEntity::Activate` (`60849`, `0x140b99776`) whenever the wanted velocity differs from the body's current
  velocity (`+0x230`), then writes the motion's velocity (`+0x80`). Turns do the same through `79206` -> `62458` ->
  `60849`. `60849` zeroes both deactivation counters (`+0x162`, `+0x164`) and marks the island active (`61525`), so
  `DeactivateIsland` preserving `fastest` across `60850` leaves a sleeping copy waking and walking at once.
- **Measured (`drop_on_bottles`, `20261221-072551`, object 4 `FF000889`/`FF000DC0`):** the host caught bottle 4
  mid-rock on its side at `[-200.65, 2005.49, 6987.63]` (`0.32` units higher than its gravity valley). On the guest,
  the bottle island held 6 bodies against the host's 5 (jumping `3 -> 4` when the host arrived 29 units away; `+1`
  flipped host↔guest with the walker in all 6 rounds). `PlaceAsleep` and both `KeepRest` places left the island
  awake even when all 5 bottles were still (`v <= 0.3, w <= 0.07`), so gravity rolled bottle 4 `2.6` units off to its
  valley before Havok slept the island. That the `+1` body in the guest's island is the host copy's `kCharacter`
  body is **inferred, not directly seen** (`body_trace` records the island's entity count, not its other entity
  pointers).
- **Fix:** `DeactivateIsland` passes `pOther->motionType` to `StillToSleep` (`Code/sync/physics/rules/Playback.cpp`),
  which now accepts a still `kCharacter` (`7`) body under the same speed and turn limits while still refusing
  `kKeyframed` (`4`), `kFixed` (`5`) and any moving body.

### A copy lower than its owner never stood still (2026-12-23)

- A guest's bucket trembled on its rest for 38 s in a pile the host's player had walked into and stood beside
  (`carry_into_pile`). The host's player stood 1.75 units above where its copy did (6976.35 and 6974.60), 0.02 aside.
- `CopyTranslation` counted height in the gap of a standing copy (0.5 units), so the copy stepped every frame.
  `CharacterStep` (78275) drops a step's height on the ground, so the gap never closed.
- Seen with `who_wakes` in four trials: each time the pile's island slept, the copy's controller marked it active again
  (78275 -> 79201 -> 62456 -> 60849 -> 61525), 3 to 101 times in 2 s. Awake, the bucket creeps off its rest and is put
  back, for as long as the copy stands there.
- `SameFloor` now decides it, as it does for the feet: under 0.5 units aside and 4 of height makes no step. A gap of
  height alone from 4 units on still steps: a copy in water (state 5) keeps the height of its step.
- Only an owner on the ground (state 0) is walked to. One in the air, swimming or flying has its copy placed.

### A rest that only holds asleep, beside a moving copy (2026-12-23)

Read in the 1.7.104 executable (disassembly):

```
our Sleep write: 60850 clears the island's activeMark (+0x32 bits 2-3) and queues it (61523)
before the queue is drained, a controller's velocity differs from its body's:
  62456 / 62458 -> 60849 -> 61525 sets activeMark again; only that body's counts are zeroed
61522 drains: marked active and still in the active list -> nothing to do, the island goes on
```

- So `IsActive` reads false from our write until the next step although the island never slept. A trace taken after our
  pass shows such a body asleep and moving.
- Measured (`push_mixed` `20261223-001152`, the guest's bucket, an island of 2): the host slept it alone, leaning on a
  pose that does not hold awake. The host's player is a phantom there and in no island; its copy on the guest is a
  rigid body. The bucket was placed at 4.12, 4.39 and 4.67 s, each time after it had crept 0.2 units. Then the two
  corrections were spent: it tipped over at a speed 7.6 times its lean a second and lay 6.8 units off, still but awake.
  The trace reads asleep until 6.13 s, the end of the 2 s window: those are our own writes.
- **Inferred:** that the second body is the host player's copy (the trace records no copy here). In the last 60
  `push_mixed` traces this is the one shared island that stayed awake, and the one with the host's player beside it
  (26 to 30 units, still drifting 0.2 units/s). The four others slept, that player at rest 387 units or more away.
- **Fix:** `CreepsOff` tells such a creep (moving, but slower than `InMotion`, less than 1 unit and 0.05 rad off) from a
  shove. `KeepRest` undoes it whatever the count of corrections, and each one starts the window again, so the body is
  watched until it stays or its island sleeps. A contact that holds a body still off its rest is not a creep.
- **Left:** below about 28 frames a second a creep can pass `InMotion` between two frames and is then a shove. A body
  woken after its window has closed is put back once its island sleeps, as before.

## A host body jittering on a dropped rest (2026-12-21)

- **Measured (`carry_into_pile`, `20261221-161239`, host island 13, 13 objects):** with zero mod writes on the pile
  and the nearest player `75.8` units away (`t = 24.15..24.55 s`), object 0's Havok sleep counter climbed `0 -> 6`
  over ~20 frames (~0.35 s), slept the 13-body island for 1 frame, then re-activated all 13 bodies on the next frame
  with `0.2..3.96 u/s` and `0.02..0.34 rad/s` while every body stayed within `0.225` units and `0.009` rad of its rest.
  Milder repeats in `20261221-045632` (`d <= 0.051 u, ang <= 0.004 rad`) and `20261221-072048` (`d <= 0.040 u, ang <= 0.011 rad`).
- **Two paths that turned jitter into tracks after `DropRest`:**
  1. `PlanBody` switched `moved` from `!SamePose(aAnchor, sample, 1.f, 0.05f)` (while `resting`) to
     `InMotion(sample) || !SamePose(aAnchor, sample)` (`2 u/s` or `0.1 rad/s`) once `apTrack` was null, opening 91
     bogus `Wake` flights across 7 objects in `161239` (and claiming the kettle at `0.021 u` in `155838` `11343` before
     the guest's bucket reached it).
  2. When island 13 blinked asleep (`aw=0`), `19826` (`followNode`) synced `0.01..0.02 u` of jitter to the reference
     (`read.changed = read.placed = read.followed = true`), hitting `ObserveBody`'s `newObject && changed && !awake`
     branch (`24990`, `25642`, `26100`, `26361`) and restarting 2 s sleep-write loops on both games.
- **Latency check (61 genuine `>= 5 u` moves across 12 `push_mixed` and `carry_into_pile` traces):** median gap
  between `InMotion` and crossing `1.0 u` or `0.05 rad` is `32.9 ms` (1-2 frames); player pushes (`Touch`) bypass
  `moved` when not settling, and untracked `Spread` contacts with a body this game actively moves keep `InMotion`.
- **Fix:** `PlanBody` requires `!SamePose(aAnchor, sample, 1.f, 0.05f)` for `Wake` even without a track, passes
  `fresh = body.anchor.id != id` (`DropRest` refreshes `body.anchor.tick = aNow`), and `ObserveBody` requires
  `!aRead.followed` on the new-asleep `Place` branch. `GameTests "[woken-still]"`, `UnitTests "[woken-still]"`.

## The push behind the gap rule

`push_mixed` 20261221-045233: the first moving sample followed a still keepalive by 234 ms. The copy spread the push's first
step over that gap (54 to 85 u/s, then catching up). Its peak over 10 frames was 290 u/s against the owner's 339.
