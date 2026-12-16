# The guest's Load menu

[Session R3](../../requirements/features/session.md) allows the host to load any save. The
[old current-character filter](save-game.md#only-this-playthroughs-saves-2026-11-27) is historical.

## Read in Steam 1.7.104 on 2026-12-12

- Opening the Journal list (52924) supplies the Flash array. Message 3 in 52882 calls 52892, which resets
  the counters and requests a scan. Message 4 calls 52893, which prepares the rows and sets the pending
  byte at +0x61. The batch update (52894) checks that byte before filling rows. Completion (52928) tells
  Flash whether this is the first batch and how many entries are filled and expected.
- The character picker (52890) pushes “Show all saves”, calls 52917 to append the characters, then calls
  `onFillCharacterListComplete`. Both lists use `RemoveElements(0, -1)` (82280).
  A negative count removes through the end. The function reads the array length through the backing object.
- Main Menu Continue (52117) calls 52898 at RVA 0x959106. After populating the list and checking for a
  filename, 52898 passes `0xD0000100` to 35769 at RVA 0x99029c. This path was read directly.

## Rewrite behavior to verify in game

The [adapter](../../../Code/adapters/Saves/SaveList.cpp) reads the published restriction on each list build.
For a guest it clears the displayed rows, cancels pending fill and reports one empty batch. It also clears
the character picker before Flash receives completion. The save cache, filters and files stay intact.
Once the restriction clears at exit, the next open should rebuild the ordinary lists, including modded saves.
Check both lists and Continue after returning to the main menu.
