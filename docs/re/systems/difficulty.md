# Player difficulty on Steam 1.7.104

Read in [IDA on 2026-12-12](../journal/1.7.104/rewrite-difficulty.tsv). Addresses below are RVAs.

## The two values

- 6258 initializes the integer at 381472 (`0x20B7278`, `Settings::GetDifficulty()`) to 2 and registers
  its setting `iDifficulty:GamePlay` with the preferences collection. 40411 copies it straight into
  `PlayerCharacter::difficulty` at `0x740200`–`0x740206`. Damage uses the
  [player value](combat-damage.md).
- Journal settings population 53307 reads the preference at `0x9A9859` for a Scaleform number.
  In 53310 case 6, `0x9AB415` stores the selected integer there **before** the tail call to 40563
  at `0x9AB420`. Other paths to 40563 include 36598, defaults (36622) and profile events (36624).
- 40563 takes the player in RCX and a signed integer in EDX. It accepts 0 through 4, also 5 when
  15868 returns true. Its only store to game state is the player field at `0x75466A` (+0xB08).
  The project's [SetDifficulty helper](../../../Code/engine/PlayerCharacter.cpp) directly writes
  both fields for 0 through 5. It bypasses 40563, so applying a network update cannot echo there.

## Writing preferences

68523 walks the preference list and calls slot 3 for each setting at `0xCEDE39`. The same loop in
12992 combines the individual results. The preference vtable has 68523 at `0x17F0208` (slot 8) and
75940 at `0x17F01E0` (slot 3). The latter matches
[CommonLibSSE-NG's WriteSetting signature](https://github.com/CharmedBaryon/CommonLibSSE-NG/blob/main/include/RE/I/INISettingCollection.h).
It takes the collection in RCX and a setting in RDX, reads the name at +0x10 and the integer at +8,
calls WritePrivateProfileStringA at `0xFD0D94` and returns a bool. The pointer stays local to the call.

For a visiting player this permits writing a temporary copy of that one setting with the personal
value while the live preference and player stay at the host's choice. Correcting only the argument
to 40563 would leave the guest's menu edit in the preference. A world transition can rebuild the
player, so capture the preference before transfer and reapply the party value on entry.

These are static reads. Whether a particular load changes difficulty, when an already open Journal
redraws its selection and how third-party direct writes behave still need live checks.
