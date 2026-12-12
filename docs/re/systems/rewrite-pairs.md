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
handler after the lock is released. A discard through 36669 has no dispatch. The adapter transfers one
local task ID from input to node to output without touching Skyrim's payload.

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

## Wiring

1. In `plugin/Play/Runtime.cpp` construct one plugin-lifetime `Native::Pairs s_pairs{s_actors, &Award}`.
   Supply a serial `void Award(const Fatality&)` for the confirmed reward. Call `Hooks::BindPairs<s_pairs>()`
   once in `ConnectHooks` before jobs run. Set `.kills = &s_pairs` in `Runtime::Ports()`. The intercept
   initializer installs the 1.7.104 detours. The plugin and sync source patterns already cover these files.
2. Pass the live world's `KillMoves&` through `Game::Live` to `Game::Host` with `host.emplace(session, kills)`
   and `pairs(aSession, activities, &aKills)`. The two-argument `HostPairs` constructor leaves native checks
   and immediate protection disconnected. At grant the host checks its own NPCs and protects the victim
   before the loopback notice. Only the ordered grant can start playback. In `Game::Host::OnPair` pass
   the life returned by `pairs.Step(...)` to `EndLife(*confirmed, nullptr)` when present, as in `StopPair`.
   This reconciles an early victim-owner confirmation on cancellation without a reward or invented fall.
3. Once per native update, after `animation.Capture` has published the current graphs and before
   `kills.BetweenFrames`, call `s_pairs.Publish(game.Kills().Callbacks(), aNow, bindings)` on the serial
   thread. Use the raw monotonic milliseconds passed to `Game::UpdateAt` for both layout and task delivery.
   Replay alone maps the writer's tick through `PlaybackClock::Frame(attacker.actor, starter, {layout.tick})`.
   Publishing twice could close the same-update window between PairEnd and KillActor.
4. Publish a complete set, including the local player, owned high-process NPCs and registered copies.
   Use `s_animation.ObserveGraph(world, life)->key` after checking availability. For each
   `Native::PairBinding{key, handle, player, copy}`, use the NPC's owned `ActorSource::handle` or zero for
   the local player and copies. A guest player copy has both bits set. Keep the same bindings through
   death and cleanup while valid. Forward manager destruction to `s_pairs.Forget(manager)` alongside
   `s_animation.Forget(manager)`. A missing binding prevents proof of the old instance.

### Frame and worker order

Pin `game.Kills().Callbacks()` on the serial thread for that world. The adapter pins the same inbox in
each actor binding and accepted job. Workers only read immutable values or post value reports. They never
look up the current game. The snapshot can be absent after detach.

- 38949 and 32803 call `Select`. A refused targeted selection lets 42350 retry immediately. 42828 closes
  the native swing and posts `Hit`. Keep `kills.Update` before `session.Drain`. It admits the same open swing
  once and sends the request. Do not also call `Game::SelectPair` or perform a second swing.
- Keep `kills.OnNotice` on ordered delivery. Keep `kills.BetweenFrames` before motion presentation. Only
  there can a grant enter 38953. The local token is reserved before entry for synchronous observations.
  Both successful 32782 registrations, current membership, the two flags and the selected action still
  have to match after the call. Start reaches the host before nested reports drained next update.
- In graph playback, check `s_pairs.OwnsGraph(key)` before applying streamed work. Let the native graph
  run for both participants, including on two-copy observers. Drop old replay jobs and resume from a
  fresh point after exit. The query covers preparation and restoration. `kills.Paired(loop)` already
  excludes playing participants from motion presentation. In copy upkeep use
  `s_pairs.ClipDeathAllowed(key)` to avoid renewing a scripted hold during the authorized clip.
- 38586 protects against competing blows. 63092 checks the exact registered victim. 36993 posts
  `Queued` only after acceptance. Its result separates permission from nullable native credit.
  Dispatch checks the same inbox, job, actor and instance. `Delivered`, `Cancelled` and `Ended` only post
  reports. Controls can be restored while an accepted job is still pending. `Die(key, credit)` plays the
  host's confirmed death. A false result means no call was issued. After submission, observe the same
  life until dead or retired, even under a scripted hold. Never issue a second kill to settle the first.
  The starter retains its original attacker even when local credit is null.
  Keep the existing host life, motion, drag and player crime rules on their respective paths.

### Saving and leaving

Use `kills.Settled()` on the serial thread and also `host.pairs.Settled()` on the host. Check both alongside
inventory in `SavePoint`, the cached `SavingRecords` branch and `CaptureSave`. Include local settlement
when declaring installation complete in `WorldLoad::Finish`. A missing victim can leave confirmed playback
waiting for that life to be observable again or retired. Keep progressing ordinary frames while waiting.

For a normal stop, stop input and drain accepted native work while handles are valid. Run
`kills.Shutdown(loop)` before `Game::ReleaseWorld` clears copies on leave. It closes admission, restores
the owned halves and detaches the inbox. Repeating shutdown after detach skips native work.
In `Runtime::PreparingLoad` call `s_pairs.DetachJobs()` immediately before handle reuse, alongside the actor
and graph withdrawals. If the new world's inbox has not been published yet, withdraw its pinned handle
with `Detach()` too. A forced transition cannot wait for old callbacks. On the serial thread call
`s_pairs.Clear()` after shutting down the old world and before publishing replacement bindings.
Cancelled task nodes stay identifiable until consumed or discarded. Keep the hook storage alive through
that drain. `s_pairs.HasPending()` covers native work including those nodes, separately from sync settlement.

## Outstanding checks

The fake flows exercise the callback handoff, late hits, cancellation, held deaths, recovery and credit.
They cannot establish native queue transfer or AI fallback. Run `native-pairs` on the isolated pair
with a guest starter. Check shared registration, guest KillActor, one death per game, null guest credit,
the guest actor as the host's native killer, fall timing and restoration. The scenario observes engine
events. Trace 36993 through 36991 separately for queued and inline work.
Follow with the frozen wolf, crossed attacks, a player victim, partial registration, a wall, blocked
starter, same-update end before kill, a real scripted hold, duplicate queueing, cancellation, handle
reuse, graph replacement and camera recovery. Verify the ordinary NPC wind-up separately.
