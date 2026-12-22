# Native paired actions on Steam 1.7.104

Read in `SkyrimSE_1.7.104.i64` on 2026-12-12. See the [read journal](../journal/1.7.104/rewrite-pairs.tsv),
[earlier engine evidence](kill-moves.md) and [handler contract](../../design/rewrite.md#5-the-same-pattern-for-a-kill-move).
These are static observations. The new detours still need live validation.

## Selection and registration

- 38949 selects unless the action was already resolved. Query mode returns before 32803. Read the actor's graph
  random before 38949, then the names, idle and target from that same action at 32803. Refusing 32803 makes the
  targeted player attack in 42350 clear the names and target and retry through 41557. No second swing is needed.
  42828 precedes the ordinary hit in 38603 and carries no clip identity. A delayed hit on the same actor can
  conservatively close a newer window. An equivalent retry for AI attackers remains unverified.
- [The 1.7.104 actor state reads](actor-state.md) identify the start states written by 39004, the swing in
  42810, recoil and the exit through 42814. While a request is open, read the same swing on the serial thread.
  Refusal, HitFrame, interruption, death or a lost registration closes it. An AI pick can be idle before its
  first swing. Once it starts, idle closes it too. The local grant deadline is one second of writer time, a
  conservative fallback for a frozen graph or unanswered request. A late grant releases the roles without
  playing a second attack. This deadline never cancels a started pair, an accepted job or a confirmed death.
- A granted 38953 enters 32803 directly, sends the event through 43567 and runs 39004. Inside 32803 the target
  half can re-enter 38949 through 41557. A successful 39004 for a kill action calls 38613 with no killer for the
  lead and with the lead as the victim's killer. Both receive the kill flag.
- 32803 can return success for an existing pair. On a new instance it calls 32782 separately for the two handles,
  using the addresses of the two event fields on the action. Capture each successful registration before layout.
  Use the same local generation only for the same instance in this call. 32782 finds clips via 32818, which
  pushes two pointers per graph into a scratch array. 68175 releases its allocation. The first generator must exist.
- 32808 calls 32784 under the manager's read lock. Observe which scene actually contains the handle. A pointer
  saved at registration is only an equality key. 32796 increments the active generator count later. 32797 can
  run more than once and clears the participant count at +0x70 before sending PairEnd. Keep the generation from
  before the call so re-entry cannot end a replacement. 32809 also calls 32784 and can stop both halves.
- 32792 passes 78260 a three-float support mark in game units. Only the partner controller's actual mark can
  match the current `PairSweep`. A lead-as-support sweep or a mark different from the transmitted partner
  position retains Skyrim's result. 63092 compares the event bodies with the listener's watched bodies at
  +0x28, count +0x30. After the original, only a newly raised trigger on a watched body is a candidate.

## Following one kill

37316 records a killer handle on the victim. It and 36911 check for a duplicate. Only the call from 36911
into 36993 proves acceptance. Task 10 contains the victim handle at +8. A disabled pool or failed queue
push dispatches that same input buffer inline through 36991.

For a queued task, 36778 holds the queue spin lock across 36772. The latter copies 0x80 bytes into a new
node at +8 and writes the queue tail at +0x20. 36770 copies the head at +0x18 to its output and frees the
node. Remember the node **before** pop. Both 36890 and 36891 pass that same output buffer to the queue
handler after the lock is released. The adapter transfers one local task ID from input to node to output
without touching Skyrim's payload.

36669 changes the queue vtable and repeatedly pops a 128-byte buffer at 0x6603AC. There is no dispatch
or actor access to clear a bit. Its direct callers are teardown paths. 36546 destroys the two Main queues
at 0x652A10 and 0x652A63. 36708 drains a queue and closes its event handle before tail-calling 36669.
36730 is the deleting destructor. A discarded entry may therefore be observed after its actor has gone.
Only a still-live world may resolve a discarded task on the frame thread.

The queued bit belongs to the actor's middle process. A new graph or model alone can change the
[registration](../../../Code/adapters/Animation/ActorAnimation.cpp) without replacing that process.
A stale clip may release its own flag, but its animation and death permissions end with that clip.
Compare the process pointer only after resolving the original handle, actor and form again.

On Steam 1.7.104, 36911 sets the victim's queued bit through 37319 at RVA 0x66810A, **before** calling
36993 at 0x668117. The matching clear runs in 36991 at 0x669F94, before reading the killer at 0x669F9F.
37316 refuses a second request while that bit is set (0x6779F4). 37319 delegates to the actor's current
process when present. If a disconnect suppresses dispatch, release this bit on the surviving victim of
that pending task. A world replacement forbids this write, even when the incoming handle is identical.
See the [additional reads](../journal/1.7.104/rewrite-handlers.tsv).

The task lock protects only node transfers. Allocate before pushing. Neither the actor map nor the inbox
uses that lock. A discard moves the node into a separate list for the frame thread to report on the next
publication. Detaching withdraws the old inbox. Any linked job still follows its own node to dispatch or
discard so a replacement world cannot execute it.

36991 case 10 resolves the handle, clears the queued bit via 37319, reads the victim's current killer and
calls the virtual kill entry. The player's 40733 records the supplied killer before it calls 37896. Apply
nullable credit at the first entry, and retain the original attacker on the queued observation. 37896 can
count a deferred kill and return with the actor alive. 40036 can later enqueue a different kill for the local
player when a counted hold ends. Only the authorized copy hold is reduced to one before release. A real
actor's scripted hold stays intact. Report a transition only across the matching call on the same life.

A death event alone loses two distinctions. First, a task accepted before PairEnd may run afterwards.
Dropping it at exit can leave a living victim on the other games. Second, a counted hold or discarded task
may be followed by a different kill on that life. Crediting the later event gives the wrong player the kill
and control of the fall. Keep the specific task through completion for [R1, R3 and E6–7](../../requirements/features/kill-moves.md)
and the [queue identity requirement](../../design/rewrite.md#5-the-same-pattern-for-a-kill-move).

| Caller and callee | Return RVA | Offset in caller |
| --- | --- | --- |
| 32808 membership to 32784 | 0x550478 | 0x88 |
| 32809 removal to 32784 | 0x55051C | 0x6C |
| 32792 layout to 78260 | 0x54E75E | 0x5EE |
| 42838 KillActor to 37316 | 0x7CD535 | 0x105 |
| 38614 EndKillMove to 37316 | 0x6CC89A | 0x5A |
| 36911 accepted kill to 36993 | 0x66811C | 0xEC |
| 36775 pop to 36770 | 0x662C5D | 0x2D |
| 36799 try-pop to 36770 | 0x6642DB | 0x2B |
| 36991 task 10 to virtual KillImpl | 0x669FDA | 0x6BA |
| 40733 player to 37896 | 0x75E3F1 | 0xF1 |

## Verifying callers on Steam 1.7.104

At hook installation `Engine::CallReturn` checks the destination of the E8 immediately before
the saved return address. `Engine::VirtualReturn` checks the complete indirect instruction.
The unpacked 1.7.104 executable matched all 13 direct calls and three indirect instructions below.
Both payment checks run at installation, even if nobody trains or pays a fine.

Each mismatch logs the site and adds one to `Engine::UnverifiedCallers()` for this plugin instance.
The count survives loads and disconnects. Check `unverified_callers` in each game's status and
report `snapshot.json`. A scenario requires an integer zero from each game. Detour installation
errors are logged separately. These checks cannot detect a later patch, a wrapper that changes
the return address seen by a hook, or the actual destination of a virtual call.

The first three rows form one installation group in `Intercepts/Pairs.cpp`. A mismatch at
**any** of those ten sites skips the group and blocks hosting and joining. The hit callback at
38586 checks protection for the claimed victim. Death attribution through 40733 and 37896 depends
on recognizing task dispatch and the nested player call. Keeping those callbacks alone would lose
that context. Solo play needs no pair registration.

| Path | Caller → destination or instruction bytes | Effect of a mismatch |
|---|---|---|
| Pair membership and sweep | 32808 → 32784, 32809 → 32784, 32792 → 78260 | Refuse the session. Participant protection during membership checks, removal or layout cannot be verified. |
| Kill, queue and player | 42838 → 37316, 38614 → 37316, 36911 → 36993, 40733 → 37896 | Refuse the session. Kill source recognition and queue tracking depend on these calls. |
| Pop, try pop and task | 36775 `41 FF 50 30`, 36799 `FF 50 30`, 36991 `FF 90 70 08 00 00` | Refuse the session. Task removal and dispatch would lose attribution. |
| Explosion | 43830 → 13723 | Skip direct placement notifications from 13723. Attachment can still share non-hazards. A PHZD child stays local and a separately placed hazard can be missed. |
| Open | 19757 → 14287 | Skip 14287 notifications, including live changes and guest container closes. A model load cannot masquerade as a live change there. The separate 14297 sequence hook remains. |
| Console save | 22940 → 35727 | All device 2 saves follow the synchronous manual path, including the console. Journal overwrite still gets its actual result. |
| Delete queue | 56154 → 53955 | Skip the queue and completion hooks. Refuse hosting and joining on Steam and in the local harness. |
| Fine | 40659 → 37511 | Skyrim charges the native payer. No amount is captured for party splitting. |
| Training | 52667 → 37511 | Skyrim charges the native payer. No tuition is reported to the host. |

`Runtime::SessionProblem()` requires the verified delete queue with 53955 and 56116, then the
verified pair callers and all 18 detours in `Hooks::PairHooksReady()`. Admission checks the actual
trampoline slots after MinHook creates and enables the delayed hooks. A missing detour can therefore
refuse a session even with zero unverified callers. The log identifies the first missing pair detour
by its address library ID. A separate probe at the same address cannot satisfy the check.

`Online::Invite`, `Online::Join` and `LocalPlay::Open` refuse before creating a party or copies.
The deletion diagnostic takes precedence when both groups fail. Resolve the conflict and restart
Skyrim. Solo saving has no new prerequisite.

When those checks pass, a nonzero `unverified_callers` counts optional failures. The guest sees
one warning with the count and log guidance in the character picker's message, alongside any
explanation for a missing character. Redrawing the panel builds the same line from the current
facts. Hosts have no picker, so starting a Steam party adds one local system line to chat. Inviting
more friends adds none. Find the individual sites in this game's `logs/tp_client<instance>.log`.

The existing save guard alone cannot guarantee recovery. For an accepted ordinary delete,
`DeleteSignal::Returned` cannot treat an unseen job as finished. Without its completion,
`ActorCopies::CheckDeletions` must wait until the handle stops naming that exact reference.
A still-live handle can therefore keep saving blocked even after the party ends.

## Where the victim falls

[The physics read](physics.md) distinguishes a reference from its ragdoll. On 1.7.104, 37309 calls
19790 to write the reference position, optionally places the character controller and updates the
loaded node. It has no direct loop over the ragdoll. In contrast, 78082 takes the world write lock
around 60898, which sets the motion transform and updates moved-body information.

The starter samples its observed ragdoll after death. A quiet second within half a game unit of the
last reported position ends the fall. This measures the root and can miss a longer pause or motion of
individual bones. A drag or writer departure can still take over at the last accepted sample.

Each receiving game lets Havok simulate the fall. Only entry and the reliable resting position arm
a correction. A delayed death or missing model leaves it pending. Samples can update the destination
without rearming it. Once the same life is dead, lying in the same cell and out of the kill move,
a reference already at the target consumes the correction. Otherwise read the whole active ragdoll
under a world read lock. Require dynamic bodies in the same world, release the lock, then use 78082
to translate each bone by the same offset with its existing rotation. Update the reference with 37309
without resetting the controller. No velocity or motion type is set. Live checks still need to compare
the visible body and the reference after Havok steps, especially on slopes and across a delayed death.

## What the local player gets

The journal records 37896 at +0xA78 building an ActorKill event with the killer followed by the victim.
38338 supplies its source. Dispatch in 38313 calls sink slot 1. Setup in 37133 passes the object at
381142 to 37154. Its vtable 207225 leads to the statistics callback 37011. That callback requires
the local player as killer and reads the victim's keywords to select the miscellaneous statistic.

The starter retains the original killer before clearing local native credit, unless the starter's game owns the
victim (`KillCredit`): its own NPC or its own player dies by its native kill with its killer,
so +0x108, OnDeath's akKiller, the story kill event, the statistics callback and murder follow as in Skyrim
(journey-dungeon-trip 20261220-043016 read no killer before; not journaled: IDA closed). Only a copy victim's
starter clears it. After host confirmation of a local player killing an NPC it does not own,
[`Pairs::Award`](../../../Code/adapters/Pairs/Tasks.cpp) calls just that statistics sink (`AcceptBlow` sets no
reward when the sender owns the victim). The same dead victim has to resolve. A missing registration delays the native
call until the victim returns or its life retires. Retirement discards an undelivered update.
This does not replay the death, story dispatch, perks or loot. There is no such award for a player
victim. Verify the actual stat, other side effects and player crime separately in Skyrim.

In vanilla Skyrim, a fatal plain blow (`37335` -> `38468` -> `38606` at `0x1406cc43b` -> `37316`)
passes the attacker into `PlayerCharacter::KillImpl` (`40733`), which sends `BGSActorDeathEvent`
on `PlayerCharacter+0x338` (`41035`) with that killer handle and forwards to `Actor::KillImpl`
(`37896`). At `0x1406aa981`..`0x1406aa99c`, a null killer overwrites `Actor+0x108` (`killerHandle`)
with `g_invalidRefHandle`, erasing the handle `38613` recorded on entering the pair. Passing the
confirmed attacker copy on the fallen player's own game (`KillCredit`)
preserves `Actor+0x108`, `BGSActorDeathEvent`, and both `TESDeathEvent` notifications (`37896` and
`37735` at `0x1406a126f`) without side effects: `37011` (`0x14066cfcf`) and `37896`'s perk/VATS
branch (`0x1406aa6cd`) require `killer == gPlayerCharacter3`, `PlayerCharacter` has no crime faction
(`37380` before setting `flags1` bit 2 at `0x1406aa80c`), `Justice::Murder` (`37426`) ignores
player-on-player kills on both host and guest, and `AcceptBlow` emits no `reward` for a player
victim. A starter that does not own the victim and a witness of a player's death keep null credit.

## Wiring and order

1. [Runtime](../../../Code/plugin/Play/Runtime.cpp) owns `Native::Pairs s_pairs{s_actors, s_animation}`.
   `ConnectHooks` binds the 1.7.104 intercepts once and `Ports` supplies the port to each world.
   Workers pin the world's `PairCallbacks` in their bindings and accepted tasks. They read its immutable
   snapshot and post value reports. They never look up the current game.
2. [`Game::UpdateAt`](../../../Code/sync/game/Game.cpp) drains `kills.Update(loop, aNow)` before
   `session.Drain()`. `Select` and `Hit` preserve callback order. Only the first valid owner report of
   a still-open wind-up can ask the host for a pair. The host checks NPC eligibility, acquires both
   activity roles and publishes victim protection immediately, before its loopback grant. Ordered
   notices go to `kills.OnNotice`. The host reconciles an early owner confirmation on cancellation
   without credit or a fabricated fall.
3. After animation capture, `kills.Capture` publishes bindings once per update. It uses the local
   player and host NPC sources and registered copies, checked against the current graphs. Graph
   removal withdraws the binding. Layout and delivery use the monotonic milliseconds from
   `UpdateAt`. Only playback maps the starter's layout tick through `PlaybackClock::Frame`.
4. [`KillMoves::BetweenFrames`](../../../Code/sync/kill_moves/Perform.cpp) runs before copy, movement
   and graph presentation. It reserves the local instance before calling 38953 so nested observations
   can match it. Only an ordered grant or a confirmed replay can enter. The start goes out before
   nested reports drain on the next update. Each game lets the native pair run, including observers
   with two copies. Queued graph playback is cancelled and resumes from a fresh point after exit.
5. The claim blocks competing hits and damage. Copy upkeep checks `ClipDeathAllowed` before renewing
   the deferred hold. The starter alone can deliver a blow. A confirmed victim on another game gets
   one `Die` submission, with a retry only if the call could not be issued. A submitted death under
   a scripted hold waits for observation or retirement. Controls and camera can recover while an
   accepted native task still awaits dispatch.

## Finishing a dying copy

Steam 1.7.104, IDA, 2026-12-12. The two notifications are separate. `Actor::KillImpl`
(37896) dispatches the first TESDeathEvent with `isDead = false` at RVA `6AAD14`, then
sets life to dying at `6AADC8`. The high process AI update (39637) checks life 1 at
`705169` and calls `Actor::KillImmediate` (37735 at `6A1170`) when its timer expires
or is absent. 37347 calls 39108 at `67A6B5` and 39108 calls 39637 at `6E6803`.
39368 and 39638 can also call 37735.
The essential recovery branches in 37347 write life 0. The ragdoll repair in 37359
can write life 1.

37735 tests and sets bit 23 of the actor's flags at +E8. On first completion it
resolves the recorded killer, dispatches the terminal TESDeathEvent at `6A12F2`
with `isDead = true`, then sets life 2 at `6A138F` and performs process cleanup.
When that bit was already set it just writes life 2. Calling 37612 directly misses
the notification and cleanup. Calling 37896 again would repeat the initial kill.
Keep the quiet projection of a death already in the past separate.

| Branch in 37735 | Treatment on a live copy |
|---|---|
| First completion flag, killer handle and terminal event (38319) | Keep. The authorized blow supplied the killer. A guest wolf has a null killer. |
| Murder alarm (bit 2) calls 37426, and for the local killer also 14412 on the actor base | Clear the alarm on the copy before completion. Only the owner handles crime and base changes. |
| Teammate (bit 26) decrements the local player's follower count | Preserve the bit. We never give it to a copy. A placed actor loaded with the flag may also be included in that game's saved count. |
| Life 2, graph and process cleanup | Keep the native cleanup. It resets greeting and sit state, ends interrupt and run-once packages, calls 39150 and frees process entries through 39339. It also updates the actor's own secondary flags. |
| Kill rewards, loot, factions and story | No second call to 37896, no additional reward or drop and no direct faction or quest changes in 37735. The event can still be heard by local listeners. |

Copy upkeep uses ragdoll entry outside the pair because copies skip the high AI timer.
`LiesInRagdoll` on a dying actor checks its ragdoll state, even in motion. A loaded
actor that skips ragdoll entirely and gets no other native completion can still stay
dying. Check scripted disintegration and non-ragdoll creatures separately.

In `20261212-210141-duo` on `e79a71b06`, both wolves reached life 2 with the
same root and 22 sleeping bodies. Only the host recorded the terminal event.
Both reported one dying event. The guest delivered one job with null native
credit, and its award sink ran once. This is why a dead-looking body alone
does not pass the [guest kill move check](../../design/testing.md#guest-kill-move-on-steam-17104).

## Saving and leaving

`Game::Live::Settled` checks inventory, local kill work and the host's claims for capture and
installation. A confirmed but unavailable victim can delay settlement until that life returns or
retires. An accepted host load request immediately refreshes the worker input gate. A refusal resumes
the same world. During `PreparingLoad`, `DetachJobs` withdraws the old inbox before handle reuse.

`ReleaseWorld` stops input and shuts down pairs before clearing copies. With valid bindings shutdown
closes admission, restores only the owned halves and detaches the inbox. It skips native cleanup
after forced detachment. The port clears those bindings. Old jobs remain identifiable through
dispatch or discard. `FinishFileJobs` also checks `HasPending` before allowing plugin unload.

## Outstanding checks

Check Steam and local admission with a changed pair caller and separately with a failed 38586
or 37896 detour. Both should refuse and leave solo combat and saving usable. With only an optional
mismatch, check the count on the picker and the host chat line across a second invite.

The [native-pairs run](../../design/testing.md#guest-kill-move-on-steam-17104) on 2026-12-13
confirmed one dying and one death event on each game for a guest attacking a host wolf.
Trace 36993 to 36991 for inline and pooled work, a discarded node and a counted hold. Check
a frozen wolf, crossed attacks, a player victim, blocked layout, contact at a wall, partial registration,
PairEnd before KillActor, departure during dispatch, handle reuse, graph replacement and camera recovery.
Check the ordinary NPC fallback and unconnected solo play separately.

## Runs behind the pair tests

- 20261218-092107: the host's copy stood 35 units off until `PairEnd`, then moved there in one frame.
- `kill-moves-every` 20261219-182152: no granted kill move reached the kill cam (41233, VATS mode 4).
