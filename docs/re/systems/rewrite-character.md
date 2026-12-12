# Personal progress on Steam 1.7.104

## A book can be read and still teach

[Reads on December 12](../journal/1.7.104/rewrite-character.tsv).
[CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG/blob/main/include/RE/T/TESObjectBOOK.h)
names the BOOK fields. In 13693 the ordinary form array is at 0x10 plus 0x18 times the form type
(RVA 0x1b6dcf). Books are type 27, array offset 0x298.

- 17842 checks that the reader is this game's player. Bit 0 of BOOK +0x110 and a skill number
  6–23 at +0x118 select a lesson (RVA 0x2802d4). Below 200 it calls the player's IncrementSkill
  at 0x280358, clears flag bits 0 and 2 through 0x280ea0 and marks change 0x20 at 0x28038b.
  The helper at 0x280f03 leaves the skill number intact.
- A tome uses bit 2 and the same +0x118 as a SpellItem pointer (17833, RVA 0x27fdcb).
  The read calls AddSpell at 0x2803b9. Preserve the tome bit and pointer.
- Even when the lesson was skipped, the first read sends BooksRead, sets bit 3 at 0x28043c and
  marks change 0x40 at 0x28044f. 17843 and 17844 save and load the same byte for either change
  (RVAs 0x280525 and 0x28057d). A transferred save starts with the host's flags on every book.

Capture read books and available lessons by plugin form ID. Replace only those two bits when the
guest installs its character. The player already has its skill progress, learned spells and statistics.
Calling Read at installation would grant a second lesson or fire an event. No book callback is needed
for the award. The skill increase, learned spell and book menu close already signal progress.

## Fractional experience

The [Sneak read](rewrite-stealth.md) and [skill event read](progress-events.md) cover 40488 and 41561.
After a permitted 40488 call the existing combat intercept signals skill use. The first use requests
the 18 XP floats between frames. Further uses within five seconds share one trailing read. No pending
use means no read. Only changed counters go to the host as absolute values, identified by character
and actor life. A practice read never captures the full sheet or writes a file.

A level, menu close, other normal progress trigger or departure still captures the entire character.
A guest crash can lose practice since that last full local file. An ordinary host save contains the
last delivered counters. Queued story rewards withhold partial updates until the final complete sheet.
