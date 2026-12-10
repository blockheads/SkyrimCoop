# Physics

What Havok simulates that players see or touch: loose objects, and the ragdolls of knocked-down and dead actors.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds.

- **R1. At rest, everything lies alike on every game.** Once nothing moves it, an object is at the same place and
  facing, and a body (dead or knocked down) lies the same, whatever moved it: a player, an NPC, a spell, a trap, a
  script, its own fall. It then stays there.
- **R2. In motion, everything is seen moving on every game** whose player is there: an object knocked or carried, a
  body falling, dragged or getting up. Evenly, never past where it ends and never back.
- **R3. For the player touching it, physics is as in a single-player game.** What a player pushes, hits, carries,
  lets go or drags answers at once on that player's game and moves as far, as fast and as long as with nobody else
  playing. Nothing jumps, shakes, is put back or moves untouched. Another player's character counts as any actor.
- **R4. An object in a player's hands is that player's.** Nobody else can take it out of them; let go, it is
  anyone's again.
- **R5. Arriving later shows the same world.** A player who joins, or comes to a place afterwards, sees every object
  and body where it lies for the others; after the host loads a save, every game has them as the save does.

Checked by: `GameTests "[physics]"`, `HostAuthorityTests "[Physics]"`, `UnitTests "[physics]"`; by requirement:
R1 `[mover]`, `[corpse-rest]`, `[still]`, `[placed]`, `[held-knock-rest]`, on the duo `ragdoll-lies-as-host`,
`frozen-npc-corpse-rests-as-host`, `host-sets-down-item`, `guest-bump-moves-host`, `guest-swing-moves-host`,
`knockdown-front-and-back`, `revived-guest-gets-up`; R2 `[watcher]`, `[rising]`, `[corpse-drag]`, on the duo
`guest-throw-lands-where-thrown`, `guest-drags-host-corpse`, `fus-ro-dah-host-hits-guest`; R3 `[woken-still]`, and
on the duo only (a baseline: the fast tests have no Havok) the `*-like-vanilla` trials, `guest-bucket-trick`,
`guest-holds-into-npc`; R4 `host-cannot-take-guest-hold`; R5 `[corpse-rest]` and `[placed]` (one flow each),
`[traps][motion][load]`, no duo scenario.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen in the games).
All from `docs/re/systems/physics.md`.

- **E1. Havok sleeps and wakes an island, never one body.** An island sleeps once every body in it passes the
  stillness test (`integrateIslands` 61809, `CanDeactivateFinal` 62264); `hkpEntity::deactivate` 60850 acts on the
  body's whole island; a body coming down on a sleeping pile wakes all of it when the pair is made, before the first
  contact (`addAgent` 62193, `mergeIslands` 61508). *Read 2026-11-16 and 2026-11-22.*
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
- **E6. Every character whose controller steps pushes.** `ScaleObjectImpulse` 78304 has no test for the player, and
  the proxy (62648) pushes a loose body that overlaps its capsule out every step, with no motion needed. *Read
  2026-11-15 and 2026-11-22; the creep measured 2026-11-22 (0.3 units/s, 229 activations in 4 s).*
- **E7. A lying ragdoll is on layer 32, in its actor's own group** (`KnockExplosion` 39895, `KillImpl` 37896; back
  to 8 by 39897 and 37613). Layer 32 meets clutter, weapons, props and other lying ragdolls, and no character's
  capsule (Skyrim.esm's `COLL` records). *Read in IDA and in Skyrim.esm 2026-11-21.*
- **E8. Getting up is simulated.** Through knock states 5 and 6 the ragdoll's bodies stay dynamic:
  `hkbRagdollDriver::driveToPose` 58291 drives them toward the clip's pose, and gravity and contacts still move
  them. *Read 2026-11-11. Measured (`knockdown-lies-as-host`, 11 duo runs): two games' get-ups of one actor took
  different courses in 4 runs, its heading, knock state times and clip the same in all.*
- **E9. A script's motion type is set in the game that runs the script** (`ObjectReference.SetMotionType` 56232,
  its functor 56332, `NiAVObject::SetMotionType` 77866, then the havok change a save keeps). *Read and measured
  2026-11-24 (a tripwire's rope keyframed in the game that ran the script, dynamic in the other).*

Not listed: the grab and the corpse drag themselves (40552, 40555: a dead actor only, by the bone under the
crosshair), the let go (40557) and the fall's push at death (37896). Those are Skyrim's own behaviour, the base.

## Open questions

- **R1 against R3:** a player's own push answers at once (R3) and the object ends in one place for all (R1). In
  between the games differ. How long, and how far, is acceptable?
- **Two players pushing one object at the same moment:** does each push have to count, or may one be lost? R1 (one
  place in the end) is certain.
- **A spell's or shout's blast:** Skyrim's push is random in each game (E4). Does the caster's own result have to
  stand, as a push's does (R3), or may the caster's objects be corrected to another game's?
- **How alike at rest:** the checks allow a unit or two, and about 3 degrees for a bone. Piles a few units apart are listed as bugs; whether a
  player would notice was never asked.
- **A living ragdoll while it falls and lies:** bone by bone alike, or only the same place and time? Skyrim's own
  get-up differs from run to run (E8).
- **Motion out of sight:** R2 asks for it only where a player is. Whether a far player should see it (through a
  doorway, across a valley) was never stated; R5 covers where things end.
