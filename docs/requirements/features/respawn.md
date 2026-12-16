# Respawn

How a player's death ends: it comes back, or the whole party is wiped.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Who is dead and who is back,** and that the party is wiped.

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A dead player comes back once no living player has fought for a short while** (ten seconds), and no sooner.
  The ten seconds run from its death or from the end of the last fight a living player was in, whichever came later,
  and only time played counts: not a loading screen, not a pause.
- **R2. It stands on a living player's spot, with all it carried and held** ([which player](../party/which-player.md)
  R2: any of them serves), as every arrival does ([travel](travel.md) R3): the two pass through each other until one
  steps off ([between players](../party/between-players.md) R5). Dying
  costs it its timed effects (a potion's, a blessing's, a spell on it) and nothing else. It
  keeps its abilities (a standing stone's, its race's, a disease, vampirism:
  [each player's own](../party/each-players-own.md) R6), and its summons live on until their spells end
  ([magic](magic.md) R2).
- **R3. When every player is dead, the party is wiped and the host picks the save.** Nothing loads by itself; the
  host loads a save of its choice and the whole party is back in it alive, each with their own character.
- **R4. A player who joins a wiped party waits with it.** It gets the chat and the wipe's screen at once, and enters
  the world when the host loads, alive like the others. **New.**

Out of scope for now: a player brought back by someone (a resurrection by a script or the console, a Reanimate spell
on a player's body). Healing does not bring a player back.

Rewrite coverage includes `UnitTests "[death]"` for timing and choosing a survivor, `GameTests "[death][travel]"`
for a settled return, `"[death][summon]"` for command lifetime, `"[death][load]"` for the two reload cases and
`"[death][join]"` for a guest waiting with chat before loading. The `native-death` scenario exercises the host's
Journal and a dead guest following a door. Live validation is pending, including the
[servant cases](../../re/systems/rewrite-death.md#live-checks-still-needed). Earlier duo references include
`guest-respawns-beside-host-at-wall`, `revived-guest-gets-up` and `death-wipe-host-loads`.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. `Actor::Resurrect` 37321 restores health alone of the three pools and zeroes the actor's state** (its knock
  state too). *Read (IDA, 1.7.104, 2026-11-18 and 2026-11-23, `physics.md`, `actor-values.md`).* The player wrapper
  `PlayerCharacter::Resurrect` 40491 destroys the process holding the active effects and commanded actors
  before 37321 runs. The dispel visitor in 37321 itself skips permanent magic. Neither function explicitly
  leaves the death camera. *Read (IDA, 1.7.104, 2026-12-12,
  [player death](../../re/systems/rewrite-death.md)).* 37321 plays the graph's reset action
  (`kActionResetAnimationGraph`, 106) while the actor is still dead. `Actor::DoReset3D` 40255 builds the worn
  models again, not the graph. *Read (IDA, 2026-11-18, `physics.md`, "Resurrect and the knock state").* 37321
  does not look at whether the graph took that action. *Read (IDA, 1.7.104, 2026-12-11, `actor-state.md`, "Death's
  graph and speech flags").* An actor
  whose graph refused that action stays in its death state and refuses every action after. *Stated in comments in
  `Code/sync/death/DeathService.h` and `Code/sync/characters/CharacterService.h`, not said how; `physics.md` names
  an NPC whose dead graph refused it.*
- **E2. Death stops an actor's graph and its voice, and `Actor::Resurrect` starts neither again.** The flag that
  lets an actor's graph update (`SHOULD_ANIM_GRAPH_UPDATE`, `flags2` 0x100) is cleared by `Actor::KillImpl` 37896
  on one of its ragdoll paths, not on every death; the speech flag (`CAN_SPEAK`, 0x2000) is worked out on each run
  of `Character::UpdateAI` 37347, clear while the actor is dead, paralyzed, knocked down or unconscious and set
  otherwise, and the player's own update (40748) runs 37347 too. 37321 writes neither flag. The graph's flag is set
  again by other paths, among them `Actor::StopInteractingQuick` 38697 on every call, `MoveToHigh` 37621,
  `MoveToLow` 37622 and a sit or sleep state of 7 (39912). *Read (IDA, 1.7.104, 2026-12-11, `actor-state.md`,
  "Death's graph and speech flags").* A Reanimate
  effect's start sets the graph's flag itself (`ReanimateEffect::Start` 34750: `flags2 |= 0x100`). *Read (IDA,
  1.7.104, 2026-12-03, `reanimate.md`).* An NPC's speech flag is set by its own AI update while it is alive, not
  knocked down and not unconscious (`Actor` vfunc 0x99). *Stated in `actor-ai-and-copies.md` (the table of what
  `UpdateAI` runs), not said how.*
- **E3. A fresh player process has empty hands.** 40491 constructs one through 39107, which clears the two
  equipped object pointers. *Read (IDA, 1.7.104, 2026-12-12, [player death](../../re/systems/rewrite-death.md)).*
  Worn marks are separate ([actors](actors.md) E5). Equipping without taking the item off first can leave
  a stale worn mark. *Stated in the former `PlayerCharacterHooks.cpp`.*
- **E4. `Actor::CastPermanentMagic` 38753 casts the base's abilities, not the ones added in play.** It casts the
  base NPC's spell list, the race's, the spells of the quest aliases holding the actor and one default spell (through
  `MagicCaster` 34402, the caster's permanent cast), and never walks `Actor::addedSpells`, where `Actor::AddSpell`
  38716 records them ([actors](actors.md)'s E11). *Read (IDA, 1.7.104, 2026-12-11, `actor-values.md`, "Adding a
  spell casts an ability; an invisibility's end").*

A dead player's Journal still opens and loads ([spectating](spectating.md) E1): that is how the host picks the save.
