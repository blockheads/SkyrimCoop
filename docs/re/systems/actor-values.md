# Actor values: passive regeneration

How health, magicka and stamina regenerate, and why copies must not (1.6.1170, verified in IDA 2026-10-11).

| ID | Name (ours) | What |
|---|---|---|
| 38451 / 38453 / 38452 | `Actor::UpdateHealthRegen` / `UpdateMagickaRegen` / `UpdateStaminaRegen` | Per frame, `(actor, deltaSecs)`. Each checks the process and `38461(actor, av)`, then calls 38459 with its actor value (24 / 25 / 26). |
| 38459 | `Actor::RegenerateActorValue` | `(actor, av, deltaSecs)`. Gets the rate from 38460; if the value is damaged, restores `rate * deltaSecs` into the damage modifier (`ActorValueOwner` vfunc +0x30). **We hook it**: `Regenerate` in `Code/hooks/Intercepts/Actors.cpp`, which asks `SuppressRegeneration` in `Code/plugin/Play/Runtime.cpp`: every actor that is not local skips it. |
| 38460 | `Actor::GetActorValueRegenRate` | `(actor, av)` → per-second amount: `HealRate`/`MagickaRate`/`StaminaRate` percent of the maximum, times the combat multipliers (`CombatHealthRegenMultiply`, `fCombatMagickaRegenRateMult`, ...), perk entries, and the `...RateMult` value. Also called when an attack's stamina cost empties stamina (38603). |

## When a pool may regenerate (1.7.104, read in IDA 2026-11-23)

`Character::UpdateMagicAndRegen` (38785) calls the three updates only while `IsDead(true)` (vfunc +0x4C8) is false.
Stamina (38452) then regenerates only if all of these hold:

| Gate | Where | Set / cleared by |
|---|---|---|
| no regen delay left | `HighProcessData::staminaRegenDelay` (+0x20; health +0x1C, magicka +0x24), counted down only in 38461 | `ActorProcess::SetActorValueRegenDelay` (39536), which keeps a new delay only if longer and caps it at `fStaminaRegenDelayMax` (`fHealth`/`fMagicka...`): from `SendActorValueUpdate` (38470) on any loss (`fDamagedStaminaRegenDelay`), sprinting that empties stamina (38022, a fixed setting), an attack that empties it (38603: `(cost - before) / GetActorValueRegenRate(26)`) |
| "damaged" flag | `AIProcess::cachedValues->flags` 1<<23 (health 1<<21, magicka 1<<22) | edge-triggered by the modifier sinks (38488 through 38470): set when a loss leaves it under max, cleared when a gain reaches max; recomputed from the values by a load (38480, `FinishLoadGame`), a race switch, and the cache reset (`ResetActorValueCaches`, from 38479 and Actor vfunc 37922) |
| not sprinting | `ActorState1` bit 8, copied each update from the graph's `IsSprinting` (38022) | the behavior graph |
| no bow zoom (player) | `PlayerCamera::bowZoomedIn` (+0x161) | the bow zoom |

Rate (38460): `max × StaminaRate% × fCombatStaminaRegenRateMult (in combat) × StaminaRateMult%`. At a rate of 0 the
38603 quotient is +inf, but 39536 caps it (`fStaminaRegenDelayMax`): a zero rate stops regeneration
only while it lasts. `Actor::Resurrect` (37321) restores only health.

### The combat multiplier and copies (1.7.104, read in IDA 2026-11-23)

38460 multiplies by the combat setting (`fCombatStaminaRegenRateMult` 0.35, `fCombatMagickaRegenRateMult`, actor
value 134 `CombatHealthRegenMultiply` for health) only when `IsInCombat` (vfunc 0xE3: `Actor::IsInCombat` 38562, a
combat controller; `PlayerCharacter::IsInCombat` 41024, its own flag) says yes, at call `+0x1F6`; for health not when the race has `kRegenHPInCombat` (RACE_DATA
flags 1<<19, CommonLib's name). Health asks it once
more at `+0xBF`: an essential (`Actor::IsEssential` 37228, boolFlags 1<<18, or protected 1<<19) non-player not in
combat adds `fEssentialNonCombatHealRateBonus`.

Since 2026-11-25 a copy holds a real controller (combat-targets.md, "A copy's combat"), so 38460 reads its owner's
fight natively, a player's copy through its player's own group. Before:

A copy had no combat controller, and `HookIsInCombat` answered its owner's state only to conditions and plugins
([actor-ai-and-copies.md](actor-ai-and-copies.md#combat-state-and-its-readers-2026-10-20)): a copy of a fighting
NPC or player showed the out-of-combat rate (draugr 4.0 against 1.4, the host's player 5.0 against 1.75, measured at
the end of `scythes_hurt_both`). Since 2026-11-23 both call sites get the owner's answer (`CopyCombat`'s site table).
38460 never touches the controller. A copy regenerates nothing (below), so only readers of the rate saw it: the
snapshot, a plugin, and 38603's delay. 38460's other engine caller, 44908 (combat AI, read in IDA), is reached only
from `Actor::UpdateCombat` (38565), which needs a combat controller: a copy never runs it.

The snapshot's `values.stamina_regen` reads all five (delay, damaged, rate, sprinting, bow_zoomed:
`Diagnostics::EngineReads::GetStaminaRegen`), in bug reports and the harness.

A dead actor's delays freeze (read 2026-12-17): 38785 skips the three updates for the dead, so 38461 never counts a
delay down again. Each game keeps whatever its own last loss left (save-load-gate: a wolf dead in the loaded game, the
host's owner 1.97, the guest's copy, built dead after the load, 0). An actor the engine no longer updates
(`kProcessMe` cleared, as the harness's freeze does) keeps its delay the same way (party-aggro-host-first: a frozen
living wolf, owner 2.64, copy 0). So the duo compares a delay only while the owner lives and is updated;
`damaged` and the rate stay compared. A fresh high process zeroes all three (39703, `0x14071B621`), reached
from `Actor::MoveToHigh` and `PlayerCharacter::Resurrect`; what an NPC's `Actor::Resurrect` (37321) does with a frozen
delay is unread.

### Who reads a delay (1.7.104, read in IDA 2026-12-19)

`ActorProcess::GetActorValueRegenDelay` (0x140700140) has three callers:

- `Actor::TickActorValueRegenDelay` (38461) counts the delay down and gates 38459. A copy never runs 38459: the
  `Regenerate` hook (`Intercepts/Actors.cpp`) skips it for every actor that `SuppressRegeneration` (`Play/Runtime.cpp`)
  finds is not local.
- `Actor::SendActorValueUpdate` (38470) compares it only to keep the longer delay on a loss.
- 42350 (PlayerControls, when an action is refused) reads stamina's delay for the player's controlling actor (the player,
  or the mount it rides) to flash the stamina meter.

So an ordinary NPC copy's stamina delay changes no outcome, and no player sees it. guest-theft-charged 20261219-182058
showed the difference: Orgnar, alive and updated in both games, had 2.30 as owner and 0.0 as a copy. Since then the duo
skips `values.stamina_regen.delay` for a copy whose owner and copy rows both say neither player nor mount. It still
requires a finite number in both games and fails a missing, boolean or other malformed reading by name. A player's
row and a mount's row stay strict as a precaution. It is not proven whether a mount's copy can be the controlling actor
that 42350 reads, for a passenger or across a handover. Health and magicka delays, `damaged`, the rate and the dead or
frozen rule are unchanged.

## A relayed effect's conditions (1.7.104, read in IDA 2026-11-23)

A magic effect's own conditions (`EffectSetting` +0x190) are checked once, when an effect is added:
`MagicTarget::AddTarget` (34526) → `CheckAddEffect` (34525) → `EffectSetting::ConditionsPass` (11085,
`TESCondition::IsTrue(target, caster)`), with the resistance roll. Survival Mode's override of the trap disease Rattles
relies on it: `TrapDisDamageStaminaRegen` when `Survival_ModeEnabled == 0`, `Survival_TrapDisDamageStaminaRegen` when
`== 1`, each `StaminaRate -2.5` (read from the plugins).

`magichit` (34547) gives 34525 the resistance from the target's own check (vfunc +0x50: spell, effect, source), and
34525 also refuses a hostile effect on an invulnerable target and asks the archetype's `ShouldApply`. Our relay used to
force 34525 true on the owner's game (upstream's `s_autoSucceedEffectCheck`), so a trap's Rattles left a guest with
both effects: rate 0. The force and its hook are gone: the owner's engine decides whether a relayed effect lands, as
for its own casts. Conditions about the caster or the player are judged for the casting player's copy
([conditions.md](conditions.md#a-spell-from-another-players-character-1.7.104-read-in-ida-2026-11-23)).

## Adding a spell casts an ability; an invisibility's end (1.7.104, read in IDA 2026-12-11)

- `Actor::AddSpell` (38716): a permanent spell (`MagicItem::IsPermanent`) whose effects the actor does not hold yet
  is cast on the actor at once, by its instant caster (`GetMagicCaster(3)`); then, unless the actor already has the
  spell, it is pushed on `addedSpells` (`Actor`+0x190).
- `InvisibilityEffect::Finish` (34370), after `ValueModifierEffect`'s finish (35085: `ModifyOnFinish` when
  `ShouldModifyOnFinish` answers yes), reads the actor's value of the effect's actor value (+0x90). At 0 or less:
  `SetRefraction(true, 0)` and `UpdateAlpha`, the actor shows. Above 0: only `SetRefraction` with a power for that
  value, the actor stays unseen (`0x1405C91F3`).
- `Actor::CastPermanentMagic` (38753; enchantments only, base, race, a default spell): by the instant caster it casts
  the base NPC's spell list, the race's and the spells of the quest aliases holding the actor
  (`CastAliasSpellVisitor`, `0x1406D6135`), and default object 24 through the caster's permanent cast (34402). It
  never walks `addedSpells`.

## The Dragon Souls value's sink (1.7.104, read in IDA 2026-12-11)

`Actor::SendActorValueUpdate` (38470) calls the value's entry in `ActorValueUpdateSinks`; the writes call it directly
(`SetBaseActorValue`, `ModifyActorValue`, `Actor::SetActorValueModifiers`). Entry 133 (Dragon Souls) is 38505 (set at
`0x1406C57C8`): on a gain only (delta above 0) it queues the HUD's "Dragon Soul Acquired" message (`0x1409369C0`)
and sends `DragonSoulsGained`.

## Copies

The owner sends every actor value (`ActorValueService::BroadcastActorValues`, health also through `RunHealthUpdates`); copies force health,
magicka and stamina onto the damage modifier. A copy that also regenerated would drift upward between
updates, so for a copy the hook (`Regenerate`, `Intercepts/Actors.cpp`, through `SuppressRegeneration` in
`Play/Runtime.cpp`) skips 38459 for all three values.

## History: the 37448 hook

Tilted Online added this hook in 2021 (`c957ecb8`, "Sync passive health regen") at SE `0x140620900`.
The AE port (`8eaca858`, 1.6.317) moved it to `0x140607080`, which is ID **37448**: `Actor::GetSubmergedLevel(zPos, cell)`
(how deep under the water an actor is, 0..1; CommonLibSSE-NG names it). The address-library move in 2022 kept
that ID, and upstream still hooks it. Effects while it was hooked with the wrong signature
`(actor, int, float)`:

- every water-depth query went through our hook with its arguments misread; for a remote actor whose
  `edx` happened to hold 24 the hook returned 0 ("not submerged");
- passive regeneration was never blocked on copies (the health event it raised for local actors is ignored anyway: owners send health through `RunHealthUpdates`).

Found by checking our hooks against CommonLibSSE-NG's names (the `PL`/`CL` columns of
[ENGINE_REFERENCE.md](../ENGINE_REFERENCE.md)): a hook whose community name doesn't match its purpose
is worth a look. The SE → AE history comes from meh321's `skyrimae.relib` (offsets for every AE version).
