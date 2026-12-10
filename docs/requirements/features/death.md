# Death

An actor dying, going down or getting up again, and what a player's own death means while others play on.

## The same on every game

What the general rules cover here ([the same on every game](../general/same-on-every-game.md),
[arriving later](../general/arriving-later.md), [once](../general/once.md)):

- **Whether an actor lives** (alive, bleeding out, dead, turned to ash, raised) is listed in [actors](actors.md);
  what its body holds in [items](items.md); how the body lies in [physics](physics.md).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A death comes after everything the actor did before it,** on every game.
- **R2. A player's death is a real death, and the dead player watches.** No reload: its character lies dead on
  every game. The dead player watches a living one, acts on nothing and goes where the party goes.
- **R3. It comes back once no living player has fought for a short while** (ten seconds), and no sooner. It stands
  beside a living player, whole, with all it carried and held.
- **R4. When every player is dead, the party is wiped and the host picks the save.** Nothing loads by itself; the
  host loads a save of its choice and the whole party is back in it alive, each with their own character.

Checked by: once `GameTests "[death]"`, `"[death][values]"`, `HostAuthorityTests "[Values]"`, on the duo
`death-stage-runs-once`; R2 `GameTests "[death]"`, `"[death][friendly-fire]"`, `"[travel][death]"`, on the duo
`death-spectate-host`, `death-spectate-guest`, `friendly-fire-kill`, `spectator-watches-kill-move`; R3 `GameTests
"[death]"`, `"[death][travel]"`, `HostAuthorityTests "[death]"`, on the duo `guest-respawns-beside-host-at-wall`,
`revived-guest-gets-up`; R4 `GameTests "[death][join]"`, on the duo `death-wipe-host-loads`. Nothing checks R1 by
itself, a death by a fall or a script's kill, or which living player a dead one returns beside when they stand
apart (R3).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Skyrim reloads when its player dies.** `PlayerCharacter::UpdateDeathReload` 40748 counts
  `fPlayerDeathReloadTime` (5 s) down while the player is dying or dead, then loads the most recent save or quits
  to the main menu. *Read (IDA, 2026-10-26, `docs/re/ida_notes.tsv`).*
- **E2. A dead player can open the Journal and load, and cannot save.** `MenuOpenHandler::ProcessButton` 52249
  closes the Tween menu, Wait, the Map and the inventory, magic and skills keys to a dying or dead player, not the
  Journal; `CanSaveGame` 35734 is false for one. *Read (IDA, 1.7.104, 2026-11-16 and 2026-12-04, `save-game.md`).
  Measured 2026-12-04: a dead host's quicksave wrote no save, 5 of 5.*
- **E3. At zero health an actor's own game sends it down or queues its kill.** `HandleHealthDamage` 38606 passes to
  38631: bleedout for an essential or protected actor, else `QueueKill` 37316, which stores the killer.
  `CanBeKilledBy` 37229 lets a reanimated actor be killed, never an essential one or a child, and a protected one
  only when the attacker is the player. *The path stated in `actor-ai-and-copies.md` (2026-10-13), not said how;
  37229 read (IDA, 2026-11-22, `dev-commands.md`).*
- **E4. `Actor::Resurrect` 37321 restores health alone of the three pools and zeroes the actor's state** (its knock
  state too). *Read (IDA, 1.7.104, 2026-11-18 and 2026-11-23, `physics.md`, `actor-values.md`).* It dispels every
  effect, abilities too, and leaves the player's skeleton in its death ragdoll and its camera in the bleedout
  state. *Stated in `physics.md`, not said how.*
- **E5. A raised body is alive without a resurrection or a death event.** `ReanimateEffect::Start` 34750 restores
  health and plays the get-up; at its end `Character::FinishReanimate` 38820 sets life state 4, which `IsDead` 37483
  reads as alive, only for an actor whose process names its reanimator; the effect's end queues a normal kill
  (34751). *Read (IDA, 1.7.104, 2026-12-03, `reanimate.md`). Measured the same day
  (`reanimated-npc-stands-on-copies`): a game's actor with no reanimator stood up and stayed dead, life state 2.*
- **E6. An ash or goo death takes the actor's 3D away.** `Actor::SetCriticalStage` 37615 stores the stage and
  `ApplyCriticalStage` 37616, at its end stage (2 or 4), stops the middle process, clears the 3D and kills an actor
  not yet dead; Skyrim's own disintegrate effects need the player as caster, so never do it to the player. *Read
  (IDA, 1.7.104, 2026-11-22, `death-disintegrate.md`). Measured the same day: a game whose own player lost its 3D
  never finished its frame; why was not read.*
- **E7. A dying actor's drawn weapon becomes an item in the world.** `Actor::KillImpl` 37896 calls
  `DropHeldItemsOnDeath` 37320: the shield, the ammo or torch and each hand's drawn weapon leave the inventory as
  references owned by the player (20198). *Read (IDA, 1.7.104, 2026-11-05, `death-drops.md`). Measured the same day:
  a player's death left one sword on each game, still there after it stood up.*

Not listed: the fall's push at death (38630) and a lying body's layer (physics), how a kill move queues its kill
(kill moves), what a frozen actor's death does (a harness case). Those belong to other files or constrain nothing here.

## Open questions

- **A player who joins a wiped party** arrives alive among the dead. Does the wipe stand until the host loads?
- **What a death costs.** Skyrim's resurrection drops every active effect. Should a blessing, a potion or a disease
  survive, and with how much health does the player stand?
- **Being brought back by someone.** Healing does not; a resurrection by a script or the console, or a Reanimate
  spell cast on a player's body, was never decided.
- **A dead player's weapon** stays in its hand today. Should it fall as in Skyrim?
