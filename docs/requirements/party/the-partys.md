# The party's

Part of the party model: who owns what when several players are the one Dragonborn. This file lists what the world
gives to, asks of or holds against "the player" that every player has in common.

## Requirements

To the world, the party is one player. These are shared; whatever is not listed is one player's
([each player's own](each-players-own.md)).

- **R1. The story.** There is one journal: every player is on the same quests, at the same stages, with the same
  objectives, and a quest done or failed is so for all. No player has a quest the others lack, but for those
  Skyrim runs for one player's own body (its vampirism, its beast form).
- **R2. What the story grants.** Skill experience, skill levels, perk points, a perk given or taken back, a lasting
  change to a value (carry weight), a title or a place in a faction, a spouse: every player gets it, once each,
  whoever earned it. Each player's experience is worked out for its own character, with its own perks and bonuses. A
  reward Skyrim scales by level is rolled at the host's player's level. A cure the story gives (vampirism's,
  lycanthropy's) cures every player. A player who joins later or was away gets, once, all the story has handed out
  that its character has not had: a reward's levels and perks, a key, a gift, gold (R4, R5; **new**). That holds
  on a character's first visit too, for what was handed out before it ever came, and for each character a player
  brings.
- **R3. The Dragonborn's.** A word of power one player learns, at a wall or taught by the story, every player
  knows; a word the story unlocks is unlocked for all. A dragon's soul goes to every player, whoever killed the
  dragon. A spell or power the story gives, every player has, and loses when the story takes it back. Spending
  a soul is [each player's own](each-players-own.md) (R4).
- **R4. What the story holds or hands out.** An item a quest holds (the Golden Claw) is one item that every player
  carries: stored, sold, dropped, improved or taken by the story, it is so for all, and its quest follows it whoever
  handles it. A player can tell it from its own items (a mark on its name). A key, or an item the story gives its
  player or dresses it in, every player gets as its own, a key only if it has none. A player's own item that a quest
  takes hold of because that player dropped it (a bystander picks it up to hand it back) stays that player's. A quest
  that counts items (bring ten of something) counts every player's together, and how its hand-in takes them from the
  players is [a party payment](party-payment.md) R5's (both **new**).
- **R5. Gold the story gives.** Gold the story rewards its player with, every player gains: the same amount, once.
  It is a story's gift like any other (R4). All other gold is an item like any other: what a player finds, loots or
  is paid in a sale is that player's own ([each player's own](each-players-own.md) R3, R4; **new**).
- **R6. Crime.** One bounty per hold for all players: a crime by any player raises it, and every game says so. The
  warnings Skyrim gives before a seen theft is charged are the party's: two for all, not two each. Whoever holds
  that crime against the player (the hold's guards, the victim, a witness) holds it against every player. Paid,
  served or pardoned, it is cleared for all. An NPC's friendship is the party's too: what a friend allows one player
  (its items, its bed) it allows every player.
- **R7. A fight.** An NPC that fights one player is every player's enemy, whatever began it (a blow, a crime, a
  script), until it leaves the fight. While any player is in a fight the party is in one: nobody waits, fast travels
  (**new**, [travel](../features/travel.md) R1) or comes back from death ([respawn](../features/respawn.md) R1).
  The kill itself is the killer's ([each player's own](each-players-own.md)); what counts kills (a quest's
  "kill N") counts the one kill once, to the credit of every player.
- **R8. What a player buys or rents** (a house, a room, a horse) is every player's to use: each sleeps in the bed,
  takes from the house's chests and rides the horse, and none of it is a crime. A house, a horse and a room's rent are
  paid for as a [party payment](party-payment.md) (**new**).
- **R9. The followers and the map's marker.** A follower is the party's, not one player's: any player commands it,
  and which player it follows is picked from a list ([followers](../features/followers.md) R1, R2). Its hire fee is
  a [party payment](party-payment.md) (**new**). The map is the party's: a place one player discovers is on every
  player's map, to fast travel to (**new**), and the one custom marker is set, moved or removed by any player, for all.
- **R10. A scene or a cutscene.** What the story takes from its player (the controls, the camera, a fade, a shake,
  the gamepad's rumble, the music) it takes from every player, wherever they are, and gives back when it ends. Of
  two at once, each gives back only what it took. What the story shows its player (a notice, an objective, a box
  with buttons, a video) it shows on every screen; who answers a box is [who the player is](who-the-player-is.md)
  R7. Unless it is one player's own moment (a lever it pulled, its own transformation): then it is that player's
  alone. What a script shows or takes as its own game starts or loads (a mod's set-up notice or box) stays on that
  game too.

Checked by: R1 is [world](../features/world.md)'s list, `GameTests "[world][quests]"`, `UnitTests
"[own][system-quests]"` (the quests one per player), on the duo `quest-stage-reaches-guest`, `faendal-letter`; R2
`GameTests "[rewards]"`, `"[dragonborn]"` (the title), `HostAuthorityTests "[rewards]"`, on the duo
`quest-skills-turn-in-guest`, `quest-perk-turn-in-guest`, `quest-skill-input-reaches-party`,
`marriage-is-the-partys`; R3 `GameTests "[dragonborn]"`, `"[questions][sight]"`, on the duo
`guest-reads-word-wall`, `dragon-soul-reaches-party`; R4 `GameTests "[party-items]"`,
`"[container-transfer][party-items]"`, `HostAuthorityTests "[PartyItems]"`, `UnitTests "[StoryGifts]"`, on the duo
for a quest's item
`party-quest-item-host` and `-guest`, `golden-claw-party-tag`, `arvels-journal-guest-loots`,
`alias-item-guest-drops`, `alias-key-taken-guest`, `party-item-sold-host` and `-guest`,
`party-item-bought-back-guest`, `party-item-removed-by-script`, for a key or a gift `party-item-moves-host` and
`-guest`, `party-reward-reaches-everyone`, `quest-dresses-every-player`, for a drop `dropped-item-guest-takes`,
`dropped-item-handed-back`; R5 `GameTests "[purse]"`, `"[party-items][purse]"`, `"[container-transfer]"` (the
gold flow), `HostAuthorityTests "[Purse]"`, on the duo `income-shared-spend-own`, `quest-gold-turn-in-guest`; R6
`GameTests "[crime]"` (the bounty, its line and the flags flows), `"[party-aggro][crime]"`, `HostAuthorityTests
"[crime]"`, `UnitTests "[CrimeRules]"`, on the duo `guest-theft-at-bar-bounty`, `guest-theft-bounty-message`,
`guest-crime-flags`, `guest-theft-aggro`; R7 `UnitTests "[party-aggro]"`, `GameTests "[party-aggro][combat]"`,
`"[copy-combat]"`, `"[compass]"`, on the duo `guest-angers-ally-party-enemy`, `guest-trips-platform-guard`,
`host-dies-guest-still-fought`, `compass-enemies-on-guest`; R8 `GameTests "[world][ownership]"`, on the duo
`party-buys-house-host` and `-guest`, `party-rents-room-host` and `-guest`, `party-buys-horse-host`; R9 `GameTests
"[shared]"` (the marker flows), `"[followers][items]"`, `HostAuthorityTests "[followers]"`, `"[Chat]"` (the
marker), on the duo `map-marker-reaches-everyone`, `follower-switches-anchor`, `follower-dog`; R10 `GameTests
"[cutscene]"`, `"[cutscene][screen]"`, `"[dragonborn][cutscene]"`, `HostAuthorityTests "[Scripts]"`, on the duo
`cutscene-controls-reach-party`, `player-moment-stays-theirs`, `player-stage-cutscene-reaches-party`. For a player
who arrives later ([arriving later](../general/arriving-later.md)): `GameTests "[party-items]"` (the join flow),
`"[join][dragonborn]"`, `"[story-spells]"`, `"[records][rewards][join]"`, `"[cutscene][join]"`, `"[shared][join]"`,
`HostAuthorityTests "[crime]"` (the joiner's flow), `"[Join]"` (the marker), on the duo `late-join-gets-quests`.

Nothing checks: a quest failed, or completed on a guest's game (R1); a thane's title or a guild's standing, a reward
rolled at the host's player's level, a cure reaching every player, or what a player who was away gets on its return
(R2: the join flows of `"[party-items]"`, `"[records][rewards][join]"` and `HostAuthorityTests "[Purse]"` hold
today's opposite, a joiner given only the items a quest holds and none of what was granted while it was away); a
quest counting the party's items together and its hand-in (R4, today the last player to pick one up sets the
count); that gold a player finds, loots or is paid stays its own (R5: `GameTests "[purse]"`, `"[container-transfer]"`
(the gold flow) and `HostAuthorityTests "[Purse]"` hold today's opposite, every gain of gold shared); a bounty
raised in a second hold on the duo, where only its enemy flag is,
or one cleared by a sentence served (R6); that a player the fight has not reached is in combat, a fast travel
refused for another player's fight (today it is not), or any kill count (R7); a horse a guest buys (R8); that a
second player's recruit gives the party no second follower, or a place discovered on every map (R9); the camera,
the music, the rumble, a video, a player far from the scene, or a mod's start-up notice kept to its own game (R10).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date), **measured** (seen on the duo), or
stated in a note that does not say how. Only what bears on sharing: where Skyrim keeps a thing for its own player.

- **E1. What a script gives "the player" without naming an actor reaches this game's player and screen.** A global
  native takes no actor; of Skyrim's 143, 65 address this game's player (403521), its tallies (400662) or its
  screen (`UI` 400327, `PlayerControls` 400864, `PlayerCamera` 400802, `ImageSpaceManager` 414660):
  `Game.AdvanceSkill`, `IncrementSkill`, `AddPerkPoints`, `TeachWord`, `UnlockWord`, the fades, the camera, the
  controls. *Read 2026-10-22 (IDA, by `scripts/re/papyrus_natives.py` over the database,
  `papyrus-guest-scripts.md`).*
- **E2. A word of power is learned by this game's player.** Teaching sets the word's player-knows flag
  (`TESForm::SetPlayerKnows` 14639) and gives the player each shout that holds it (`PlayerCharacter::AddShout`
  40629); unlocking is `PlayerCharacter::UnlockWord` 40630 (`Game.UnlockWord` 55501 calls both 40630 and 14639).
  *Read 2026-12-04 (IDA, 1.7.104, the console's 22294 and 22295, `console.md`). Measured the same day: a guest's
  `teachword` run in the host's game taught the host's player and the guest's nothing.*
- **E3. Experience is worked out by the game it is given in.** A reward's `Game.AdvanceSkill` passes
  `PlayerCharacter::AddSkillExperience` 40488 into `PlayerSkills::AdvanceSkill` 41561, with that player's use
  multipliers and perks (entry point 22); levels given outright, a trainer's and a book's (55616, 41562), skip
  40488. A gain read after 41561 already holds them. *40488, 41561 and 41562 read 2026-10-19 (IDA, 1.6.1170,
  `experience.md`); the reward's path stated in the same note (2026-10-27), not said how. Measured then: a 0.75
  Alteration reward, its gain also passed on between the games, came to 2.25.*
- **E4. Skyrim keeps a crime's grudges against its own player, in four places.** The hold's faction made an enemy
  (24504), the crimes listed on the victim (extra 0x34), an NPC's angry-with-player flag (37463: a theft's owner,
  a witness) and the crime's witness list (42505, 42506; the guards 39695 alerts are only there). *Read 2026-11-10
  (IDA, `crime.md`).* The bounty itself is a map on that player: [crime](../features/crime.md)'s E1 and E4.
  A crime faction's player-enemy flag is the faction's own: `TESFaction::SetPlayerEnemy` 24505 writes only the flag
  and its time, so it can be set with no entry in the player's crime-gold map, and its read (`24504`) clears it once
  `iCrimeEnemyCoolDownTimer` hours have passed since it was set. Clearing a bounty
  (`PlayerCharacter::ClearAllCrimeGold` 40653) leaves the faction's entry in that map, at 0. `ShouldAttack` 37534
  reads `Actor::flags2` bit `0x8000` (attack-on-sight) on an NPC target too. An observer reuses its cached reaction
  to an actor until `Character::ResetKnowledgeOfActor` 37668 resets it. *Read (IDA, 1.7.104, 2026-12-11, `crime.md`,
  "Owners, relationships, the faction's enemy flag").*
- **E5. A player's friendships are a map on the player.** By faction (`PlayerCharacter` +0x460), filled only by
  `Actor.SetRelationshipRank` (37674) and the save; an owner's leave for the player asks it (`GetOwnerFriendship`
  40669, in `IsAllowedByOwner` 18908). *Read 2026-11-29 (IDA, 1.7.104, `crime.md`, "An open shop").*
- **E6. Each game keeps its own tallies.** `MiscStats_Add` 16359 adds to this game's table (400661),
  `Game.QueryStat` 55489 reads it (16362), and a save writes it beside the world (36834). *Read 2026-12-04 and
  2026-11-23 (IDA, 1.7.104, `console.md`, `player-save-state.md`). Measured 2026-12-04: a guest's `modpcmiscstat`
  run in the host's game raised the host's count by 3 and left the guest's at 0.*
- **E7. The map's marker is one reference held by the player.** `PlayerCharacter::SetPlayerMapMarker` 40535 makes
  it once (its handle at `PlayerCharacter` +0x92C) and moves it; `ClearPlayerMapMarker` 40536 releases it, on the
  box's Remove It and on an engine reset too. *Read 2026-10-13 (IDA, 1.6.1170, `map-markers.md`).*
- **E8. Ownership ignores temporary forms, and relationships key on NPC base forms.** `ExtraDataList::SetOwnerForm`
  11609 does nothing for an owner whose form id is temporary (`0xFF`), unless the thread's byte at TLS `+0x5D8` is
  set (tested first, the owner not read through then), and during plugin load (`TESObjectREFR::Load` 19506 → `11595`)
  receives the unresolved owner form ID (such as `0x7`) cast as a `TESForm*` pointer rather than a resolved object.
  `BGSRelationship` (set by `24075` from `Actor.SetRelationshipRank` 54759, read by `BGSRelationship::GetRelationship`
  24084) is keyed on two form ids, and 54759 passes the two actors' base objects, not their references. *Unresolved
  form ID passed to `11609` on plugin load read (IDA, 2026-10-23, `crashes/2026-10-23-owner-form-id-on-load.md`);
  `11609`'s temporary owner and `24075`/`24084`/`54759` read (IDA, 1.7.104, 2026-12-11, `crime.md`, "Owners,
  relationships, the faction's enemy flag").*

Not listed, said in the feature files: a fight takes one target at a time and a player's combat state is counted
from the groups that list it ([combat](../features/combat.md)'s E5, E6); a quest's item tells its quest where it
went, item events reach only what holds the reference, a drop can start a quest, gold is an item
([items](../features/items.md)'s E4, E5, E6, E9); a stage's conditions are judged against this game's player and
every game starts quests by itself ([world](../features/world.md)'s E4, E5); a write to the dragon soul count
announcing a soul ([actors](../features/actors.md)'s E15). Left out as not read in the notes:
how Skyrim marks what its player bought (the player's faction on a house and a horse, the player on a rented bed,
stated only in the scenarios), and how many followers its own quest allows.
