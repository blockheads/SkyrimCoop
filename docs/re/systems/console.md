# The console

How a console line runs, and how the test harness reads what it printed (`harness/TestHarness/ConsoleOutput.cpp`,
2026-10-21, verified in IDA).

```
Console::ExecuteCommand (442672)    echoes the line, splits it, stores each command's text in the
                                    queue (0x1431ACD78, count 0x1431ACD88; Script::sub_21883)
... later in the frame ...
Main::Update → Console::RunQueuedCommands (442673)
  per queued command: Script::CompileAndRun_Impl (441582, `(Script*, ScriptCompiler*, COMPILER_NAME 1, target ref)`)
    → ScriptCompiler::Compile (21954, `(ScriptCompiler*, Script*, TESObjectREFR* target, COMPILER_NAME, bool)`, read in IDA 1.7.104)
      ignores `target`; resolves inline `ref.cmd` prefixes into `Script::references`
    → Script::Invoke (21886, `(Script*, TESObjectREFR* target, void*, void*, bool)`, read in IDA 1.7.104)
      → Script::ExecuteContext (23336) → Script::ExecuteBytecode (23326)
        handles `0x1C` ref-prefix or falls back to `target`, loops ops → 23329
          0x15 (`set` global) updates `TESGlobal`; `>= 0x100` calls `Script::LookupFunction` (21963), checks `referenceFunction` (`+0x20`), calls `executeFunction` (`+0x30`)
    compile errors and natives' results → ConsoleLog::Print → ConsoleLog::VPrint (51110)
```

| ID | Function | Notes |
|---|---|---|
| 442672 | `Console::ExecuteCommand` | Queues only: nothing has run when it returns. |
| 442673 | `Console::RunQueuedCommands` | `void ()`, from `Main::Update`. Hooked by the harness (a flag while it runs). |
| 441582 | `Script::CompileAndRun_Impl` (CommonLibSSE-NG, AE 1.6.1130+) | Hooked by the harness: inside `RunQueuedCommands`, a script whose text (`Script+0x38`) is a waiting harness line takes what is printed on this thread. |
| 51110 | `ConsoleLog::VPrint` (CommonLibSSE-NG; IDA had `ConsoleLog::Print`) | `(ConsoleLog*, fmt, va_list)`: formats into `lastMessage` (`+0x001`), then appends to the history. Only caller: the variadic `ConsoleLog::Log`. Hooked by the harness. |

Natives print their results only in console mode (`TLSData::consoleMode`, TLS `+0x600`; e.g.
`GameFunc::native::GetDisabled` checks it before `ConsoleLog::Log`), which the queue's run has: a line run with
`ExecuteCommand` alone and read at once prints nothing.

`CompileAndRun_Impl` sets the byte only for compiler name 1 (the console), around the script's run. So `coc` typed
from the main menu runs the whole new game in console mode: the story manager's start-up quest pass
(the new game's quest start, 32491, read in IDA on 1.7.104 at `0x14053BBF0`, after 32624: every Start Game Enabled quest, `TESQuest::FillAliases` 25048) prints every condition
it checks (`GetIsID >> 0.00`). In the 2,551-plugin pack that was 118 M lines and 15 s of a 31 s `coc` (measured
2026-11-29 by patching the byte off). The coc handler (22873) only calls `PlayerCharacter::CenterOnCell_Impl`
(40437, which starts the world from the main menu itself), so the harness's boot `coc` calls 40437 directly
(`EngineCalls::CenterOnCell`, the vanilla harness too) and prints nothing.

## A guest's line runs on the host at once (2026-12-07, IDA 1.7.104 read)

A guest's console line that changes the world goes to the host (`HostObjects::OnConsoleCommand`), which runs it on its
target reference. It used to queue the line through `ExecuteCommand` and pick the target back up in its `Compile`
hook by matching the compiled script's text against a queue of guest lines, first match. One entry left unconsumed
made every later line with the same text take a wrong target. On the duo the guest's `C2CE8.disable` did nothing,
and the harness's `FF000DDA.disable` 5.6 s later disabled the chest instead of the wheel
(`guest_console_spawns_and_world_sync`).

The host now runs the line the way `RunQueuedCommands` runs each queued one, with the target passed in
(`ConsoleLines::Run`):

```
Script::Script (441580)        in place, 0x80 bytes, form type 19, no form id: the queue's are an array of these
Script::SetText (21883)        the line, into a main-heap buffer at +0x38
CompileAndRun_Impl (441582)    compiler name 1 (console mode around the run), the target reference
Script__Destroy (441581)       frees the text and the bytecode (+0x40)
```

The guest's own typed line still sets the console script in the `Compile` hook, and its `Invoke` routes it; a line
the host runs for a guest is never routed again.

## What the console prints (1.6.1170, read 2026-10-21)

| Line | Printed |
|---|---|
| `C2CE8.getitemcount 64B3D` | `GetItemCount >> 0.00` |
| `player.removeitem 64B3D 1` | `GetItemCount >> 1.00` |
| `notacommand` | `Script command "notacommand" not found.` |
| `04026B71.disable`, `1A695.getav health`, `14.getav health` | `Script command "1A695.getav" not found.`: an id starting with a digit is never taken as a reference (`C2CE8.getlocked`, `player.getav` work) |
| `C2CE8.lock 50`, `C2CE8.unlock` | `Locked All Soul Gems with lock level 50`, `Unlocked All Soul Gems `: the lock commands' own text; they do lock and unlock the reference |
| `prid C2CE8`, then `lock 50` | `PickRefByIDFunction:  (000C2CE8)`, then nothing, and the chest stays unlocked: through the harness, a command without a reference does not reach the picked one |
| `player.additem 99999999 1` | `Item '99999999' not found for parameter ObjectID.` / `Compiled script not saved!` |
| `FF00FFFF.disable` | `Syntax error.  Invalid reference 'FF00FFFF' (only object references and reference variables are allowed in this context).` |
| `player.setav` | `Missing parameter Actor Value.` / `Compiled script not saved!` |
| `coc NoSuchCell`, `player.additem 64B3D 1` | nothing |

## A line on a reference

The console takes `ID.command` only for an id starting with a letter (`C2CE8.getlocked`), and `prid` does not carry
through the harness. The harness's `console` command takes a `target`: its `CompileAndRun_Impl` hook runs that line
with the reference as the target (the argument the queue fills with the console's selected reference), and a missing
reference is reported, the line not run. `run_console` sends every `<hex id>.<command>` line that way, so scenarios
keep writing `f"{npc:X}.disable"`.

`scripts/coop_test.py`'s `run_console` waits for its line to run (harness `console` gives a ticket,
`console_result` its output), logs what it printed, and fails the scenario on `not found`, `Syntax error`,
`Missing parameter` or `Compiled script not saved`. A line that fails silently (`coc` to no cell) is still the
scenario's to check.

## Bytecode, function lookup, and spawn / drop handlers (1.7.104 & 1.6.1170, read in IDA)

| ID | Function | Notes |
|---|---|---|
| 21883 | `Script::SetCommand` | `void(Script*, const char*)` (`0x1403435e0`, read in IDA 1.7.104). Frees old `Script+0x38` text and allocates/copies each queued command's string from `442672`. |
| 21954 | `ScriptCompiler::Compile` | `bool(ScriptCompiler*, Script*, TESObjectREFR* target, COMPILER_NAME, bool)` (`0x140347930` / 1.6.1170 `0x1403412d0`, read in IDA at call site `0x140343D69`). `aCompilerName == 1` marks console; ignores `target`; safe hook alongside harness `441582`. |
| 21886 | `Script::Invoke` | `bool(Script*, TESObjectREFR* target, void*, void*, bool)` (`0x140343960`, read in IDA 1.7.104 at `0x140343DA0`). Passes `target` to `23336` and can substitute or suppress execution. |
| 23336 | `Script::ExecuteContext` | `(Script*, void*, void*, TESObjectREFR* target, bool, uint32_t)` (`0x140386F20`, read in IDA 1.7.104). |
| 23326 | `Script::ExecuteBytecode` | `bool(void* context, Script*, TESObjectREFR* target, ...)` (`0x140385B40`, read in IDA 1.7.104). Resolves `0x1C` (`ScriptReference`) prefix before `23329`; returning `true` from `23329` advances `v13 = v35 + v27` without error (inferred from IDA `23326` and measured on duo). |
| 23329 | `Script::ExecuteOperation` | `bool(void*, Script*, uint32_t opcode, TESObjectREFR* target, ...)` (`0x140386320`, hooked by `GlobalEvents`, read in IDA 1.7.104). Opcodes `< 0x100` are VM ops (`0x15` = `set`); `>= 0x100` call `21963`. |
| 21963 | `Script::LookupFunction` | `SCRIPT_FUNCTION*(uint32_t opcode)` (`0x14034A230`, read in IDA 1.7.104). Splits two `0x50`-stride tables: `0x0100..0x02C0` (`0x14208d130`, console/debug commands) and `0x1000..0x12E0` (`0x14207ea90`, gameplay/world script functions). Entry fields: `+0x00 functionName`, `+0x20 referenceFunction`, `+0x30 executeFunction`, `+0x40 conditionFunction`. |
| 22000 | `AddItem` handler | Evaluates `TESLevItem` via `InventoryChanges::AddLeveledListResults` (`16127`, `0x14023BEE0`, read in IDA 1.7.104), dispatching through actor vfunc `0x5A` (`37525`) or `AddToInventoryChanges` (`19688`). |
| 22002 / 22004 | `Drop` / `DropMe` handlers | Read in IDA on 1.7.104: call `Actor::RemoveItem` (`37797` → `TESObjectREFR::RemoveItem` `19689`) with `ITEM_REMOVE_REASON = 3` (`kDropping`), bypassing `PlayerCharacter::DropObject` (`40454`). |
| 22104 / 22532 | `PlaceAtMe` / `PlaceLeveledActorAtMe` handlers | Read in IDA on 1.7.104 & 1.6.1170: call `TESObjectREFR::PlaceAtMe` (`22511`) → `TESDataHandler::CreateReferenceAtLocation` (`13723`). |

## A guest's `player.unequipall` (2026-12-04, IDA 1.7.104 read, duo measured)

- **Read:** the command table's `UnequipAll` entry (opcode `0x12CD`, `0x14208caa0`) has `referenceFunction` (`+0x20`) 0,
  though its handler (22352) unequips the line's reference (it casts it to `Actor` and calls `UnequipAll` 38899; no
  reference, nothing). `EquipSpell`'s entry (`0x142089da0`) has 1.
- **So a guest sends it to the host:** `HookOperation` (23329) takes the target only for a reference function, and
  `ClassifyConsoleCommand` routes a world function without a local player target to the host, its `player.` prefix
  stripped. The host runs a bare `unequipall` on no reference.
- **Measured:** on the guest, `player.unequipall` changed nothing (both hand spells and the four armor pieces stayed;
  it printed nothing); on the host it unequipped everything; our `Actor::UnEquipAll` through the harness emptied the
  guest's hands and armor.
- **Open:** the table's flag does not say which non-reference functions act on their reference, and the line's
  `player.` prefix alone cannot decide it (`player.setstage MQ101 10` names the player and changes a quest). The
  harness reset unequips through `unequip_all` meanwhile (`bugs.md`, "A guest's console line on its own player").

## A guest's `teachword` / `unlockword` (2026-12-04, IDA 1.7.104 read, duo measured)

- **Read:** both are world functions with `referenceFunction` 0: `UnlockWord` `0x1245`, `TeachWord` `0x1246`. Their
  handlers act only on this game's player, never the line's reference:
  - `TeachWord` (22294, `0x14035A220`): `TESForm::SetPlayerKnows` (14639) on the word, then gives `g_thePlayer` (vtable
    `+0x678`, `PlayerCharacter::AddShout` 40629) each shout that holds it (23363, the shout's spell for the word) and
    whose first word is known (23357, the last word known in a row, -1 when the first is not): taught a second word
    alone, the player knows it but gets no shout.
  - `UnlockWord` (22295, `0x14035A420`): `g_thePlayer`'s vtable `+0x680`, `PlayerCharacter::UnlockWord` (40630), which
    sets the word's unlocked flag.
- **So a guest sent them to the host** (since `40ce2524e`): the host's player learned the guest's words and the guest's
  none. Measured on the duo: after the guest's two lines the host's player knew and had unlocked `WordFus`, the guest's
  neither, and the guest's console printed nothing. The guest's three-word shout scenarios teach their words this way.
  Inferred, not traced before the fix: the guest then cast no three-word Unrelenting Force
  (`fus-ro-dah-guest-hits-host`, `shout-disintegrates-lying-host`); with the fix both pass 3 of 3.
- **Fix:** a non-reference function whose handler's own code calls a player's progression (NativeReach's sinks, plus
  40630) runs on the guest's own game (`HookOperation` → `NativeReach::CallOf(handler)`, `ClassifyConsoleCommand`'s
  `aPlayersProgress`). Papyrus `Game.UnlockWord` (55501) calls both 40630 (`0x140A25824`) and 14639, so it was
  progression already; the console's `UnlockWord` calls only 40630. `AdvancePCSkill` (22367, a no-op in the release
  build) and `IncrementPCSkill` (22368) run locally by the PC rule below.
- **Not "addresses the player":** the handlers that reference `g_thePlayer` (data refs, listed from the table in IDA)
  include the world's `KillAllHostile` (441587), `SendAssaultAlarm` (22206), `SetCellOwnership` (22374) and
  `FastTravel` (22612), which keep going to the host.
  Scenario `guest-console-teaches-own-word`; GameTests "A guest's console teachword and unlockword teach its own
  player, not the host's"

## A guest's `ModPCMiscStat` and the PC commands (2026-12-04, IDA 1.7.104 read, duo measured)

- **Read:** `ModPCMiscStat` (opcode `0x1137`, table entry `0x142084bc0`, handler 22207) adds to this game's misc stat
  (`MiscStats_Add` 16359 on the table 400661) and takes no reference. `QueryStat` (55489) reads the same row
  (`MiscStats_Query` 16362, the row matched by its pooled name; false while the table's enabled byte, set at MainInit
  36632 by 16356 and cleared only at the quit teardown 36551, is off). The console's `GetPCMiscStat` (21579) reads by
  CRC and skips that byte.
- **Measured:** a guest's `modpcmiscstat "Bribes" 3` left the guest's row at 0 and raised the host's by 3: the
  classifier sent it to the host (a world function, no reference, not a read). So `dialogue-picker-gets-speech-experience`
  had set the host's stats, and the host's persuade asking the guest's `QueryStat("Bribes")` read the guest's true 0.
- **Rule:** the engine names the commands acting on the player `PC`; a guest's runs on its own game. Each handler the
  rule moves was read and acts on `g_thePlayer` alone, with no reference: `WakeUpPC` 22282, `SetPCSleepHours` 22302
  (`StartSleep`), `AdvancePCLevel` 22327 (base level + 1), `AdvancePCSkill` 22367 (does nothing in the release build),
  `IncrementPCSkill` 22368, `SetPCYoung` 22547, `SetPCToddler` 22548 (player flags), `SavePCFace` 22761 (writes the
  player's face to a file), `ModPCMiscStat` 22207. The faction ones (`SetPCExpelled`, `SetPCFactionMurder`, ...) are
  the party's crime by design and stay the host's (`ConsoleCommandRules`). GameTests "A guest's console stat change is
  its own player's" (the fake classifies by the table's name, as the hook does).

## A guest's line on its own quest (2026-12-05, IDA 1.7.104 read, duo measured)

- **Read:** `SetStage` (opcode `0x1039`, handler 22151 `0x1403546C0`, no reference function) takes the quest as a form
  param: `ObScript_ExtractArgs` (21910) reads every form param through `Script::GetReferencedObject` (21909,
  `0x140344B80`: the compiled line's referenced object number n, from its list at `Script` `+0x60`, form at `+0x10`).
  A quest not running (`+0xDC` bit 0 clear) with `+0xE0` not -1 is left alone; otherwise
  `TESQuest::EnsureQuestStarted` (25003) must succeed, `TESQuest::FindStage` (25028, the stage list at `+0xE8`) must
  find the stage ("Stage %i not found"), a just-started quest skips a stage with its flag byte `+2` bit 2, then
  `TESQuest::SetStage` (25004) changes this game's instance (it raises the current stage only: the review's read of
  `0x1403D0E14`, the fake follows it).
- **Measured:** `client-beast-form-stays-client` failed 1 of 1 on dev: the guest's `setstage 2BA16 100` (the change back)
  went to the host (a world function, no reference). The host's log shows its own `PlayerWerewolfQuest` started at stage
  100 (`HostWorldState: sent 1 quests: 2BA16 stage 100`) and its `ShiftBack` calling `Actor.SetRace` on its player;
  the guest stayed a werewolf. The quest is the guest's own: its own `WerewolfChangeEffectScript` started it
  (`PlayerNatives: quest 2BA16 started by this guest's own script`, `PlayerNatives::IsOwnQuest`). With the rule below,
  6 of 6 passed in clean sessions; one session's runs after a failed old-build run stayed failing (its leftovers).
- **Rule:** a guest's console function naming a quest of its own (`PlayerNatives::IsOwnQuest`) or one per player
  (`SystemQuests`) among its form params runs on its own game (`GlobalEvents`' `NamesOwnQuest`). A `set` stays the
  host's as before: its destination may be a shared global even when the right side reads an own one.
  GameTests "A guest's console setstage on its own quest changes its own instance".
