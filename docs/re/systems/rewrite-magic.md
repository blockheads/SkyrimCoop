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
  check and 34062. Keep a single intercept here when integrating general condition handling. After success
  the adapter raises TESMagicEffectApplyEvent and combat handles the hostile NPC reaction normally supplied
  by 38786. Damage during 35086 is already on the target's game.
- [Visuals](change-events.md). 34094 and 34065 identify persistent effects by controller. 34050 forgets the
  controller before destruction. Check an instant flash separately from a lasting look, including a late join.
  Check a detected actor and night vision on the other screen. Neither should show the caster's private view.
- [Summons](summons.md) and [reanimation](reanimate.md). A guest keeps the timer and suppresses 34993.
  The host creates the servant on the caster copy. The engine maintains the caster's limit at 40056.
  Check the limit separately with Twin Souls on a guest. Leave dispels the departing caster's summon and
  reanimate effects before copy retirement. Death only stops the hand. The respawn path must preserve the
  native effect holder and commanding handle across a life change. Verify that the same servant follows again
  and that a subsequent disconnect while dead also removes it. Dismount before dismissing a ridden summon.
- [Clear Skies](https://tamriel.app/skyrim/spells/clear-skies) is recognized by matching the spell to the
  variations of shout 0003CD34. The host applies the successful guest entry to its player for the weather
  script. Check all word counts during bad weather. [Party time](rewrite-time.md) already owns 26241,
  26243 and 68245 for weather and Slow Time.
