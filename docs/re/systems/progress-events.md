# Player progress events on Steam 1.7.104

[Reads on 2026-12-12](../journal/1.7.104/rewrite-progress-events.tsv). The four CommonLibSSE-NG
event source getters each return a process-wide dispatcher. The observer only needs the notification.
It keeps no payload, actor, menu or skill pointer.

| Trigger | Evidence in SkyrimSE |
| --- | --- |
| Level increase | `PlayerCharacter::LevelUp` (41566) passes the player and new level to 40306 at RVA `78e2f0`. It sends through `LevelIncrease::GetEventSource` (40319) **before** the call to `SetLevel` at `78e307`. |
| Skill increase | 41561 credits level experience at `78df8b` and calls 40303 with the player and skill at `78df98`. That sender calls `SkillIncrease::GetEventSource` (40320). Multiple increases can occur in the same loop. |
| Learned spell | `Actor::AddSpell` (38716) checks the player at `6d3f06` and spell types 0 or 9 before `SpellsLearned::GetEventSource` (38874) at `6d3f30`. |
| Soul gain | The value sink (38505) checks for a positive delta at `6c6f57` and calls `DragonSoulsGained::GetEventSource` (38520) at `6c6f61`. Restoration already silences that sink. |
| Player base | `TESActorBaseData::SetLevel` (14385) writes the level then calls virtual slot 0x0A with flag 2. `Actor::AddShout` (38718) calls that slot with 0x10 at `6d4230`. The TESNPC and TESActorBase tables (195816 and 195790) both resolve it to `TESActorBase::AddChange` (24385). |

For ordinary forms 24385 jumps to `TESForm::AddChange` (14607) at `3b04cc`. The change recorder
(35576) returns true after submitting the flags at `616d86`, even for a repeated mark. Rejected
marks return false. The intercept copies the ID before the call and forwards the flags and result.
The adapter selects recorded marks on NPC 7 for the flags `FormState::Save` serializes. Race completion
uses the local player reference 0x14. Selected menu closes cover changes made inside menus.

## Capture and gaps

Wire `Hooks::SetActorBaseChangeCallback(&Coop::Native::ActorBaseChanged)` and call
`Native::WatchProgress()` once the UI is ready. Stop on the registering thread before unload and
clear the callback. Start each installed character with its own reported sheet and current
`Native::ProgressRevision()`. Discard pending work from the replaced world.

Sample the revision before a read. When `ProgressDue` says yes, call `ReadCharacter` once between
frames with a playable character, outside loading and race editing. Pass its `sheet` to
`DecideProgress`. A busy read leaves the trigger and any boundary pending until safe to retry.
On `Unchanged`, consume only the sampled revision and keep the last reported sheet. Otherwise
write and report the same complete sheet, retaining it for a failed delivery. Advance the baseline
and sampled revision only after both succeed. This preserves events arriving during capture and
keeps transient changes visible to a later save or exit.

Partial skill XP, scripted perk or spell edits, word unlocks, spending souls, favorites and crafting
knowledge have no universal notification here. Perk removal (40682) uses the task queue, so its return
cannot confirm completion. The next selected menu close, other trigger, save or exit picks up
these edits. A confirmed personal change in an existing inventory or player callback can call
`Native::SignalProgress()` directly. Avoid signaling every equip, damage or regeneration update.
A crash before the next capture can lose intervening changes.
