# Each player's own

Part of the party model: who owns what when several players are the one Dragonborn.

## Requirements

These belong to one player and never to the party:

- **R1. Its character:** looks, level, skills, perks, spells, and its view.
- **R2. What it takes.** Loot, purchases and what it crafts go to that player alone.
- **R3. What it spends.** A purchase, training, a fine or a fee takes only the payer's gold.
- **R4. What it earns by its own doing.** A blow's or a cast's skill experience, a persuasion's Speech; a kill is
  the killer's on every game.
- **R5. What it takes on.** A potion, a disease, a blessing, a standing stone, vampirism, a beast form, a cooldown:
  only that character changes.
- **R6. Its summons.** A summon or a raised body counts against its caster's limit alone.
- **R7. Its own menus and scripts.** What a line opens (barter, training) opens for its picker; a script on one
  player's own body or screen works for that player alone.
- **R8. Whether it is hidden.** Each player is detected, or not, on its own.

Checked by: R2 `GameTests "[party-items]"` (ordinary loot), on the duo `journey-first-session`; R3 `GameTests
"[purse]"`, on the duo `income-shared-spend-own`, `quest-gold-turn-in-guest`; R4 `GameTests "[combat]"` (the kill),
on the duo `client-melee-kill-credit`, `client-spell-kill-credit`, `client-kill-move`, `xp-stays-personal`,
`dialogue-picker-gets-speech-experience`; R5 `GameTests "[vampirism]"`, on the duo
`client-beast-form-stays-client`, `vampirism-kept-across-rejoin`, `shrine-blesses-client`; R6 `GameTests
"[magic][summon]"`, `HostAuthorityTests "[Summons]"`; R7 `GameTests "[dialogue][barter]"`, `UnitTests "[own]"`, on
the duo `dialogue-picker-trains`, `host-beast-form-stays-host`; R8 `GameTests "[stealth]"`, on the duo
`guest-hidden-theft-host-seen`. Nothing checks a potion drunk, a disease caught or a shout's cooldown (R5), or a
skill book.

## Open questions

- **What counts as income.** Today any gain pays every player: a sale of a player's own loot, and gold one player
  drops and another takes. Is that meant to multiply?
- **Skill books and spell tomes:** does the reader alone learn, or the party? Is the book then spent for the others?
- **A merchant's prices:** whose Speech and perks set the price when two players trade with one merchant?
- **Healing another player:** does it earn its caster Restoration experience?
- **An NPC's friendship** (the favour that lets a friend take items) and a guild's perk: whose are they?
- **The warnings before a theft is charged:** the party's, or each player's?
