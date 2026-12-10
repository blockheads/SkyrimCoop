# Between players

Part of the party model: who owns what when several players are the one Dragonborn. This file says what one player's
character is to another player: what two players can do to each other directly, and what they cannot.

## Requirements

To the world the party is one player; to each other the players are separate people. What a blow is and what it
costs is [combat](../features/combat.md)'s and [magic](../features/magic.md)'s; this file only says that it reaches a
player, and what follows from it.

- **R1. Players can hurt each other, always.** A player's swing, shot, bash, spell, shout or kill move does to another
  player's character what it does to an NPC: the damage, the stagger, the knock-down, the death. A helping spell (a
  heal) reaches it too. There is no switch. It lands as the attacker saw it, and the struck player's block counts
  ([a player's own game first](../general/own-game-first.md)).
- **R2. Three blows do not land as on an NPC.** Players riding one horse do not hit each other: a blow from the
  saddle passes through the other rider to what is beyond, and no kill move pairs the two. A player in a kill move
  is taken by no second one, and of two players' kill moves on each other one plays
  ([kill moves](../features/kill-moves.md)). A player turned to ash dies with its body kept: no ash pile, and it
  comes back whole.
- **R3. It stays between the two.** A blow or a kill between players is no crime: no bounty, no witness, no guard.
  No NPC takes a side or turns on the attacker. It earns the attacker nothing: no skill experience, no kill counted.
  A player killed by another dies a real death ([death](../features/death.md)), and every game is told who killed it.
- **R4. A player's character offers nothing to use.** Under another player's crosshair a living player shows no
  Talk, no Pickpocket and no other prompt, and Activate on it does nothing; its dead body offers only to be dragged
  (R6). No player opens or changes what another carries, alive or dead. To give something, a player drops it or
  leaves it in a container.
- **R5. A player's character is solid, like any actor.** It stands in the way where it stands
  ([movement](../features/movement.md)). Only those who arrive on one spot together (the players, and a follower
  that lands on it) pass through each other, each until it has stepped off; nobody is pushed from where it stands.
- **R6. A dead player's body can be dragged, by any player.** Held and pulled as an NPC's body is, as far and as
  easily. It lies where it was left on every game, the dead player's own too.
- **R7. Players do not detect each other.** A sneaking player watched only by another player stays hidden: its
  stealth eye stays shut, and the other player is no witness to its crime. Detection is the NPCs' alone
  ([stealth](../features/stealth.md)).

Checked by: R1 `GameTests "[combat][friendly-fire]"` (a sword between host and guest and between two guests, an
explosion, a reflection), `"[magic][friendly-fire]"`, `"[friendly-fire][melee-stagger]"`,
`"[death][friendly-fire][magic]"` (a shout that kills), `"[combat][friendly-fire][kill-move]"`, `UnitTests
"[HitRules]"`, `"[EffectRules]"` (a heal with its caster's perks, the rule only), `HostAuthorityTests
"[Values][Magic]"`, on the duo `friendly-fire-guest-lands-once`, `friendly-fire-host-lands-once` (a sword, an arrow
and a Firebolt each way), `friendly-fire-host-firebolt`, `melee-bash-staggers-hosts-victim`,
`fus-ro-dah-host-hits-guest`, `fus-ro-dah-guest-hits-host`, `kill-move-kills-guest`, `kill-move-runs-full-length`;
R2 for the riders `UnitTests "[HitRules]"`, `GameTests "[mounts][passengers][friendly-fire]"`, on the duo
`riders-hit-through-each-other`, for the kill moves `GameTests "[combat][friendly-fire][kill-move]"`, on the duo
`kill-moves-cross`, for the ash `GameTests "[death][friendly-fire][magic]"`, on the duo
`shout-disintegrates-lying-host`; R3 `GameTests "[combat][friendly-fire]"` (only that the struck player's own game
runs no NPC's reaction for it), `"[death][friendly-fire]"` and `HostAuthorityTests "[Session]"` (the death and the
killer's name; an NPC's kill names no one), on the duo `friendly-fire-kill`; R4 `UnitTests "[dialogue]"` (the talk
and prompt rules), `GameTests "[dialogue][copies][crosshair]"`, `"[death][items]"`, `HostAuthorityTests
"[Dialogue]"` (talking to a player's character is refused), `"[Purse]"`, `"[PartyItems]"` (no game changes another
player's gold or items), on the duo `no-prompt-over-players`, `host-cannot-loot-guest`, and for a gift by a drop
`GameTests "[items][loose]"`, on the duo `host-drop-reaches-guest`, `guest-drop-reaches-host`; R5 `UnitTests
"[arrival-stack]"`, `GameTests "[load][join][arrival-stack]"`, `"[travel]"` (the flow that brings three players onto
one spot), on the duo `party-stacks-on-arrival`, `follower-lands-on-guest`; R6 `GameTests
"[physics][death][corpse-drag]"`, `HostAuthorityTests "[Physics][corpse-drag]"`, `UnitTests "[PartyItems][death]"`
(what a dead player still holds neither weighs nor collides), on the duo `guest-drags-dead-host`,
`host-drags-dead-guest`; R7 `GameTests "[stealth][copies]"`, on the duo `other-player-looking-leaves-eye-hidden`.

Nothing checks: a heal on another player in a flow or on the duo, a block lowering another player's blow, or a lasting
effect (a burn, a poison, a paralysis) (R1); a shot from the saddle past the other rider (R2); that a blow between
players charges no bounty, calls no guard, draws no follower or summon in, gives no experience and counts no kill (R3:
all of it but the struck player's own reaction); the missing Search prompt over a dead player on the duo, a guest
pressing Activate on the dead host, or the dead body's prompt, where the two fast tests disagree (`UnitTests
"[dialogue]"` has it offer the drag, `GameTests "[dialogue][copies][crosshair]"` has it empty) (R4); a player walking
into, standing on or blocking another: solid is checked only against NPCs, in movement's tests (R5); a guest dragging
another guest on the duo, or what a drag is when the dead player comes back (R6); a crime done before another player's
eyes alone, on the duo (R7).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what bears on two players: what Skyrim does with any actor under its
player's crosshair, in its swing or in its way.

- **E1. Skyrim offers one prompt over an actor, the first that applies.** `TESNPC::GetActivateText` 24716: Search
  over a dead one with items, Pickpocket for a sneaking player (race flag 0x800000), Talk only if
  `Actor::CanTalkToPlayer` 37469, else none. The press (`TESNPC::Activate` 24715) opens the container menu on a dead
  actor, the pickpocket menu when sneaking, else the greeting. The crosshair shows nothing, no name either, over a
  reference whose prompt is refused (`PlayerCharacter::UpdateCrosshairs` 40621). *Read 2026-11-23 (IDA, 1.7.104,
  `dialogue.md`, "No talking to players"). Measured the same day: each game read "Talk" and the name over the other
  player's character, and a sneaking player "Pickpocket"; Search over a dead player was not measured.*
- **E2. A held Activate grabs an actor only once it is dead, by the bone under the crosshair.**
  `PlayerCharacter::StartGrabObject` 40552 and `CreateMouseSprings` 40555 refuse a living actor and a bone that is
  keyframed or fixed. The pull weakens with the mass of everything under the body's 3D, what its hands hold
  included (26020), and the hold lets go once stretched past 96 units (40556). *Read 2026-11-27 (IDA, 1.7.104,
  `physics.md`, "Dragging a corpse"). Measured 2026-12-05, one game with no session, 1 s pulls: a stripped bandit's
  body moved 46 to 69 units (6 of 6), with a shield or a two-hander in its hands 9.4 and 0.7.*
- **E3. A swing spares its swinger and its swinger's own mount, nobody else.** `PickSwingTarget` 47272 walks the
  actors in reach and skips only those two; the reach sweep (38628) leaves out one collision group and a
  projectile's hits (44204) its shooter's; `DealDamage` 38627 is then the whole hit on whoever was picked. *Read
  2026-11-27 and 2026-11-28 (IDA, `player-mount.md`). Measured before any rule of ours: each of seven swings from
  the saddle took 7.3 health from the player riding along, and a wolf 15 degrees off the swing took 0 and 1 of 4.
  Measured too: the rider who does not drive draws no weapon, and nobody casts from a horse.*
- **E4. Walking into a character is loud, unless it is a teammate.** `PlayerCharacter::Update` gives its own player
  the loud sound level (100) for 5 s (`Actor::SetActionValue` 37711) when its controller bumped a character that is
  not a teammate. *Read 2026-11-21 (IDA, 1.7.104, `stealth.md`, "A player's noise"). Measured the same day (the duo,
  an inn): a player's own game read it at noise 100 while the other game read its character at 0.*
- **E5. An actor standing on a player's spot pushes it off.** *Measured 2026-11-03 (`follower-lands-on-guest`): a
  follower moved onto a player's arrival spot pushed that player 27 units out. Measured 2026-12-05: two players'
  characters loaded onto one spot pushed each other about 1,100 units, until a wall (`player-travel.md`). The code
  is not read.*
- **E6. Some of Skyrim's spells ask whether its player cast them.** An effect's conditions are judged with the
  caster handed in (magic's E1), and over the duo's plugins (vanilla, the DLC, Creation Club, the unofficial patch)
  110 effect conditions test that caster and 120 test `PlayerRef`: the Destruction perks' extras (Intense Flames,
  Deep Freeze, Disintegrate), the Impact stagger, and `GetIsID Player` on Unrelenting Force and Frost Breath.
  `GetIsID` 21487 compares the base form. *Read 2026-11-23 (IDA, 1.7.104, `conditions.md`); the counts are stated
  there, from the plugins' records.*

Not listed, said in the feature files: a hit's path, its reaction and its experience made together, and a swing's hit
starting from its clip ([combat](../features/combat.md)'s E1 to E3); a kill's killer stored with the kill, Skyrim's
own effects never turning its player to ash, and a dying hand's weapon dropped ([death](../features/death.md)'s E3,
E6, E7); the stealth eye counting every nearby actor that is no teammate, no summon and not flagged off it
([stealth](../features/stealth.md)'s E2); crime kept only for a game's own player ([crime](../features/crime.md)'s
E1); a kill move started at the swing ([kill moves](../features/kill-moves.md)'s E1). Left out as not read in the
notes: what Skyrim does when an ally is struck (its allowance of friendly hits is only named), and whether a blow on
an actor Skyrim does not take for its player is reported as an assault. How a horse takes a rider is mounts'.

## Open questions

- **Spells Skyrim never aims at its player:** a player can be the target of calm, fear, frenzy or paralysis. What
  does each do to a player, and does another player see an invisible one?
- **When the two games disagree.** The attacker saw its blow land; the defender saw itself step clear. Both are
  trusted ([own game first](../general/own-game-first.md)). Today the attacker's view stands. Is a dodge lost?
- **Followers and summons.** No NPC takes a side (R3), yet a summon fights its caster's enemies. Does a struck
  player's summon or the party's follower stay out? And is a player who strikes another's summon the party's enemy?
- **The difficulty setting.** Skyrim's damage function applies its game's difficulty multiplier (combat's E1). A
  blow between two players passes two games: scaled for the attacker, for the struck player, both or neither?
- **Bumping into each other.** Skyrim makes its player loud for walking into anyone but a teammate (E4). Should
  brushing past another player be heard by the NPCs around?
- **A player's name under the crosshair.** With no prompt a living player shows no name either (E1), and its dead
  body reads "Disrespect" today. Should the name, and its health when struck, show, and what should the body say?
