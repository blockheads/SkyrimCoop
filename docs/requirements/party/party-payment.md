# A party payment

A price the whole party pays together. **New** in the rewrite.

## Requirements

- **R1. The price is split equally among the players,** each share rounded down. What the rounding leaves over is
  dropped: nobody pays it. Every player in the session pays its share, a dead one too, and nobody is asked: the
  player who picks the line spends everyone's share.
- **R2. A player who cannot cover its share pays all it has,** and what is left is split again among the others,
  until the rounded price is covered: of 11 gold among purses of 1, 5 and 5, the players pay 1, 4 and 4.
- **R3. Skyrim decides whether the price can be paid, against the party's gold together.** Its own check on the line
  is the only one (R4). Where a line's script then asks for more than the party has, it takes what there is, every
  player's all, and goes on as in Skyrim.
- **R4. Gold the story takes is a party payment.** When a script of the world takes gold from the player, the party
  pays it: the price of a line a player picks, whatever it buys (a guard's fine, a house, a horse, a room's rent, a
  follower's hire, a carriage's or a ferry's fare, a bribe), a charge that comes later for that pick, and a charge
  no player's deed is behind. What it buys is as it would be otherwise (the buyer's own, or the party's:
  [the party's](the-partys.md) R8). So whether a line can be afforded is judged against the party's gold together
  ([dialogue](../features/dialogue.md) R3). What a player spends in a menu of its own (a merchant's goods,
  training) or by a script of its own character is its own to pay, even when a picked line opened the menu, and a
  sale pays its seller ([each player's own](each-players-own.md) R4).
- **R5. Items a quest takes in are paid the same way** ([the party's](the-partys.md) R4): the count is split equally
  among the players, and what one cannot cover the others do (R2). Nothing is rounded away: the quest takes the count
  its script asks for, the odd ones from the picker first (with no picker, in the order the players joined). That
  count is the script's, not the journal's: a script that asks for ten of twelve pelts leaves two, and one that takes
  the whole stack takes all twelve.

## Checked by

GameTests covers the split and short purses (R1 and R2), the party's gold check (R3),
the distinction between a story charge and personal spending (R4) and item hand-ins (R5).

- R1 and R2 use `GameTests "[req:party/party-payment:R1]"` and `GameTests "[req:party/party-payment:R2]"`.
- R3 and R4 use `GameTests "[req:party/party-payment:R3]"` and `GameTests "[req:party/party-payment:R4]"`.
- R5 uses `GameTests "[req:party/party-payment:R5]"`.
