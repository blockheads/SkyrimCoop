# A party payment

A price the whole party pays together. **New:** wanted, not in today's mod, and nothing checks it. It is not
crime's: any price the party owes can use it.

## Requirements

- **R1. The price is split equally among the players,** each share rounded down.
- **R2. A player who cannot cover its share pays what it has,** and what is left is split again among the others,
  until the price is covered.
- **R3. A party that together has too little cannot pay.** Nobody is charged.

Used by: a guard's fine ([crime](../features/crime.md)).

Checked by: nothing; not built. Today a price is paid whole by the player who picks the line.

## Open questions

- **The gold left over by rounding down** (100 among three is 33 each, and 1 over): who pays it?
- **A player short of its share (R2):** does it pay all it has, or nothing, before the rest is split again? Written
  here as all it has.
- **Which prices are party payments.** A fine is. A house or a horse bought for the party? Training and ordinary
  purchases are the buyer's own.
