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
  any of them serves). Dying costs it its timed effects (a potion's, a blessing's, a spell on it) and nothing else. It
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
`death-wipe-host-loads`. Nothing checks which living player a dead one returns beside when they stand apart, which
effects are lost and which kept (R2), or R4.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. `Actor::Resurrect` 37321 restores health alone of the three pools and zeroes the actor's state** (its knock
  state too). *Read (IDA, 1.7.104, 2026-11-18 and 2026-11-23, `physics.md`, `actor-values.md`).* It dispels every
  effect, abilities too, and leaves the player's skeleton in its death ragdoll and its camera in the bleedout
  state. *Stated in `physics.md`, not said how.*

A dead player's Journal still opens and loads ([spectating](spectating.md) E1): that is how the host picks the save.
