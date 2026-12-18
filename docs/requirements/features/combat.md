# Combat

Hits and what they do: who is hit, what it costs them, who an NPC fights, and what a fight shows and earns each
player.

## From the general rules

What the [general rules](../general/) and [the party](../party/) already say that applies here:

- **An actor's values and its state in a fight** are listed in [actors](actors.md).
- **A shot in flight:** every game sees it fly and its victim react.
- **A blow lands as the player it concerns saw it** ([own game first](../general/own-game-first.md) R3, which says
  whose game judges it): a player's swing, shot or spell hits what it hit on that player's own game, another player
  included; an NPC's blow at a player, or the world's, lands if it reached that player on its own game.
- **A blow between players earns the attacker nothing** ([between players](../party/between-players.md) R3): no
  experience, no crime, no kill counted. A heal earns as any heal does
  ([each player's own](../party/each-players-own.md) R5).
- **A hit is one hit** ([once](../general/once.md)): the victim loses one hit's damage, reacts once (a stagger, a
  recoil) and its scripts hear one hit, from the actor who struck.
- **The party is in a fight while any player is** ([the party's](../party/the-partys.md) R7).

## Requirements

Only what this feature adds beyond the [general rules](../general/) and [the party](../party/).

- **R1. An NPC goes for the player who hurt it most.** That is its claim in [which player](../party/which-player.md);
  where no player has hurt it, the ladder there gives the nearest. Recent hurt counts for more than old hurt, so a
  player who keeps at it can pull the NPC off another; and it does not switch hit for hit: it stays on its target
  until another player has clearly hurt it more. Two players trading like blows leave it on the one it has; a
  target that dies, leaves or hides from it is dropped at once ([which player](../party/which-player.md) R4).
- **R2. A player in combat sees it as Skyrim shows it:** on the compass the red dot of each enemy that is after it,
  the music, no waiting or fast travel, and the health bar of what it strikes, at once.

Checked by: a blow as its player saw it `UnitTests "[HitRules]"`, `GameTests "[combat]"`, on the duo
`client-melee-kill-credit`, `flames-client-hits-host-npc`; a hit is one hit `GameTests "[friendly-fire]"`,
`"[melee-stagger]"`, `HostAuthorityTests "[Values]"`, `"[Combat]"`, on the duo `friendly-fire-guest-lands-once`,
`friendly-fire-host-lands-once`, `melee-bash-staggers-hosts-victim`, `storm-call-bolts-reach-guest`; R1 `GameTests
"[party-aggro]"`, `UnitTests "[party-aggro]"`, on the duo `party-aggro-host-first`; R2 `GameTests "[compass]"`, on the
duo `compass-enemies-on-guest`, `party-aggro-host-first` (the refused wait and fast travel of the player the NPC is
not after, on each game). Nothing checks the combat music (R2),
a player far from the fight being in combat, or that hurt alone decides among players who have hurt an NPC (R1:
today nearness is weighed with the hurt and can outweigh it). For the world's blow at a player the fast tests hold
both answers ([own game first](../general/own-game-first.md)'s "Nothing checks").

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. Every hit runs through the same three functions.** A swing's `HitFrame` (42828, 38603) and an actor's arrow
  (44218) pass `DealDamage` 38627, then `ProcessHit` 38586, then `DoDamage` 37335. A spell's damage reaches 37335
  through `ValueModifierEffect` 35086; an explosion, a trap (`DoTrap1` 37509) and a body's impact enter at 38586; a
  fall or drowning at 37335 with no hitter. 37335 applies its game's difficulty multiplier (26503). *Read 2026-12-07
  (IDA, 1.7.104, `combat-damage.md`).*
- **E2. A swing's hit starts from its clip, on the game playing the clip.** `HitFrame` is an event of the attacker's
  animation; its handler (42828) checks only that the actor is alive and runs the hit there. An NPC with a combat
  target (`Actor+0x104`) hits that actor or nobody (47272). *Read 2026-12-07; 47272 read and measured 2026-11-18 (a
  wolf hit its target past a nearer actor in front of it).*
- **E3. A hit's damage, reaction, script event and experience are made together.** 38627 gives the attacker's skill
  use and the impact; 38586 the reaction (the stagger, 37710) and the call to 37335. *Read 2026-11-27 (IDA,
  `player-mount.md`). Measured 2026-12-08: a game where the hit was stopped at 38627 or 38586 raised no hit event,
  and its script counting hits never heard one (`vilkas-counts-client-hits`).*
- **E4. An NPC picks its target among its combat group's targets.** `SelectTarget` 47191 keeps its target while it
  lives and is one of them, else picks (47195) among those it has detected, by distance, recent hits and attackers.
  Nothing on that path asks whether a candidate is the game's own player (47196). *Read 2026-11-04 and 2026-11-05
  (IDA, 1.7.104). Measured: with the host's player dead, a bandit turned on the guest's character.*
- **E5. A fight takes targets one actor at a time.** `Actor::StartCombat` 38561 adds only the actor it is given;
  `CombatGroup::AddTarget` 44704 refuses one unless every member may attack it (44708, the reaction through 37534);
  a fight under way takes another through the NPC's detection (39765, 39747). *Read 2026-11-17 (IDA, 1.7.104).
  Measured (`guest-trips-platform-guard`): a guard a script set on one player never took the other beside it.* The
  grudges Skyrim keeps for "the player" (a crime, `kAngryWithPlayer`, an enemy faction) are on a game's own player.
  *Stated in `combat-targets.md`, not said how.*
  `fUnk_Attacked` 38626 counts friendly hits only for an attacker that is this game's player (`g_thePlayer`) on its
  ally, friend or commanded actor: at or under the allowance (`iFriendHitNonCombatAllowed` 370673,
  `iFriendHitCombatAllowed` 370670, `iAllyHitNonCombatAllowed` 370679, `iAllyHitCombatAllowed` 370676; 1000 with form
  flag `0x100000`) the victim only says its line. Any other attacker has no count: the assault (39359) follows at
  once, and only when `Actor::CanAttackActor` 37532 (through `ShouldAttack` 37534) allows it or the attacker is doing
  a favour. `kAngryWithPlayer` (37463) is set outside 38626: in 37425 for a `g_thePlayer` attacker, and in 39359.
  *Read (IDA, 1.7.104, 2026-12-11, `combat-targets.md`, "Who counts as attacked, and the friendly-hit count");
  39359's read 2026-11-17 (same note).*
  `ShouldAttack` 37534 in mode `0xFF` attacks a target that is not the player when the target's combat group
  targets the asker (`IsCombatTarget` 38571) and the target is not fleeing (37577), unless it is an ally or a
  friend; the player's own group never counts there. *Read (IDA, 1.7.104, 2026-11-29, `combat-targets.md`, "A
  player's copy"). Measured the same day (`guest-crime-flags`): it answered yes about a guest's character on the
  host's game at reaction 0, not angry and in no enemy faction, after the fine was paid.*
- **E6. A player's combat state is counted from the combat groups that list it.** `PlayerCharacter::UpdateInCombat`
  41238 sets the player's flag while any group has it among its targets (41261) or its own group has targets; any
  other actor's `IsInCombat` 38562 asks its combat controller. The compass's red dots are the members of those same
  groups (41240; 51612 shows the first 16), with no test of detection, hostility or distance. *Read 2026-11-29 and
  2026-11-24 (IDA, 1.7.104). Measured (`compass-enemies-on-guest`): a game with no group listing its player showed
  no dot.*
- **E7. Each game regenerates every living actor it has, each frame, at a rate that asks whether it is in combat**
  (38451 to 38453 through 38459; `GetActorValueRegenRate` 38460 multiplies by the combat settings). *Read 2026-10-11
  (IDA, 1.6.1170) and 2026-11-23 (1.7.104). Measured (`copy-regen-rate-in-combat`): one wolf's stamina rate 10.25
  on one game and 3.59 on the other.*
- **E8. What fortifies a pool is a temporary modifier beside its permanent value.** `GetPermanentValue` leaves it
  out (38469 reads it), and restoring damage heals no further than the two together. *Stated in
  `fortified-copy-pools.md`, the query checked against CommonLibSSE-NG, not said read. Measured 2026-10-30: one NPC's
  magicka 205 on one game and 175 on the other, permanent 175 on both.*
- **E9. `CombatManager` grows its groups array under `StartCombat`'s spinlock, and warping an actor stops its fight.**
  `Actor::StartCombat` 38561 holds spinlock `403935` around `CombatManager::StartCombatGroup` 46873, `JoinCombatGroup`
  46874, and storing the actor's combat controller; the combat job grows the manager's groups array in `46899` without
  taking the manager's `+0x18` lock, and group IDs are reused array slots. Moving an actor through `MoveTo_Impl` 56626
  calls `Actor::WarpTo` 37313 with `resetAI = 1`, which queues task 43 (36960) to call `Actor::StopCombat` 38566 and
  free the actor's combat controller on the task pool. *`403935` and `46899` read (IDA, 1.7.104, `combat-targets.md`,
  "Rules from the PR #130 review", date not recorded); `56626`, `37313`, `36960`, and `38566` read (IDA, 1.7.104,
  2026-12-05, `combat-targets.md`, "Foes left behind, and a warp") and the stop measured 31 ms after the move.*
- **E10. The HUD can refuse the enemy's health bar for an actor whose health is still full.** The meter's message
  (52844) is judged in `EnemyHealth` 51672: the actor is shown only when its combat group targets the player or its
  health is damaged; an actor at full health not fighting the player is refused. *Read (IDA, 1.7.104, 2026-12-11,
  `combat-targets.md`, "Who counts as attacked, and the friendly-hit count").*

Not listed, said in another file: skill experience worked out inside the player's own game ([the
party's](../party/the-partys.md)'s E3). Not listed: how an NPC closes on its target and starts a swing (0x140882350,
49170), what makes an actor read as fleeing (37577), and an essential NPC's recovery. Those are Skyrim's own
behaviour, the base, or constrain how a game is told, not what a player sees.