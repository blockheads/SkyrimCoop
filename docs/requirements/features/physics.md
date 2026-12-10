# Physics

What Havok simulates that players see or touch: loose objects, and the ragdolls of knocked-down and dead actors.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Where each loose object lies,** and how it faces, once nothing moves it; whatever moved it (a player, an NPC, a
  spell, a trap, a script, its own fall). Whether that holds for an object no player has touched is an open
  question in [the same on every game](../general/same-on-every-game.md).
- **How a body lies,** dead or knocked down, bone by bone.
- **One player moves an object at a time** ([own game first](../general/own-game-first.md) R4): from a player's push,
  grab or drag until the object has come to rest, nobody else can take it or push it; at rest it is anyone's again.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. In motion, everything is seen moving on every game,** however far its player is from it: an object knocked
  or carried, a body falling, dragged or getting up, bone by bone. Never past where it ends and never back.

Checked by: the same on every game `GameTests "[physics]"`, `"[mover]"`, `"[corpse-rest]"`, `"[still]"`,
`"[placed]"`, `"[held-knock-rest]"`, `HostAuthorityTests "[Physics]"`, `UnitTests "[physics]"`, on the duo
`ragdoll-lies-as-host`, `frozen-npc-corpse-rests-as-host`, `host-sets-down-item`, `guest-bump-moves-host`,
`guest-swing-moves-host`, `knockdown-front-and-back`, `revived-guest-gets-up`; arriving later `GameTests
"[corpse-rest]"` and `"[placed]"` (one flow each), `"[traps][motion][load]"`, no duo scenario; R1 `UnitTests
"[watcher]"`, `GameTests "[rising]"`, `"[corpse-drag]"`, on the duo `guest-throw-lands-where-thrown`,
`guest-drags-host-corpse`, `fus-ro-dah-host-hits-guest`; one mover on the duo `host-cannot-take-guest-hold`. Nothing
checks one mover for a pushed object that is still moving, and one `GameTests "[physics][mover]"` flow goes against
it: the last toucher takes a plate another player's bucket is still moving.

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
