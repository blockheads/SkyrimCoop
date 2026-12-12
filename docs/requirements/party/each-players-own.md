# Each player's own

Part of the party model: who owns what when several players are the one Dragonborn. This file is the list of what
belongs to one player and never to the party: what a player has, earns, pays, takes on and sees by itself.

## Requirements

These belong to one player. [Session](../features/session.md) requires that a player keeps its character across
leaving, coming back and the host's loads; R1 and R2 say what that character consists of.

- **R1. Its character.** How it looks and what it is called; its level, its skills and the progress toward each, its
  perks and the perk points it has yet to spend (but for a werewolf's and a vampire lord's, which the party shares,
  E4); its health, magicka and stamina and what it can carry; the spells and powers it learned itself. A change a
  player makes (the race menu, a level-up's choice, a perk taken) changes that character alone. What the story
  grants is [the party's](the-partys.md).
- **R2. What it knows and has set up.** The ingredient effects it has found and the enchantments it has learned; the
  skill a skill book raises and the spell a tome teaches, for the reader alone (the book is its own item, R3); its
  favourites and their number keys; whether it plays in first or third person; how often it has trained this level;
  its statistics. A player never finds another player's in their place.
- **R3. What it takes and what it makes.** What a player loots, picks up, buys, brews, forges or enchants is in that
  player's inventory alone; nobody else gets one. The exceptions are [the party's](the-partys.md): gold the story
  gives, a key, a story's gift, an item a quest holds.
- **R4. What it spends and what it sells for.** A purchase or training takes only the payer's gold, at the price its
  own Speech and perks set. A sale pays the seller alone (**new**).
  Gold a script of the world takes is the party's to pay ([a party payment](party-payment.md) R4;
  **new**). A dragon
  soul a player has is that player's to spend: the word it unlocks is unlocked for the spender alone.
- **R5. What it earns by its own doing.** The skill experience of a player's own use of a skill (a blow, a cast, a
  persuasion, a trainer's lesson, healing another player), and the levels it brings, are that player's and nobody
  else's. A kill is the killer's, the player who struck the last blow: every game names it, and so do the scripts
  the death runs ([who the player is](who-the-player-is.md) R2).
- **R6. What it takes on.** A potion drunk, a poison, a disease, a shrine's blessing, a standing stone, vampirism
  with its hunger, a beast form, a power's cooldown: only that character changes. The others see the change (a
  vampire's face, a werewolf) and are not changed by it. Only the story's cure is the party's
  ([the party's](the-partys.md) R2).
- **R7. Its summons.** A summon or a raised body is its caster's and counts against that player's limit alone: a
  player's second summon ends its own first, never another player's. What it does for its caster is
  [magic](../features/magic.md) R2.
- **R8. Its own screen.** A menu opens only for the player who opened it: its inventory, magic, skills, map and
  journal, a container, a book, a lock, a crafting station. What a dialogue line opens (barter, training) opens for
  the player who picked the line. A notice about a player's own action shows on that player's screen alone.
- **R9. Scripts on its body or screen.** A script that belongs to one player's character (an effect on it, a weapon
  or a piece of armour it has) or to its screen (a mod's menu, a key) works for that player alone. What such a
  script starts and keeps going is that player's own too: each vampire has its own hunger, each werewolf its own
  change. So is what it keeps count of in a global variable (a vampire's stage, E5): each player has its own value,
  but for the clock's variables, which stay the world's.
  The current [script dispatch path](../../re/systems/rewrite-scripts.md) lets a guest receive a plugin's
  event, a load event and a personal timer on an alias. An engine event on a quest alias alone cannot identify a
  personal quest. Guest scripts relying on such an alias for item, equip or location changes can miss those events.
  A character carries at most 16 bound personal quests and 64 scalar fields per quest. If an update changes the
  field set or a field's type, that quest keeps the destination game's values and timers. Other quests still load.
  A host save keeps the last guest report it accepted. Loading it can restore older hunger or disease if a
  change was still waiting for a guest check or delivery. Clock changes alone wait for the next full report.
  A placement gives the guest a local reference. Later calls such as `SetActorValue`, `SetPlayerTeammate` and
  `Delete` on that copy have no general relay to the host and their effects can disappear. A ticketed disable and
  a [validated NPC move](../../re/systems/rewrite-world-objects.md#console-and-npc-moves) have specific routes.
  Moving an arbitrary object this way remains unsupported.
- **R10. Whether it is hidden.** Each player is detected, or not, on its own; [stealth](../features/stealth.md) R1
  says by what.

Checked by: R1 `GameTests "[copy-looks]"`, `"[names]"`, `"[perks]"`, `"[copy-level]"`, `HostAuthorityTests
"[Player]"`, `"[Characters][perks]"` (each shows the others a player's own, and only its own), on the duo
`guest-changes-looks-in-session`, `guest-makes-character-then-joins`, `party-shows-levels`; R2 `GameTests
"[records][knowledge]"`, `"[records][load][join]"`, `UnitTests "[records][own-state]"`, `"[records][knowledge]"`, on
the duo `guest_keeps_own_state_on_reload` (favourites, effects and the view), and for the host alone
`host-ingredient-knowledge-control`, `host-enchantment-knowledge-control`; R3 `GameTests "[party-items]"` (ordinary
loot), `"[records][potions]"`, on the duo `chest-take-all`, `journey-first-session`; R4 `GameTests "[purse]"`,
`HostAuthorityTests "[Purse]"`, `GameTests "[dragonborn]"` (a soul spent), `"[join][dragonborn]"`, on the duo
`income-shared-spend-own`, `dialogue-picker-trains`, `follower-hireling`; R5 `GameTests "[rewards]"` (a picked
line's Speech), `"[dialogue][barter]"`, `UnitTests "[rewards]"`, `GameTests "[combat]"` (the kill), `UnitTests
"[tags][dragonborn]"`, on the duo `xp-stays-personal`, `dialogue-picker-gets-speech-experience`,
`dialogue-picker-trains`, `client-melee-kill-credit`, `client-spell-kill-credit`, `client-kill-move`; R6 `GameTests
"[vampirism]"`, `"[dragonborn]"` (a beast form), `"[perks][values]"` (a standing stone), `"[rewards]"` (a body's
buff), `"[magic][stamina]"` (a disease's effects), on the duo `vampirism-kept-across-rejoin`,
`client-beast-form-stays-client`, `host-beast-form-stays-host`, `shrine-blesses-client`, `ability-stays-on-copy`; R7
`GameTests "[magic][summon]"`, `HostAuthorityTests "[Summons]"`, on the duo `guest-summons-familiar` (whose the
summon is, not the limit); R8 `GameTests "[dialogue][barter]"`, `"[messages]"`, `UnitTests
"[party][route][barter]"`, on the duo `dialogue-picker-trains`, `chest-take-all`,
`dialogue-guest-barter-return-accepts-choice`; R9 `UnitTests "[own]"`, `"[party][system-quests]"`, `GameTests
"[vampirism][system-quests]"`, on the duo `client-beast-form-stays-client`, `host-beast-form-stays-host`,
`vampirism-kept-across-rejoin`; R10 `GameTests "[stealth]"`, `UnitTests "[DetectionRules]"`, on the duo
`guest-hidden-theft-host-seen`. Nothing checks a level-up's choice or a perk taken in the skills menu (R1); a
player's statistics, what a guest knows on the duo, or a book or a tome read (R2); that a bought, forged or
enchanted item reaches nobody else (R3); a soul spent on the duo, a price at the trader's own Speech, or a sale
paying the seller alone, or gold found or looted staying its finder's (today every gain of gold reaches every
player: `GameTests "[purse]"`, `"[container-transfer]"` (the gold flow) and `HostAuthorityTests "[Purse]"` hold that
opposite) (R4); the experience of a spell cast, a craft, a picked lock or a heal on another player (R5); a potion
drunk, a poison, a disease caught from an enemy or a shout's cooldown (R6); the summon limit with two players'
summons (R7); a book, a lock or a crafting station staying off the other screens (R8); a mod's menu in the real
games, or a script on a weapon or a piece of armour (R9).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen in the games), or
stated in a note that does not say how. Other files hold facts this one leans on: a script's call with no target
reaching this game's player, and each game's own statistics ([the party's](the-partys.md) E1, E6); where a save
writes its player (session E5); skill experience worked out in the player's own game
([the party's](the-partys.md) E3); gold paid out of the inventory that pays (items E9); timed effects and
cooldowns kept on the actor, and a summon's limit on its caster (magic E8, E6).

- **E1. A save keeps its player's progress in the same run as the quest log.** `PlayerCharacter::SaveGame`, after
  `Actor::SaveGame` 37649, writes the perks with their ranks (added by 40681), the standing stone's perks, the
  skills (level experience, and each skill's level and experience), the perk points and the face tints, mixed with
  the quest log, the objectives, the crime maps and the map markers. *Stated in `save-game.md` ("The player in a
  save", 2026-10-24) with each field's offset, not said how.* The body's weight is written with the actor, not its
  base. *Measured 2026-10-24 (a weight set by the console came back after a save and a new process).*
  `PlayerCharacter::AddPerk` 40681 appends an entry also for a perk the player already holds at that rank; one held
  at another rank has its entry's rank changed instead. *Read (IDA, 1.7.104, 2026-12-11, `save-game.md`, "The player
  in a save").*
- **E2. Favourites are kept in two places.** An item's is a mark on its stack in the holder's inventory
  (`InventoryChanges::SetFavorite` 16098, the number key by 11664). A spell's or a shout's is in one list a game
  (`MagicFavorites` 403337, 52004), saved as global data (52012) and pruned of what its player does not have
  (52011). *Read (IDA, 1.7.104, 2026-11-23, `player-save-state.md`). Measured (`guest_keeps_own_state_on_reload`,
  before its fix): a game that loaded another player's save had that player's spell favourite and view.*
- **E3. Trainings are counted on the player.** `TrainingMenu::Train` 52667 refuses at the setting
  `iTrainingNumAllowedPerLevel` and counts each lesson in a field of the game's player. *Read (IDA, 1.7.104,
  2026-11-23, `player-save-state.md`).*
- **E4. A werewolf's and a vampire lord's perk points are global variables.** `StatsMenu::ModifyPerkPoints` 52538
  adds what is spent or refunded to two globals (default objects 326 and 327; 320 and 321 on 1.6.1170). *Read (IDA,
  `change-events.md`, its section dated 2026-10-23; the ids on both runtimes in `runtime-versions.md`).*
- **E5. A beast form and vampirism are each run by one quest.** Beast Form's effect script, for a target that is
  `Game.GetPlayer()`, starts `PlayerWerewolfQuest` (2BA16), whose stages switch the player's race and switch it
  back. *Measured 2026-10-20 (the event chain `client-beast-form-stays-client` waits on, with the scripts' source,
  `papyrus-guest-scripts.md`).* A vampire's stage is a variable of `PlayerVampireQuest` (EAFD5) and a global
  (ED06D). *Stated in the scenario `vampirism-kept-across-rejoin` and `vampirism_flows.cpp`, not said how.*
- **E6. Theft warnings are counted on the player.** `Actor::StealAlarm` 37422 warns instead of charging while a
  count on the game's player is under two, and the warning (37556) adds one. *Read (IDA, 1.7.104, 2026-11-04 and
  2026-11-13, `crime.md`).*

Not listed: where Skyrim keeps the ingredient effects and enchantments a player knows (no note reads it; only
`TESForm::SetPlayerKnows` 14639 is named), what a load does with a hand's spell (37652: session's and actors'), and
an instant cast left unfinished (34404, 34435: magic's). The first is not read; the others are other files'.
