# The party's

Part of the party model: who owns what when several players are the one Dragonborn.

## Requirements

To the world, the party is one player. These are shared:

- **R1. The story.** One set of quests for all. What it grants (experience, skill levels, perks, a spouse, a
  standing) every player gets, once each.
- **R2. What the story holds or hands out.** An item a quest holds is taken for everyone: every player carries it
  as one item. A key or a story gift every player gets as its own. An item a player dropped that a quest then takes
  stays that player's.
- **R3. The Dragonborn.** A word of power one player learns every player knows; a dragon's soul goes to every
  player; spells and powers the story grants go to every player.
- **R4. Crime.** One bounty per hold for all players. A hold that turns on one player has turned on all; cleared,
  it is cleared for all.
- **R5. A fight.** An NPC that fights one player is every player's enemy. While any player is in a fight, every
  player is in combat. What counts kills (a quest's "kill N") counts for every player who fought.
- **R6. Gold the world gives.** Loot gold or a reward adds the same to every player.
- **R7. What a player buys or rents for the party** (a house, a room, a horse) is every player's to use.
- **R8. A scene or a cutscene.** What it takes (controls, the camera, a fade) it takes from every player, wherever
  they are, and gives back when it ends; unless it is one player's own moment.

Checked by: R1 `GameTests "[rewards]"`, on the duo `marriage-is-the-partys`; R2 `GameTests "[party-items]"`,
`HostAuthorityTests "[PartyItems]"`, on the duo `party-item-moves-host`, `party-reward-reaches-everyone`,
`alias-key-taken-guest`, `dropped-item-handed-back`; R3 `GameTests "[dragonborn]"`, `"[story-spells]"`, on the duo
`guest-reads-word-wall`, `dragon-soul-reaches-party`; R4 `GameTests "[crime]"`, on the duo
`guest-theft-at-bar-bounty`, `guest-crime-flags`; R5 `GameTests "[party-aggro]"`, on the duo
`guest-angers-ally-party-enemy`, `host-dies-guest-still-fought`; R6 `GameTests "[purse]"`, on the duo
`income-shared-spend-own`; R7 on the duo `party-buys-house-host` and `-guest`, `party-rents-room-host` and `-guest`;
R8 `GameTests "[cutscene]"`, on the duo `cutscene-controls-reach-party`, `player-moment-stays-theirs`. Nothing
checks a bounty in a second hold (R4), kill counts for every player who fought (R5), or a quest's experience in the
real games (R1).

## Open questions

- **Places discovered.** Does one player's discovery put the place on every player's map, to fast travel to?
- **A reward Skyrim scales by level:** by the host's level, or each player's own?
- **A player who joins later** carries the quest-held items but none of the keys handed out before. Intended?
- **A quest that counts items:** should it count the party's together? Today the last player to pick one up sets it.
- **Cures.** Vampirism is each player's, but its cure is the story's and reaches everyone today. Is a cure each
  player's own choice?
