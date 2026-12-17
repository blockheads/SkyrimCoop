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
| Held spell or shout | `Actor::SelectSpell` (38826) returns at `6d9fd5` when the slot already holds the spell. Otherwise it sends `TESEquipEvent` for the old spell (`SendEquipEvent` 38386 at `6da029`) and the new one (inlined at `6da1bb`). The voice setter 38770 sends it twice the same way. `EquipSpell` (38895, 38928) and `ActorProcess::AddEquippedObject` (39192) send none. The observer takes the player's events for a spell or shout. |
| Player base | `TESActorBaseData::SetLevel` (14385) writes the level then calls virtual slot 0x0A with flag 2. `Actor::AddShout` (38718) calls that slot with 0x10 at `6d4230`. The TESNPC and TESActorBase tables (195816 and 195790) both resolve it to `TESActorBase::AddChange` (24385). |

For ordinary forms 24385 jumps to `TESForm::AddChange` (14607) at `3b04cc`. The change recorder
(35576) returns true after submitting the flags at `616d86`, even for a repeated mark. Rejected
marks return false. The intercept copies the ID before the call and forwards the flags and result.
The adapter selects recorded marks on NPC 7 for the flags `FormState::Save` serializes. Race completion
uses the local player reference 0x14. Selected menu closes cover changes made inside menus.
Cell loads can mark many leveled actors' bases. The 24385 detour skips per-call diagnostics
(`kRecorded = false`). Its callback still receives Skyrim's own result for each mark.

## Capture and gaps

Only the host sees the `Save` boundary. Its save contains the last sheet received from each
guest. A guest's timers and view can therefore be stale on a host reload. They travel with the next
changed sheet or with the guest's exit report if it can still send one. A chosen hand spell or shout
is compared while playing: a favourites key changes it without any menu (native-death readied one
1.2 s before the host's save). Measured: one report a change, a 0.65 ms read and a 13.4 KB record.

Wire `Hooks::SetActorBaseChangeCallback(&Coop::Native::ActorBaseChanged)` and call
`Native::WatchProgress()` once the UI is ready. Stop on the registering thread before unload and
clear the callback. Call `Runtime::Progress::Start` with the installed character and `Stop` before
replacing the world. Between frames call `Capture` only while the local player is ready and playing.
The guest's first call checkpoints the actual installed bag, alive state and sheet together.

`NextProgress` schedules one read for a new revision or boundary. A busy read leaves that work
pending. `DecideProgress` compares against the last submitted sheet and the guest's local record.
An inventory-only checkpoint preserves the last submitted sheet for the exit comparison. Only
the revision sampled before the read is consumed. The host skips local files.

`Game::ReportCharacter` queues a submission without an acknowledgement. Allow the host's next
update to consume its loopback before taking the save image. Flush a guest's report before
disconnecting. A failed guest file write retries the captured record once on the next ordinary
call. Persistent failure returns false until a new event or boundary requests a fresh capture.

Partial skill XP, scripted perk or spell edits, word unlocks, spending souls, favorites and crafting
knowledge have no universal notification here. Perk removal (40682) uses the task queue, so its return
cannot confirm completion. The next selected menu close, other trigger, save or exit picks up
these edits. A confirmed personal change in an existing inventory or player callback can call
`Native::SignalProgress()` directly. Signal inventory changes, but skip damage and regeneration ticks.
A crash before the next capture can lose intervening changes.
