# Discrete actor values on Steam 1.7.104

## Observed in the executable

[Read log](../journal/1.7.104/rewrite-fights.tsv). Addresses below use the image base 0x140000000.

- The actor base getter 38464 reads per-actor storage at 0x1406C4F1F. On a miss it tries a default, calls
  the base form's value getter at 0x1406C4F5A (owner at +0xE8, virtual +8), and can compute an actor-specific
  value at 0x1406C4FAA. Setter 38465 writes actor storage at 0x1406C5096 and reports a change at 0x1406C50CF.
- Getter 38462 adds the sum of three modifiers (39007) to the base at 0x1406C4DCB–0x1406C4DD3.
  The permanent getter 38463 uses 38484, which adds just the first modifier at 0x1406C6368.
  38469 reads an individual modifier, with separate storage for 24, 25, 26 and 37.
- 38468 adds the supplied delta to the selected modifier at 0x1406C532F. Damage is sign-clamped
  at 0x1406C534D–0x1406C5355. Magnitudes up to 0.0001 round to zero at 0x1406C536F. It stores at
  0x1406C538A and calls the change dispatcher 38470 at 0x1406C53C5 if the modifier changed.

## Application and limits

The initial NPC sample omits an entry only if the actor base equals the base form's own value and all
three modifiers are zero. This assumes both games start with the same form. A later reset to default must
travel too. A player can have a custom base, so its initial shared table is complete. Vitals still use
pool reconciliation. Player skills travel with training, using the same four floats as a discrete attribute.
A copy's skill change or equipment readback wakes skill repair and leaves the perk and spell lists alone.

A completed dress or equip step invalidates the installed table. A later 38470 from the copy requests
another comparison for that value only. The owner supplies the base and three modifiers. Subtracting
the copy's matching modifier avoids counting a local enchantment twice. Skyrim retains its own clamping.

The order and count of native enchantment callbacks and first-sight bytes in a populated cell remain
unmeasured. On two games compare base, permanent, temporary and damage for carry weight while putting on
two fortify items, changing hands, removing each item and rejoining. Compare NPC traffic on entry to Whiterun.

## Guest casts from objects on Steam 1.7.104

The [prior projectile reads](projectiles.md) distinguish the spell delivered by a caster (44169, 44206)
from an explosion on the projectile base (43849). Launch copies the base's explosion at 0x1407F9A4D and
0x1407FA531. The [CommonLibSSE-NG layout](https://ng.commonlib.dev/BGSProjectile_8h_source.html)
agrees with those reads. The data starts at +0x80 and its explosion pointer is at +0x30 within it.

A guest's unblamed object cast is recognized during 55744 by matching the source handle and spell.
Other games launch without a shooter and reject a local base with an explosion, even when the sender
claims a harmless spell. This covers the storm beam. A guest-only script that uses an exploding base
will show that shot locally only. Host world shots, blamed remote casts and actor shots keep their own
routes. Direct adds from placed objects use the guest's ordinary native condition checks. The remaining
live checks are the cast scope on the actual script job and resulting effect counts on both games.

## Falling objects on Steam 1.7.104

[The original read](../journal/1.7.104/agent-traps-synced.tsv) at 0x1406BB800 (38185)
distinguishes another actor's body from a loose object. The latter builds HitData without
an aggressor (0x1407F0330) and calls 38586. [Falling rocks](traps.md#an-objects-impact-damage-is-the-hit-actors-own-games-read-and-measured-2026-11-24)
hit a followed copy seven times in one measured round.

At dc4d621a2, Combat/WorldHits.cpp skipped 38185 on a player's copy and marked the owner's
hit to bypass the guest's general world-hit rejection. Under own-game-first R3 the struck
player judges world hits directly. The single 38586 intercept in Pairs.cpp forwards to
Fighting::Process. JudgeHit ignores a world hit on a copy before ProcessHit can queue it,
stagger it or raise its hit event. A copy published by ActorCopies during 13723 can still
lack a combat binding. Its identity alone suffices to reject the hit. An owner's queued
hit takes the same native route again on execution. Only that execution spends health at
37335. No strike or private HitData bit is needed. The actor-body branch at 0x1407EC1F0
remains Skyrim's.

GameTests "[traps][impact]" drives the published victim sides for three games, checks
seven collisions confined to the host copy and then the same impact on all three.
The guest takes one native 4.3 hit and both copies follow the normal health report.
Native queue timing still needs the WarehouseTraps rocks check.
