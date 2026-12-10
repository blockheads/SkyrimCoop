# Death

An actor dying, going down or getting up again, and what a player's own death means while others play on.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. How a body lies
and is dragged is physics, a kill move its own file, who gets the kill combat, the items themselves items.

- **R1. An actor is dead on every game, or on none.** Whatever kills it (a blow, a spell, a fall, a script, the
  console), it dies once, after everything it did before it. Going down without dying (an essential or protected
  actor's bleedout), turning to ash, and being resurrected or raised happen on every game too.
- **R2. A dead actor's body is there for every player.** It can be looted on every game and holds the same things.
  A player who joins or arrives later finds each actor dead, down, raised or alive as it is now.
- **R3. A player's death is a real death, and the dead player watches.** No reload: its character lies dead on
  every game. The dead player watches a living one, acts on nothing and goes where the party goes.
- **R4. It comes back once no living player has fought for a short while** (ten seconds), and no sooner. It stands
  beside a living player, whole, with all it carried and held.
- **R5. When every player is dead, the party is wiped and the host picks the save.** Nothing loads by itself; the
  host loads a save of its choice and the whole party is back in it alive, each with their own character.

Checked by: R1 `GameTests "[death]"`, `"[death][values]"`, `"[reanimate]"`, `"[resurrect-events]"`,
`"[death][magic]"`, `HostAuthorityTests "[Values]"`, on the duo `death-stage-runs-once`, `death-host-npc`,
`reanimated-npc-stands-on-copies`; R2 `GameTests "[reanimate][join]"`, `"[container-transfer]"`, on the duo
`reanimated-npc-kept-on-rejoin`, `guest-loot-menu-follows-corpse`; R3 `GameTests "[death]"`,
`"[death][friendly-fire]"`, `"[travel][death]"`, on the duo `death-spectate-host`, `death-spectate-guest`,
`friendly-fire-kill`, `spectator-watches-kill-move`; R4 `GameTests "[death]"`, `"[death][travel]"`,
`HostAuthorityTests "[death]"`, on the duo `guest-respawns-beside-host-at-wall`, `revived-guest-gets-up`; R5
`GameTests "[death][join]"`, on the duo `death-wipe-host-loads`. Nothing checks a death by a fall or a script's
kill, an essential or protected NPC going down and recovering, or an NPC's ash pile (R1), or which living player a
dead one returns beside when they stand apart (R4).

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

- **A player who joins a wiped party** arrives alive among the dead. Does the wipe stand until the host loads, or
  does the party live again? The tests only say that a joiner who then dies waits too.
- **What a death costs.** Items, hands and abilities come back; Skyrim's resurrection drops every active effect (E4)
  and no source says whether a blessing, a potion or a disease should survive, or with how much health it stands.
- **Being brought back by someone.** Healing does not; a resurrection by a script or the console, or a Reanimate
  spell cast on a player's body, was never decided.
- **Protected NPCs.** Skyrim lets only "the player" kill one (E3). Is any player's blow the player's, or only the
  host's? Nothing states or checks it.
- **A dead player's weapon** stays in its hand today; `docs/ideas.md` wants it to fall as in Skyrim, out of reach,
  and be given back. Which look is the requirement?
