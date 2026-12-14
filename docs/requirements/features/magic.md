# Magic

Spells, shouts, powers, staves, scrolls, potions and enchantments: what a cast shows and does on the other games, the
effects an actor carries, whose a summon is, and what of a player's magic is its own or the party's.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **A cast under way:** its projectile, beam, area or blast flies from the same place the same way, whoever casts
  it (a player, an NPC, a trap), for as long as it is held.
- **An actor's effects** are listed in [actors](actors.md).
- **A cast is one cast** ([once](../general/once.md)): one projectile or blast on every game, paid for once by its
  caster; each bolt or jet of a spell that goes on is its own. A one-shot flash plays once on each game.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A spell does to any actor what Skyrim has that caster's spell do.** Harmful or helpful, it is worked out as
  Skyrim works it out for that caster: its perks, its dual cast, the target's resistance. Whose game says whether it
  reached its target is [own game first](../general/own-game-first.md) R3's order: the caster's for a player's
  spell, the struck player's for an NPC's or a trap's.
- **R2. A summon or a raised body serves the player who cast it.** Whose it is, and whose limit it counts against,
  is [each player's own](../party/each-players-own.md) R7. It follows that player, fights that player's enemies and
  goes when its spell ends. While its caster is dead it need not follow anyone else; when its caster is back, it
  follows its caster again. When its caster leaves the session, however it leaves, the summon ends at once, and
  nothing of it is kept for the caster's return (**new**).
- **R3. Magic that changes the world changes it on every game**
  ([the same on every game](../general/same-on-every-game.md) R2). Clear Skies clears every game's sky, whoever
  shouts it (a guest's: **new**), and Slow Time slows every game ([time](time.md) R3). What a spell shows its
  caster alone (a detect spell's glow, night vision) stays on its caster's screen
  ([each player's own](../party/each-players-own.md) R8).

Checked by: the same on every game `GameTests "[magic]"`, `HostAuthorityTests "[Magic]"`, on the duo
`cast-client-player`, `storm-call-bolts-reach-guest`, `flames_hurt_both`; arriving later `GameTests
"[magic][join]"`; R1 `UnitTests "[EffectRules]"`, `GameTests "[magic][friendly-fire]"`, on the duo
`flames-client-hits-host-npc`, `friendly-fire-host-lands-once`, `fus-ro-dah-guest-hits-host`; R2 `GameTests
"[magic][summon]"`, `"[reanimate]"`, `HostAuthorityTests "[Summons]"`, on the duo `guest-summons-familiar`,
`reanimated-npc-stands-on-copies`, `host-loads-active-summon`. Nothing checks a staff, a scroll, a rune, a cloak or
an NPC's shout, a summon in a fight or one whose caster is dead or has left (R2), or Clear Skies and
a detect spell on another game (R3: today a guest's Clear Skies does not reach the host's sky).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. An effect is judged once, where it is added, against the caster it is given.** `MagicTarget::AddTarget`
  34526 runs 34547 and `CheckAddEffect` 34525: the effect's conditions (`EffectSetting::ConditionsPass` 11085, the
  target as subject, the caster as target), the target's resistance, a hostile effect refused on an invulnerable
  target. A spell entry's own conditions are read again while the effect lasts (34092, 34063, 34062). `GetIsID`
  21487 compares the base form. *Read 2026-11-23 (IDA, 1.7.104, `conditions.md`, `actor-values.md`).*
  An NPC's attack reaction is not in 34526: `Actor`'s own `AddTarget` (38786) calls 34526 and, after a success, sends
  `TESMagicEffectApplyEvent` and, for a spell with hostile effects from a caster of another base, queues
  `fUnk_Attacked` 38626 (task 36988) with the target's aggression. 34526 called by itself runs neither. *Read (IDA,
  1.7.104, 2026-12-11, `combat-targets.md`, "Who counts as attacked, and the friendly-hit count").*
- **E2. A projectile's spell lands through its shooter's magic caster.** `Projectile::GetMagicCaster` 44169 takes
  the shooter's; `ApplySpellOnHit` 44206 with none applies nothing; an area spell reaches the actors around through
  34412, each by 34526. An explosion applies its own base's damage and enchantment, not the spell (43849). *Read
  2026-11-24 (IDA, 1.7.104, `projectiles.md`).*
- **E3. A spell a script casts from an object is that object's shot.** `Spell.RemoteCast` 55748 and `Spell.Cast`
  55747 queue one functor (55744); the projectile's shooter is the object, the blamed actor kept only in the caster
  (34697, 34698). *Read 2026-11-24. Measured (`storm-call-bolts-reach-guest`): each Storm Call bolt is launched in
  the game that runs the effect's script.*
- **E4. A concentration spell is a stream of short projectiles,** each its own launch through 44108: Flames, 117
  in 7 s. *Measured 2026-11-24 (Morvunskar's flame jets).* Each of its ends passes `MagicCaster::InterruptCast`
  34408 (the release, the channel running out in 34400, sheathing in 38821). *Read 2026-11-21.*
- **E5. A game that runs a cast charges the actor it runs it on,** in three places (`ActorMagicCaster::Update`
  34143, `InterruptCastImpl` 34140, `SpellCast` 34144), unless the caster's free-cast flag is set (`CheckCast`
  34145 then checks nothing). *Stated in `actor-ai-and-copies.md` (2026-10-13), not said how. Measured the same
  day: an actor shown casting on a second game spent 1.2 to 2.4 magicka of its own there.*
- **E6. A summon's commander is whoever holds its effect, and the effect is its life.** The summon is commanded by
  the effect's caster (`SetCommandingActor` 39950) and listed on it (`AddCommandedActor` 40056), which past the
  caster's limit (a setting and perk entry 68) dispels the oldest; the effect's finish (34991) kills or deletes the
  summon. *Read 2026-11-21 (IDA, 1.7.104, `summons.md`). Measured the same day: a familiar gone at its spell's
  60 s; one made for another actor followed it and fought its attacker.*
- **E7. An effect's look plays on its visuals' target, not always its holder, and lasts only with FX Persist.**
  It starts in 34094 and stops in 34050; `CommandEffect` (34255, reanimate too) draws on the commanded actor;
  without the effect's FX Persist flag it plays once and ends by itself (34769, 34913). *Read 2026-10-22 and
  2026-12-03 (IDA, `change-events.md`, `reanimate.md`). Measured: a reanimate held by its caster glows on the
  corpse; Gift of Charity's shader ends while its hour runs.*
  `ActiveEffect::Update` 34092 tests `kNoHitEffect` (`EffectSetting::flags` bit 27) at the effect's start: set, 34094
  is not called (`ActiveEffect::ShouldApplyHitEffects` 40508 does not read the flag). In that same call an effect
  whose duration is not above its elapsed time is finished and its look stopped (34050), FX Persist (bit 12) or not:
  a zero-duration effect's look starts and stops at once. *Read (IDA, 1.7.104, 2026-12-11, `change-events.md`, "Where
  an effect's hit effects start and stop"). That such an effect shows a single flash stated in `change-events.md`
  (2026-10-27, "Instant FX Persist"), not said how.*
- **E8. Timed effects and power cooldowns are on the actor, and a load replaces them.** The effect list is the
  process's (38795; `LoadActiveEffectList` 34077 deletes every current effect first); a cast power gets one game
  day's cooldown on `Actor+0x188` (38736), counted down by 38824 and cleared by `Actor::Revert` (38825). *Read
  2026-11-23 (IDA, 1.7.104, `player-save-state.md`).*
- **E9. An instant target-location cast leaves `MagicCaster::pCurrentSpell` stuck when its raycast misses.**
  `MagicCaster::CastSpellImmediate` 34404 sets `pCurrentSpell` (`+0x28`) and calls `MagicCaster::FindTargets` 34410,
  which sets `eState = kCasting` (6); for `TARGET_LOCATION` (4), `FindTargets` ignores the desired target and raycasts
  from the camera (`FindPickTarget`), taking an early exit on a miss that skips `MagicCaster::FinishCast` 34435
  (unlike `DirectlyApplySpell` 34409, which calls `InterruptCast(false)`). `MagicCaster::UpdateImpl` 34400 leaves
  `eState == kCasting` alone for non-concentration spells, so the instant caster stays stuck with `pCurrentSpell` set
  until `FinishCast` 34435 clears it. *Read (IDA, 1.7.104 and 1.6.1170, 2026-12-02, `player-save-state.md`,
  "`CastSpellImmediate` skips `FinishCast` on missed target-location effects").*
- **E10. `MagicCaster::FireProjectile` 34452 assumes `Projectile::Launch` 44108 made a projectile.** `44108` answers
  handle 0 when its launch data has no base projectile, the base's type flags name no kind, the allocation fails or
  no handle is free. `34452` fills `Projectile::LaunchData`, calls `44108`, turns the handle into a pointer (34484:
  null for handle 0) and reads `[projectile+0x12C]` at `+0x379` with no null test: a launch that makes nothing
  crashes there. *Read (IDA, 1.7.104, 2026-12-11, `projectiles.md`, "A launch that makes nothing").*

Not listed, said in another file: a raised body being alive with no resurrection and no death event
([death](death.md)'s E3). Not listed: the two places a hand's spell is kept (38928, 37178: actors',
`copy-hand-spells.md`), what turning to ash does to a player's 3D (37616: death's, `death-disintegrate.md`), and
which script events an effect raises (34092). The first two belong to other files; the last constrains how a game is
told, not what a player sees.
