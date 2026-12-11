# Respawn

How a player's death ends: it comes back, or the whole party is wiped.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who is dead and who is back,** and that the party is wiped.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A dead player comes back once no living player has fought for a short while** (ten seconds), and no
  sooner.
- **R2. It stands beside a living player, with all it carried and held** ([which player](../party/which-player.md) R2:
  any of them serves): on a floor, with room to stand, as a joiner is put ([travel](travel.md) R3). Where there is no
  such room it is not kept waiting: it stands on that player's own spot, and the two pass through each other until
  one steps off, as players who arrive on one spot do ([between players](../party/between-players.md) R5). Dying
  costs it its timed effects (a potion's, a blessing's, a spell on it) and nothing else. It
  keeps its abilities (a standing stone's, its race's, a disease, vampirism:
  [each player's own](../party/each-players-own.md) R6), and its summons live on until their spells end
  ([magic](magic.md) R2).
- **R3. When every player is dead, the party is wiped and the host picks the save.** Nothing loads by itself; the
  host loads a save of its choice and the whole party is back in it alive, each with their own character.
- **R4. A player who joins a wiped party is dead and watching too,** until the host loads. **New.**

Out of scope for now: a player brought back by someone (a resurrection by a script or the console, a Reanimate spell
on a player's body). Healing does not bring a player back.

Checked by: R1 and R2 `GameTests "[death]"`, `"[death][travel]"`, `HostAuthorityTests "[death]"`, on the duo
`guest-respawns-beside-host-at-wall`, `revived-guest-gets-up`; R3 `GameTests "[death][join]"`, on the duo
`death-wipe-host-loads`. Nothing checks which living player a dead one returns beside when they stand apart, a
return with no room beside that player, which effects are lost and which kept (R2), or R4.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. `Actor::Resurrect` 37321 restores health alone of the three pools and zeroes the actor's state** (its knock
  state too). *Read (IDA, 1.7.104, 2026-11-18 and 2026-11-23, `physics.md`, `actor-values.md`).* It dispels every
  effect, abilities too, and leaves the player's skeleton in its death ragdoll and its camera in the bleedout
  state. *Stated in `physics.md`, not said how.* It plays the graph's reset action (`kActionResetAnimationGraph`,
  106) while the actor is still dead, before its life state changes, and `Actor::DoReset3D` 40255 builds the worn
  models again, not the graph. *Read (IDA, 2026-11-18, `physics.md`, "Resurrect and the knock state").* An actor
  whose graph refused that action stays in its death state and refuses every action after. *Stated in comments in
  `Code/sync/death/DeathService.h` and `Code/sync/characters/CharacterService.h`, not said how; `physics.md` names
  an NPC whose dead graph refused it.*
- **E2. Death stops an actor's graph and its voice, and `Actor::Resurrect` starts neither again.** A dead actor
  loses the flags that let its graph update and let it speak (`SHOULD_ANIM_GRAPH_UPDATE`, `CAN_SPEAK` in the
  actor's `flags2`); after 37321 the player's are still clear, and only a save's load sets them. *Stated in comments
  in `Code/hooks/PlayerCharacterHooks.cpp` and `Code/sync/characters/IActorIdentity.h`, not said how.* A Reanimate
  effect's start sets the graph's flag itself (`ReanimateEffect::Start` 34750: `flags2 |= 0x100`). *Read (IDA,
  1.7.104, 2026-12-03, `reanimate.md`).* An NPC's speech flag is set by its own AI update while it is alive, not
  knocked down and not unconscious (`Actor` vfunc 0x99). *Stated in `actor-ai-and-copies.md` (the table of what
  `UpdateAI` runs), not said how.*
- **E3. After `Actor::Resurrect` what the hands held is still marked worn and no longer in the hands**
  ([actors](actors.md)'s E5: the two are kept apart). Equipped again without being taken off first, the item leaves
  a stale worn mark in the inventory. *Stated in comments in `Code/hooks/PlayerCharacterHooks.cpp`, not said how.*
- **E4. `Actor::CastPermanentMagic` 38753 casts the base's abilities, not the ones added in play.** The spells in
  `Actor::addedSpells` (where `Actor::AddSpell` 38716 records them: [actors](actors.md)'s E11) come back only by a
  permanent cast of each (`MagicCaster` 34402). *Stated in comments in `Code/hooks/PlayerCharacterHooks.cpp`, not
  said how.*

A dead player's Journal still opens and loads ([spectating](spectating.md) E1): that is how the host picks the save.
