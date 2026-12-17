# Magic in the rewrite, Steam 1.7.104

This is a port of previously recorded mechanics. The new hooks have not been checked in Skyrim.

## Integration points

- [Casting and effects](../../requirements/features/magic.md) E1–E5. The owner's 34144 starts a channel and
  34140 ends the hand. A copy sets the free flag in 34143 and 34145. Each actor channel makes its own jets.
  Other launches go through 44108, including each jet from a static object. The existing combat hook owns
  44204 and removes fellow riders from the collector.
- [Projectile safety](projectiles.md). Before suppressing a duplicate launch, check the five bytes at
  34452 + 0x374 for the original load of RBX. The stub exits on null before the read at 0x1405CEC29.
  With a different instruction the patch and suppression both stay off. Verify this site after other plugins
  have installed. A script-created activator still needs a shared reference for 44169 and 44206 to find
  its caster on another game. A visible Storm Call beam alone proves no damage.
- [Conditions](conditions.md) and [combat](combat-targets.md). The target game resolves the exact spell
  entry and calls 34526 with the caster copy, power, source and dual flag. The extra healing inputs cover
  Regeneration and Respite. The 29924 intercept handles GetIsID Player for this caster during the initial
  check and 34062. Keep a single intercept here when integrating general condition handling. 34526 raises
  TESMagicEffectApplyEvent. After success combat handles the hostile NPC reaction normally supplied
  by 38786. Damage during 35086 is already on the target's game. Direct host `Spell.Cast` (55747 -> 55744)
  onto a guest copy also covers actor casters (`OtherPlayer` self-cast such as Brenuin's `TIF__00060022`
  `FavorJobsBeggarsAbility.Cast(Game.GetPlayer(), Game.GetPlayer())`, 1-argument self-casts with empty
  `target` handle, and host-owned `Npc` casters); non-direct spells shown by copies stay ignored so nothing
  lands twice, and `HostMagic::Land` routes ordinary self-casts to the target owner (only `Summon` goes to
  the host).
- [Visuals](change-events.md). 34094 and 34065 identify persistent effects by controller. 34050 forgets the
  controller before destruction. Check an instant flash separately from a lasting look, including a late join.
  Check a detected actor and night vision on the other screen. Neither should show the caster's private view.
- [Summons](summons.md) and [reanimation](reanimate.md). A guest keeps the timer and suppresses 34993.
  The host creates the servant on the caster copy. The engine maintains the caster's limit at 40056.
  Check the limit separately with Twin Souls on a guest. Leave dispels the departing caster's summon and
  reanimate effects before copy retirement. Death only stops the hand. The respawn path must preserve the
  native effect holder and commanding handle across a life change. Verify that the same servant follows again
  and that a subsequent disconnect while dead also removes it. Dismount before dismissing a ridden summon.
- **Weather from a scripted effect.** The bundled Steam 1.7.104 `Weather.psc` declares `SetActive`
  with two booleans, `ForceActive` with the override flag, and global `ReleaseOverride` with no arguments.
  Recognize those writes during native dispatch on the guest, while the effect still has a player.
  The guest skips the local call. The host checks the sender against the living caster, then
  [party time](rewrite-time.md) applies the actual weather operation. A host script runs normally.
  Validate Clear Skies at all three word counts, a release and a regional transition in the game.
  The clock flow covers a native invocation from a guest's active-effect event and rejects an old life.

## Firebolt events on Steam 1.7.104

One unmodded Firebolt (12FD0) from PlayerRef to Lydia (A2C94), then one from Lydia
to PlayerRef, gave one 12F03 apply on each victim. Both sink stacks included 0x1405d4f66,
0x1405d1f06 and 0x1406d7d02. The base add (34526) broadcasts on ScriptEventSourceHolder
+0x738 before magichit. The actor override (38786) sends a different event on +0x5d8
after success. On the co-op victim the second 12F03 notification came through 19364
(return 0x1402d5266), the adapter's explicit push. Only one native add ran. The 153D3
entry also notified through 34526 even though that did not imply a successful add.

Each projectile game already reported one TESHitEvent with Firebolt as source and
12E84 as projectile, on both host-to-guest and guest-to-host casts. On the victim
the hit could precede or follow the relayed apply. Projectile impact has independent
dispatch sites at 0x140801442 and 0x140801da7. Adding another hit after the relay
would duplicate the event. DeliverScript rejects a remote character's personal
event, accepts the local character's, and routes world events only on the host.
These traces count native events, not the invocation of a particular quest script.

### One Firebolt keeps burning

Steam 1.7.104, [December 17 reads](../journal/1.7.104/agent-suite-one.tsv). Firebolt
(`12FD0`) includes `FireDamageFFAimed` (`12F03`). Its zero-duration hit has a taper.
Count applications of the fire effect on the victim's game. The native add sends
`TESMagicEffectApplyEvent` at 0x1405d1f01.

- For this hostile spell, `38737` reads magic resistance and the effect's resistance
  value (fire), caps each for the player and calls `26507` at `0x1406d4f60`. The two
  unresisted fractions multiply. For health damage, `35086` calls `37335` with the
  difficulty adjustment enabled (`26503`).
- `34092` updates elapsed time before calling slot 4 at `0x1405bd2d0`, shortening the
  final tick to the time remaining. `35082` forwards that interval to `35081`.
  `GetMagnitude` at `0x1405bb101` sends the remaining time and the effect's taper
  fields to `26516`. For duration D, weight W and power P, the fraction at time t
  in the taper is W × (1 − t/D)^P. `35081` multiplies by the interval at `0x1405e737a`.
  With a decreasing curve each tick uses the lower endpoint magnitude. The sum of
  those ticks is at most the integral, W × D / (P + 1) times the initial hit.
