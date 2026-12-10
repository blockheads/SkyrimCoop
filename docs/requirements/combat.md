# Combat

Hits and what they do: who is hit, what it costs them, who an NPC fights, and what a fight shows and earns each player.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. Kill moves, dying,
spells themselves, crime and ragdolls have their own files.

- **R1. What a player sees land, lands.** A player's swing, shot or spell hits what it hit on that player's own game.
  A blow at a player (an NPC's swing, a trap) lands if it reached that player on its own game.
- **R2. A hit counts once, on every game.** Whatever dealt it and whoever took it: the victim loses one hit's
  damage, reacts once (a stagger, a recoil) and its scripts hear one hit, from the actor who struck. Every game sees
  the shot fly and the victim react.
- **R3. An actor's values and its state in a fight are the same on every game.** Health, magicka and stamina as they
  fall and come back; whether it is in combat, whom it fights, whether it blocks. A player in combat sees it as
  Skyrim shows it: red dots on the compass, the music, no waiting or fast travel.
- **R4. Players can hurt each other.** A player's weapon, spell or shout does to another player's character what it
  does to an NPC. No NPC takes a side over it, and it earns nothing.
- **R5. NPCs fight the party as one.** An NPC that fights one player is every player's enemy, and goes for the
  nearest player it has detected. A player it has not detected stays hidden from it.
- **R6. What a fight earns goes to who earned it.** A blow's skill experience is the striker's alone; a kill is the
  killer's on every game.

Checked by: R1 `UnitTests "[HitRules]"`, `GameTests "[combat]"`, on the duo `client-melee-kill-credit`,
`flames-client-hits-host-npc`; R2 `GameTests "[friendly-fire]"`, `"[melee-stagger]"`, `HostAuthorityTests
"[Values]"`, `"[Combat]"`, on the duo `friendly-fire-guest-lands-once`, `friendly-fire-host-lands-once`,
`melee-bash-staggers-hosts-victim`, `storm-call-bolts-reach-guest`; R3 `GameTests "[values]"`,
`"[fortified-pools]"`, `"[copy-combat]"`, `"[compass]"`, on the duo `enchanted-npc-pools-match-owner`,
`copy-in-owners-combat`, `compass-enemies-on-guest`, `copy-regen-rate-in-combat`; R4 `GameTests "[friendly-fire]"`,
on the duo `friendly-fire-host-firebolt`, `friendly-fire-kill`; R5 `GameTests "[party-aggro]"`, `UnitTests
"[party-aggro]"`, on the duo `party-aggro-host-first`, `guest-angers-ally-party-enemy`,
`host-dies-guest-still-fought`; R6 `GameTests "[combat]"` (the kill), on the duo `client-melee-kill-credit`,
`client-spell-kill-credit`, and `xp-stays-personal` alone for experience (a baseline). Nothing checks the combat
music or the refused wait and fast travel on a guest (R3), that a block lowers a hit from another game (R3), or
that friendly fire earns nothing (R4).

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
- **E9. Skill experience is worked out inside the player's own game.** A use passes
  `PlayerCharacter::AddSkillExperience` 40488 into `PlayerSkills::AdvanceSkill` 41561, which applies that player's
  use multipliers and perks (entry point 22); trainers and books (41562) do not pass 40488. *Read 2026-10-19 (IDA,
  1.6.1170, `experience.md`).*

Not listed: how an NPC closes on its target and starts a swing (0x140882350, 49170), what makes an actor read as
fleeing (37577), an essential NPC's recovery, and a moved actor's fight being stopped (37313). Those are Skyrim's own
behaviour, the base, or constrain how a game is told, not what a player sees.

## Open questions

- **Nearest, or who hurt it most?** The decision says the nearest player; the tests also let a player who deals more
  damage draw an NPC off a nearer one, as Skyrim's own scoring does (E4). Which stands when they disagree?
- **Whose moment counts for a block or a dodge?** R1 takes the attacker's view. A victim who raised its shield or
  stepped away on its own game just before is still hit; no source says whether its block then counts.
- **One player in a fight, the others not:** the wait is shared and saving is the host's. Does one player's fight
  stop the party's wait, the host's save or another player's fast travel? Sources only give each player its own state.
- **Rewards counted by kills** (a quest's "kill N", a kill count, a mod's experience for kills): the killer's only
  (R6), or everyone's who fought?
- **Friendly fire has no switch,** and no NPC reacts to it. Is a party setting wanted, and does "no NPC" include the
  victim's own follower or summon?
