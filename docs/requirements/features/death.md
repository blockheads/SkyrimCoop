# Death

An actor dying. What a dead player then does is [spectating](spectating.md); how it ends is [respawn](respawn.md).

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **Whether an actor lives** (alive, bleeding out, dead, turned to ash, raised) is listed in [actors](actors.md);
  what its body holds in [items](items.md); how the body lies in [physics](physics.md).
- **A death comes after everything the actor did before it,** on every game ([once](../general/once.md) R3).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. A player's death is a real death.** No reload: its character lies dead on every game.
- **R2. A dead player's drawn weapon stays its own.** Whether it falls or stays in the hand, nobody else can pick
  it up, and the player has it again when it comes back.

Checked by: once `GameTests "[death]"`, `HostAuthorityTests "[Values]"`, on the duo `death-stage-runs-once`; its order
`GameTests "[death][values]"`; R1 `GameTests "[death]"`, `"[death][friendly-fire]"`, on the duo
`death-spectate-host`, `death-spectate-guest`, `friendly-fire-kill`; R2 `GameTests "[death][items]"` (a drawn sword
stays in the dead player's hands, out of reach, and is its own again when it comes back). Nothing checks a death by
a fall or a script's kill, or, for R2, a weapon that falls from the hand.

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how.

- **E1. Skyrim reloads when its player dies.** `PlayerCharacter::UpdateDeathReload` 40748 counts
  `fPlayerDeathReloadTime` (5 s) down while the player is dying or dead, then loads the most recent save or quits
  to the main menu. *Read (IDA, 2026-10-26, `docs/re/ida_notes.tsv`).*
- **E2. At zero health an actor's own game sends it down or queues its kill.** `HandleHealthDamage` 38606 passes to
  38631: bleedout for an essential or protected actor, else `QueueKill` 37316, which stores the killer.
  `CanBeKilledBy` 37229 lets a reanimated actor be killed, never an essential one or a child, and a protected one
  only when the attacker is the player. *The path stated in `actor-ai-and-copies.md` (2026-10-13), not said how;
  37229 read (IDA, 2026-11-22, `dev-commands.md`).*
- **E3. A raised body is alive without a resurrection or a death event.** `ReanimateEffect::Start` 34750 restores
  health and plays the get-up; at its end `Character::FinishReanimate` 38820, the only caller of 37490, sets life
  state 4, which `IsDead` 37483 reads as alive, only for an actor whose process names its reanimator; the effect's
  end queues a normal kill (34751). *Read (IDA, 1.7.104, 2026-12-03, `reanimate.md`). Measured the same day
  (`reanimated-npc-stands-on-copies`): a game's actor with no reanimator stood up and stayed dead, life state 2.*
- **E4. An ash or goo death takes the actor's 3D away.** `Actor::SetCriticalStage` 37615 stores the stage and
  `ApplyCriticalStage` 37616, at its end stage (2 or 4), stops the middle process, clears the 3D and kills an actor
  not yet dead; Skyrim's own disintegrate effects need the player as caster, so never do it to the player. *Read
  (IDA, 1.7.104, 2026-11-22, `death-disintegrate.md`). Measured the same day: a game whose own player lost its 3D
  never finished its frame; why was not read.*
- **E5. A dying actor's drawn weapon becomes an item in the world.** `Actor::KillImpl` 37896 calls
  `DropHeldItemsOnDeath` 37320: the shield, the ammo or torch and each hand's drawn weapon leave the inventory as
  references owned by the player (20198). *Read (IDA, 1.7.104, 2026-11-05, `death-drops.md`). Measured the same day:
  a player's death left one sword on each game, still there after it stood up.*
- **E6. A body is searched only once its life state is dead.** An actor that dies is dying first, and the upkeep in
  its AI update takes it on to dead. For a high process, 37347 calls 39108, then 39637 checks for life 1 and an
  absent or expired timer before calling `Actor::KillImmediate` 37735. That sends the final death event and sets
  life 2. *Read (IDA, 1.7.104, 2026-12-12, [dying copies](../../re/systems/rewrite-pairs.md#finishing-a-dying-copy)).*
  A body still dying does not open to Activate. *Reported in the former `Code/hooks/Copy/Movement.cpp`.*

Not listed: the fall's push at death (38630) and a lying body's layer (physics), how a kill move queues its kill
(kill moves), what a frozen actor's death does (a harness case). Those belong to other files or constrain nothing here.
