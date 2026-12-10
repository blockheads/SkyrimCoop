# Between players

Part of the party model: who owns what when several players are the one Dragonborn.

## Requirements

What one player's character is to another player:

- **R1. Players can hurt each other, always.** A player's weapon, spell or shout does to another player's character
  what it does to an NPC, a heal too; there is no switch. No NPC takes a side over it, it earns nothing, and it is
  no crime. Two players on one horse do not hit each other.
- **R2. A player's character offers nothing to use.** No Talk and no Pickpocket prompt, and no player can open
  another's inventory, alive or dead. To give, a player drops the item or leaves it in a container.
- **R3. A player's character is solid like any actor.** Only on arriving do players pass through each other.
- **R4. A dead player's body can be dragged like an NPC's,** and not looted.

Checked by: R1 `GameTests "[friendly-fire]"`, `"[passengers]"`, on the duo `friendly-fire-guest-lands-once`,
`friendly-fire-host-firebolt`, `friendly-fire-kill`, `riders-hit-through-each-other`; R2 on the duo
`no-prompt-over-players`, `host-cannot-loot-guest`; R4 on the duo `guest-drags-dead-host`, `host-drags-dead-guest`.
Nothing checks that friendly fire earns nothing or charges no bounty (R1), a heal on another player (R1), or a
player walking into another (R3).

## Open questions

- **Spells Skyrim never aims at its player:** a player can be the target of calm, fear, frenzy or paralysis. What
  does each do to a player, and does another player see an invisible one?
