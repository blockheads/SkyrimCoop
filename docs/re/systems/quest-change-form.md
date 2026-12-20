# A quest's change form in a save (QUST, 1.6.1170)

What `TESQuest::WriteToSaveGame` (25029, vfunc 0x0E) writes, in order, for each change flag set.
Parsed by `scripts/re/save_diff.py` (`parse_quest`). Verified 2026-10-19: all ~7,400 QUST change forms
in 15 saves parse to their last byte, and for ~1,000 quests on two running games the parsed flags,
stages, objectives and reference alias fills equal the live engine's (harness `quest` command).

UESP's "Save File Format/QUST Changeform" has the same outline with most fields unnamed; FallrimTools
(a ReSaver fork on GitHub) parses only the top level. The field names here come from the writer and
CommonLibSSE-NG's `TESQuest` offsets.

| Change flag | Bit | Written |
|---|---|---|
| `Flags` (TESForm) | 0 | u32 form flags (0x10), u16 in-game form flags (0x18) |
| `QuestFlags` | 1 | u16 `data.flags` (0xDC) |
| `ScriptDelay` | 2 | f32 `data.questDelayTime` (0xD8) |
| `Stages` | 31 | vsval n; n × {s16 stage, u8 done (stage flags & 1)}: the executed stages list at 0xE8 |
| `Objectives` | 29 | vsval n; n × {u32 index, u32 state}: objectives (0xF8) with a state other than 0 |
| `RuntimeData` | 28 | under `aliasAccessLock`: u8 promote task pending (0x248); u32 n; n × reference alias fill (below); u32 n; n × {u32 alias id, RefID location}: location alias fills (0xA0); u8 has start event; the start event (below) |
| `InstanceData` | 27 | u32 `currentInstanceID` (0x50); vsval n; n × instance (below) |
| `AlreadyRun` | 26 | u8 `alreadyRun` (0x22A) |
| `Script` | 30 | nothing here: the quest script's state is in the Papyrus section |

- **Reference alias fill** (`refAliasMap`, 0x70; writer 0x1403D57C0): u32 alias id, u8 temporary (the
  reference's form flag 0x4000), RefID reference; for a temporary reference also RefIDs of its base
  (0x40), two extra-data forms and its cell (TESObjectREFR 20248).
- **Start event** (`startEventData`, 0x240; writer 0x14052AD50): u32 header, u32 event type (a
  four-character code from `BGSStoryEventManager`, for example `SCPT`), u32 n; n × {u32 kind, value}:
  kind 0 a reference, 1, 2 and 4 a form (RefID), 3 a u32.
- **Instance** (0x38 array; writer 0x140391E50): u32 id; vsval n × {u32, RefID}; vsval n × {RefID,
  u32}; u16; u8. The instance's text replacement data; it follows the alias fills.
- Counts marked vsval use the save's variable-size count (`BGSSaveGameBuffer` 36051/36052): the low two
  bits of the first byte give its size (1, 2 or 4 bytes), the value is the rest shifted right by 2.
  RefIDs are the save's 3-byte references (36047/36048).
- Quest flag 0x80 (`StageWait`) is set while a quest waits for its start-up stage: a save taken while
  start-game quests are still starting shows it.

## The words of a start (read 2026-12-19, 1.7.104)

```
the native alias fill (25083) -> AddInstanceData (25098)
  ++currentInstanceID, a new instance (23881) pushed to TESQuest +0x38, change 0x8000000
    every alias that stores text (flag 0x100): {alias id, name form} (23882, 23880)
    every text global (TESQuest +0x220): {global, its value now}
ForceRefIntoAlias 25052 / ForceLocationIntoAlias 25054 -> StoreAliasText (23894) on the current instance
UpdateCurrentInstanceGlobal (25037) -> the global's stored value := its value now (23893). No change bit.
```

- The journal (53177, `ShowQuestObjectives`), the HUD and alias names replace `<Alias=...>` and `<Global=...>` from the
  instance whose id the entry holds (23897, 25074). No instance, or no entry in it, gives `[...]`. A global's live value
  is never read.
- The name form is the reference's base (a leveled NPC's resolved one) or the location. It is a plugin form unless the
  base was made in this game, so each game says it in its own language.
- A guest refuses the native fill (25048) for a shared quest and shows the host's roles by substitution, so it had no
  instance for any quest started while the party plays. Measured on CR03 at stage 10 in each player's own journal: host
  `Collect Bear Pelts (0/5)`, guest `Collect [...]s ([...]/[...])`.
- The host's record carries the current instance (`QuestText`). `Journal::Word` makes the start with 25098 under the
  host's id and then writes the host's names and counts over it, before a notice or an objective shows. An older start's
  instance is never touched, so an old journal entry keeps its words.
- The player's objective list (`PlayerCharacter` +0x590, 40510) holds {objective, instance id, state}. 40510 looks for
  the same objective and instance (23682): found, it only takes the state now (23683), otherwise it adds an entry.
  `Reset` (25014) writes every state 0 without it. A job repeated into the same state therefore needs a new entry.
  A live guest gets it from the host's notice through `SetState` (23933). A guest that catches up has no notice, so
  `StepObjective` lists the shown objectives again, without a message, when `Word` changed the current start.

### How CR03 fills and counts (its compiled scripts, read 2026-12-19)

`CR03QuestScript.Setup` (stage 0) writes the two counts, then picks the animal, places the pelt with `PlaceAtMe` and
fills `SamplePelt` with `ForceRefTo` last. A console `setstage CR03 10` right after `startquest` overtook it once: the
host's own objective read `Collect [...]s (0/7)`. In play the job is accepted in dialogue, after `Setup`.

`Accepted` calls `RegisterForUpdate(UpdateInterval)`, 10 in the plugin, and its parent's `Accepted` sets stage 10.
`OnUpdate` writes the bag's count of the chosen pelt into `CR03PeltsGotten` and calls `UpdateCurrentInstanceGlobal`.
Stage 10 alone starts no count. The console here has no `cqf`. The scenario calls `Accepted` through the harness's
`papyrus_call` and waits for the VM to finish it.

A second start of CR03 in the same process hangs, and vanilla does the same (2026-12-20, QASmoke, no plugin): after
`startquest CR03` and `stopquest CR03`, another `startquest CR03` leaves `GetQuestRunning 0` and `GetStage 0`. With the
plugin, the quest stays in StageWait (flags 0x81), and `script_stacks` shows `QF_CR03_00025230.Fragment_8` ->
`CR03QuestScript.Setup` -> `Quest.SetStage`, which never returns. The engine path is not journaled (IDA closed). So
native-quests starts the job once per process: its first launch joins while the job runs, and its second launch
starts it after the join. Other Companions jobs (CR01, CR02, CR04 to CR09) do not start in QASmoke.
