# Shared dialogue on Steam 1.7.104

This maps the rewrite to the existing [dialogue findings](dialogue.md) and [copy upkeep](actor-ai-and-copies.md).
The witness checks below are from [read-only IDA work](../journal/1.7.104/rewrite-dialogue.tsv) on 2026-12-12.

## A blocking guard greeting

Steam 1.7.104, [December 17 observations](../journal/1.7.104/agent-suite-one.tsv). In
`guest-crime-flags` the guest could press Accept on topic `2A37F` during guard greeting `CD9EA`.
Both screens then showed the same row on a new list with no answer. The greeting belongs to
the blocking branch `3403E` in Skyrim.esm.

- StartDialogue (`35282`) builds candidates at `0x1405ef999`. The blocking branch at
  `0x1405efb54` skips the initial ShowList. Advance (`35285`) rebuilds at `0x1405f01c0`,
  then calls ShowList (`52857`) at `0x1405f01cd` with the choice flag from the root INFO.
  Keep these choices hidden until that native show, even when the movie could take input earlier.
- The `51509` hook submits the row, topic and displayed turn. The host refreshes before judging
  the vote. If the rebuild has overtaken it, the list number differs and the host restores the
  list without calling `35269` and `35283`. Equal row text cannot establish that the same INFO
  still applies to this player.

## One speaker, one script

- `24715` catches a press on an engaged speaker before Skyrim can ignore it. `37469` and `39643` suppress Talk
  and responses for another player. `37200` queues a start. A true result for a forced greeting acknowledges the
  queue. The host checks the actual manager speaker after the native start. During that start `52853` and `40496`
  are held until a local screen opens. `39465` and `38011` follow the current participant's handle.
- `35287` captures the topics tried by `35303`, including topics rejected for the host. The host asks `25544`
  for each available character and constructs options through `35254`. The menu can show one row with a different
  INFO for each eligible character. A new build invalidates the old vote even if the drawing stays identical.
  Only the host picks through `35269` and `35283`, or skips through `35290`.
- During judgement and `25616` dispatch, `Coop::Native::ActiveLine()` in `adapters/Dialogue/Conversations.h`
  exposes a thread-local context. Copy `line` for deferred work. It names the conversation, step, speaker life,
  player, character life, topic, INFO and quest. During judgement `judging` is true and INFO is still unknown.
  Dispatch stages 0 and 1 are start and end. An end matching the begun speaker handle and INFO keeps the original
  picker after retargeting. Native pointers expire with the callback and the character can already be gone.
  [Script dispatch](rewrite-scripts.md) reads this scope for direct conditions and queued
  fragments. See its limits for deferred work, private screens and payments.

## R1 when a guest talks and the host watches

**The manager must keep running.** In `35282` the call to show the movie (`52853`, VA `0x1405efa4f`) returns
to a store of 1 to `menuOpen` (+0xB1 at `0x1405efa54`), even when intercepted. Clearing that flag would skip the
actor's per-frame dialogue update in `35289` (`0x1405f07b1` through the virtual call at `0x1405f07d2`).

**Turning and looking are separate.** The `40496` call at `0x1405efb74` seeds the turn and clears the done byte
at `0x14074a113`. The player's update (`40447`, `0x140745a06`) interpolates while it is clear, calling SetHeading
and SetLooking at `0x140745aeb` and `0x140745af6` for a standing player. Skipping the turn still leaves a second
restriction once the byte is set.

- `40498` (`float(PlayerCharacter*)`) checks +0xB1 and that byte at `0x14074a36d` and `0x14074a37a`. With a
  resolved speaker it computes bearing minus camera yaw at `0x14074a40b`. Its unrestricted result is `FLT_MAX`.
- `42338` calls it on the player at `0x1407add50`. The compare and jump at `0x1407add55` and `0x1407add5c`
  bypass the filter for that result. Otherwise turning farther away can scale horizontal input (+0x2C) at
  `0x1407ade0e` or zero it at `0x1407addd6`. The same filter occurs in `42372` (call at `0x1407b06b9`).
- The adapter returns that sentinel only for a matching host-managed speaker during play while its conversation
  has no local display. A guest mirror has no host target. Joining restores the native query and leaving releases
  it. This changes no manager flag, control map or camera state.

**Distance.** Neither player's distance enters the end test in `37541`. At `0x14068d39a`–`0x14068d406` it ends
on missing speaker process, process byte +0x137, manager shutdown (+0xB3), or a negative timer without +0xB5.
`39301` reads the speaker process's middle-high data (+0x10, float +0x340). `39302` adds a delta there. Calls
include startup (`0x14067328d`), a response (`0x14068cdec`) and a frame-time term (`0x14068d2e8`).
`39637` does compute distance to the **host player** at `0x140704d84`. Its pending-start path compares
**last** speaker (+0x6C) and skips the range comparison at `0x140704de4` when +0xB1 is set (`0x140704dce`).
It does not end the live conversation on that distance. This cannot rule out unloading the speaker, changing
its package or another cause of shutdown. The earlier 400–4000 unit measurements had the host movie open.
Talk reach is local to the asker's activation. The host validates identities and availability without rechecking reach.

| Path | What a hidden manager permits or changes in the code read |
| --- | --- |
| Movement, casting and activation | No movie takes the host's controls. The cast interrupt in `37200` at `0x140673312` requires the force branch at `0x140673307`. The activate button (`42420`, `0x1407b2835`) reaches `40548`, then ActivateRef at `0x14075168d`, without a direct manager check. Other NPC conversations still follow R2. |
| Wait | `52490` asks `40443` at `0x14097540a` and requests the menu at `0x14097542a`. Neither that permission check nor `40415` tests the manager directly. Normal restrictions such as nearby enemies still apply. |
| Fast travel and doors | Map permission (`53095` → `40444`, `0x14099b808`) and queueing (`53102`, `0x14099c5fd`) have no direct speaker gate. Actual host travel **can end the party's conversation**. `40438` sends PositionPlayerEvent phase 0 at `0x1407435f5`. The manager's sink `35273` calls EndDialogue at `0x1405ee8fb` unless already shutting down. A guest's local event alone cannot call the host sink. |
| Saving | `35727` asks `82077` at `0x140622917`. The check at `0x1411697af` requires every stacked menu to allow saving. A hidden movie adds no stack entry. Global 114 (`35639` → `35299`, `0x14061bf26`) writes last INFO and last speaker (+0x78, +0x6C). This gives no guarantee of resuming a live conversation. Other native and co-op save gates still apply. |
| Other greetings and combat | +0xB1 suppresses the greeting path in `37367` at `0x14067df25`. Dialogue procedure `28352` calls `40527` at `0x140462285`. Its +0xB1 gate at `0x14074c3ce` has a flag and alarm-package exception. `40747` at `0x14075fb38` also skips a player timer (+0xA24, gated by +0xBEA bit 0x20) that inspects combat actors. The gameplay effect of that timer is unverified. |

These are local code paths. Other input contexts, scripts, co-op restrictions and indirect checks still need live verification.

## Local presentation

- Each game follows the latest step independently. The forced request retires trade quotes in host inbox order.
  The `35272` sink observes menu events. The adapter copies interactive menu names, releases its lock, checks
  open state through `82074` and requests local closure through `13631`. A later trade opened by the answer
  suspends only its own screen. A stalled display warns locally and keeps checking while the step is live.
- `51509` and `51508` submit the displayed turn. `52857` waits for the shared rows. A refill arms the movie
  through `52858`. A hidden continuation also needs its skip key armed. Never populate a goodbye just to join it.
- A mirror suppresses its own fragment, voice and subtitle. Once opened, it also skips `35287` (`MenuTopicManager::BuildList`, which clears `dialogueList` at `0x1405f0543` before rebuilding local choices or `35276`) whenever `Advance` (`35285`, `0x1405f0069`/`0x1405f01bd`), `SkipLine` (`35290`, `0x1405f0976`) or `35297` (`0x1405f1227`) fires after start, so relayed speech cannot overwrite the host's mirrored options. Only current recipients get live `37542` and `52626`
  events. Force display applies to the conversation subtitle. Voice needs a matching copy, AI process and 3D.
  The process check also protects `37541` after deletion. Copy upkeep already runs `37752`, the sound callback
  and the high-process lip graph. No late voice replay or independent scene casting is added.

### A trainer's menu needs the dialogue menu under it

The training menu's constructor (52659) registers it for menu open and close events. Its handler (52663) queues
the menu's own hide when the Dialogue Menu closes. The shop's menu has no such handler. Suspending a conversation
hides the dialogue menu, so a lesson closed itself about a second after it opened, before the player could buy
(dialogue-picker-gets-speech-experience). `DecideMenu` now answers `Hold` while the training menu is open over this
conversation's menu: nothing is hidden or drawn. The list that came meanwhile is drawn when the lesson closes.
A forced greeting and the conversation's end still close both. Accept reaches `Train` (52667) through 52662.

## Handoff to scripts, conditions and payments

These are integration points from the existing [VM notes](papyrus-guest-scripts.md), [line and menu notes](dialogue.md)
and [rewrite design, §§6–7](../../design/rewrite.md). Confirm the VM call sites on 1.7.104 before installing hooks.

1. **R5/R8, capture the result first.** Reuse the existing `25616` interception. In the host's topic event
   enqueue path (`53997`), read `ActiveLine()` synchronously. For dispatch, copy the value `line`, stage and the
   originating world into the queued invocation. Use the original picker for both stages even if the NPC turns
   to someone else. Never retain the pointers or assume the character still resolves. Carry the cause from the
   query to the stack, through native dispatch (`104651`), children, waits and delayed work. Retire it with the
   invocation or world. An unrelated event on the same script object must inherit nothing.
2. **Route personal work to the picker.** Resolve PlayerRef and `Game.GetPlayer` in that cause. Execute world
   results once on the host. Send a personal open only to the picker's game with the actor life, resolve its
   local representative there, and suppress the corresponding host open for a guest. Cover barter (`50955`),
   follower inventory (`54728` → `51140`, force open for the remote non-teammate) and training (`55582` →
   `52942`). The local dialogue screen already suspends and resumes. Classify a gift's recipient separately
   from who pays. A missing guest must never silently redirect its personal work to the host.
3. **R3, judge the candidate.** During `Conversations::Judge`, `judging` is true, stage is −1 and INFO is
   unknown. `25544` → `25615` receives the NPC and the candidate's actor. Target conditions reach that actor,
   so a guest's race, items, Speech and perks are only as accurate as its native copy. A PlayerRef run-on or
   parameter, an implicit `GetPC*` read, intimidate (`37500`) and bribe (`37498/37499`) can still consult the
   host. Resolve character reads against the candidate's published facts while preserving the speaker, shared
   quest state and shared said/reset history (`40692/40694`). Do not swap the global player. The current fake
   supplies passing lines directly. It proves merging and picker eligibility only.
4. **Ask once, debit at removal.** For story gold publish the host's
   `HostInventory::QuantityFor(candidate, kGold, {Operation::WorldScript})` to the condition reader. Leave
   `QuantityContext::object` empty. Include dead members. A bribe's price still uses the candidate's stats.
   Capture the evaluated request before a queued removal (`56218`). At the actual debit, replace the vanilla
   player deduction with one ordered host `Charge(picker, kGold, amount, context)` per removal. Use
   `Operation::Fine` for fines. Neither a list build nor a vote spends anything. Let `Split` handle rounding
   and shortfalls without another affordability check. Training and barter purchases use `Operation::Menu`,
   personal scripts use `Operation::Personal`. Keep non-gold items personal except the active quest filters
   and specific transfers described by `QuantitySource`.
5. **Invalidate the offer before accepting a click.** Publish immutable facts from the game loop. Never enter
   Game or wait on the loop from a VM callback. Today `Conversations::Read` rejudges only on a native build or
   a changed candidate roster. Add changes to relevant facts (bag via `HostInventory::RosterVersion()`, skills,
   perks and story) to that decision. `HostDialogue::Act` already refreshes before a pick. A changed offer
   must advance the list and reject the old vote without rerolling INFO every frame.

Exercise the actual readers with different guest and host Speech, perks and inventory, both target and PlayerRef
conditions, and a guest-only line. Test a guest opening and returning from barter and training, an end fragment
after retargeting, two interleaved stacks, a delayed removal and a stale click after gold changes. For a price
of 11 and purses 1, 5, 5, expect eligibility at 11 and one debit of 1, 4, 4. If the script asks for more than
the party holds, it takes what remains. A later training purchase spends only the trainee's gold.

## Live checks still needed

Start `dialogue-witness` on two fresh Riverwood games. It uses ENet and direct activation, samples
`dialogue.viewer.look_limited`, turns the host by mouse, walks out of range, waits 600 frames and checks
that joining and leaving preserve the guest's step. Also check ordinary crosshair Talk. With a guest talking,
have the host fight an unrelated enemy while the speaker stays peaceful, open a chest, try waiting, save and
check another NPC's greeting. Take a loading door and try map travel separately. Check for a clean end on both
games and that the next conversation works. Check the saved game separately.

Use the harness `dialogue` command for the manager, movie and shared step, and `dialogue_trace` for transitions.
Check `dialogue-npc-starts` with the host journal open, merchant interruption, an end fragment after the picker
leaves, an Invisible Continue skip, a guest-only choice, a deleted speaker and rapid rejoining during a goodbye.
Check first-frame and distant speech with an unbound or unloading copy. A game missing the speaker cannot open its
native menu until resolution succeeds. Verify custom menus produce open events and check for a delayed close
crossing a new show. Scene effects and script-controlled cutscenes require the script and animation paths.
