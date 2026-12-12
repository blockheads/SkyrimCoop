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

36991 case 10 resolves the handle, clears the queued bit via 37319, reads the victim's current killer and
calls the virtual kill entry. The player's 40733 records the supplied killer before it calls 37896. Apply
nullable credit at the first entry, and retain the original attacker on the queued observation. 37896 can
count a deferred kill and return with the actor alive. 40036 can later enqueue a different kill for the local
player when a counted hold ends. Only the authorized copy hold is reduced to one before release. A real
actor's scripted hold stays intact. Report a transition only across the matching call on the same life.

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

## Wiring

1. Construct a plugin-lifetime `Coop::Native::Pairs s_pairs{copies, events}` with all `PairEvents` functions
   supplied. Bind `Hooks::BindPairs<s_pairs>()` once during startup and pass `&s_pairs` as `GamePorts::kills`.
   Existing plugin source patterns cover both directories. The detours pass through until bound.
2. At each serial native update boundary publish the full set of participating and eligible actors with
   `s_pairs.Publish(world, tick, bindings)`. Use current `ActorAnimation::ObserveGraph` keys. Supply the owned
   NPC's handle, zero for the local player and copies, and the player and copy bits separately. Forward the
   existing graph manager destruction callback to `s_pairs.Forget(manager)`. Keep the old bindings through
   the end of each update so a later KillActor can follow PairEnd. Tick uses the session playback time base.
3. On `select`, use published session and owner facts and the selection rule. Return true to defer and post
   that value to serial `Game::SelectPair`. Post `hit` to `Game::Kills().Hit` through the same ordered path.
   Never mutate the game from a worker. Feed `Eligibility(body)` to the host check, and use the same pure
   eligibility rule for `eligible`, including the dead, process and summon facts for native NPCs.
4. Forward `protect`, `queued`, `cancelled`, `delivered` and `ended` to the matching callback-safe methods on
   `Game::Kills()`. Protect all ordinary hits on a claimed victim, including third parties. For `suppress`, use
   `Kills().Suppress(contact)` and cover start before publication with the exact registered instance and
   `SuppressContact`. The start argument covers the first update and registration before activation.
5. Suspend streamed graph jobs before native entry and resume from a fresh sample after exit. Check
   `ClipDeathAllowed(key)` when coordinating copy upkeep. The port releases a copy's scripted hold at the
   authorized kill itself. Existing movement upkeep can renew the hold. Decide centrally how two-copy
   observers should play the scene.
6. `Die(key)` has no attacker argument. Resolve `credit(key)` from the accepted fatality by world and victim
   life, returning empty when no native credit is due. Pass `award` to the existing confirmed reward path.
   Keep player crime, confirmation, fall and drag authority in sync.
7. Stop new input, drain accepted work at native boundaries (`HasPending()`) before dropping actors on a
   same-world stop, and let `KillMoves::Shutdown` restore while handles are valid. Call `Clear()` before world
   replacement with callbacks still alive. Cancelled nodes remain identifiable until discarded or consumed.
   Keep hooks and callback storage live through that drain. A missing or changed binding fails closed.

## Outstanding checks

Run the low-health wolf fixture with a guest starter, then the frozen wolf and crossed attacks. Trace each
registered handle, shared generation, task transfer and the single death with null native credit. Include a
player victim, partial registration, a wall, a blocked starter, same-update end before kill, inline dispatch,
a real scripted hold, duplicate queueing, cancellation, handle reuse, graph replacement and player camera
recovery. Verify the ordinary NPC wind-up separately. No new tests or live results accompany this port.
