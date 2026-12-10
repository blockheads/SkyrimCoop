# Movement

Where an actor is and how it gets there, as the games that do not own it see it: its place, facing and pace, on the
ground, in the air and in water.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. What its body
plays while it moves is animation's, a ragdoll physics', a rider mounts', the party's trips travel's.

- **R1. An actor is where its owner has it, and gets there the same way.** Its place, facing and the floor it stands
  on; the same path at the same pace, walking, running, sneaking, swimming; a jump or a fall rises and falls once.
  Standing still, it stands still.
- **R2. Smoothly.** An actor moving steadily is seen moving steadily, a little further with every frame, whatever
  the two games' frame rates. A poor connection only makes it later: it never steps back, stalls and then jumps, or
  shakes.
- **R3. An actor moved at once is there at once.** Through a door, by fast travel, a script or a respawn: on every
  game it stands at its new place, never seen crossing the distance, and nothing takes it back.
- **R4. It is in the way where its owner's is.** An actor that blocks and pushes does so on every game; one Skyrim
  lets others pass through (seated, at its furniture) is passed through on every game.

Checked by: `GameTests "[copy-clock]"`, `"[copy-step]"`, `UnitTests "[copy-clock]"`, `"[copy-step]"`; by
requirement: R1 `[physics][copy-step]` (a player standing still), `[copy-clock][copy-step]` (the jump), on the duo
`copy-strafes-with-host`, `copy-jumps-smoothly-guest`, `copy-leaves-water-with-owner`, `dive-client-player`,
`copy_leaves_furniture_steady`; R2 `[copy-clock]`, `[copy-clock][net]`, `UnitTests "[copy-correction]"`, on the duo
`copy-strafes-with-host`, and no duo scenario for a poor connection; R3 `[travel][copy-step]`, on the duo
`copies_keep_place_on_arrival`, `teleport-keeps-copies`; R4 `[copies][copy-step]`, on the duo
`copy_leaves_furniture_steady`, `guest-holds-into-npc`. Nothing checks facing, stairs, slopes, sprinting, a fall off
a ledge or a creature standing still (R1), or a player walking into another actor (R4).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
From `docs/re/systems/actor-movement.md` unless another file is named.

- **E1. An actor's place is its character controller's.** `Actor::Move` 37507 runs Havok's character step (78275,
  78276); after the physics step the controller's place is written to the actor (79185, 38322, 37998, 43691,
  `SetPosition` 19790). *Read 2026-11-02 and 2026-11-05 (IDA). Measured 2026-11-02 (a probe: the actor's place
  unchanged across `Move` while its controller moved).*
- **E2. On the ground the step moves an actor across, not up.** An upward step given to a standing controller left
  it on the ground, and one put in the air fell by its own gravity. *Measured 2026-11-03
  (`copy-jumps-smoothly-guest` before its fix: 180 ms on the ground while its owner rose, then a fall from 63 units
  in 250 ms).*
- **E3. A player and an NPC stand on different controllers, at different heights.** An NPC's capsule is a simulated
  rigid body (`bUseCharacterRB`, `Character` 37171), the player's and some races' a proxy. *Read 2026-11-05 (IDA,
  1.7.104).* On one floor a player's feet read 0.4 units over it, NPCs' 0.7 to 1.5 under. *Measured 2026-11-23
  (body readouts on the duo).*
- **E4. Furniture turns an actor's capsule collision off, and its step with it.** `AIProcess::SetSitSleepState`
  39912 calls 40063 (filter bit 0x8000); at a sit state other than 0 `Move` steps nothing and places the capsule,
  and at 0 it clears the bit before its step (37006). *Read 2026-11-05 (IDA, 1.7.104). Measured the same day: a
  colliding capsule in furniture was pushed out step after step (824 and 134 frames turned back in two rounds,
  against 1 and 0 with collision off).*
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

Not listed: where the movement job falls in the frame (the order within a frame is inferred, not read), what a
culled actor's skeleton shows (animation's E8), what a standing capsule does to the objects beside it (physics' E2
and E6), and where Skyrim keeps the walkable slope and step height (`terrain.md`: not found).

## Open questions

- **How close, how late?** No source gives a limit. Today's checks let a jump's top be 10 units off and call a
  frame a third off its owner's pace a stutter; a creature's 2 to 3 units of wobble is listed as a bug.
- **Players, NPCs, far actors:** may an NPC that is far off, out of sight or not fighting be shown more coarsely
  than a player? Today it is; nobody stated it as wanted.
- **An NPC near a guest and far from the host's player** moves cheaply on the host's game (E5, E6): passable, and
  in steps. What the guest should see was never stated; the party being kept together bounds it.
- **Players in each other's way:** R4 makes another player's character solid like an NPC. In doorways and narrow
  halls, is that wanted, or should players pass through each other as they do on arriving?
- **A connection that stops for long:** how long an actor nothing is heard of may stand before it counts as gone
  (session's R6) is not said.
