# Crime on the host, Steam 1.7.104

Read in IDA on 2026-12-12. See [the journal](../journal/1.7.104/rewrite-crime.tsv) and [crime](crime.md).
The following addresses are virtual addresses at image base 0x140000000.

- A guest's winning pickup reaches the host before it removes the dropped or placed reference.
  40533 (0x14074C560) reads owner at 0x14074C705 and tests permission at 0x14074C71D. The high owner lookup
  41382 (0x1407844B0) writes the result handle through argument two, returning its address. 40533 selects the
  reference or its owner actor at 0x14074C7CE and calls 37422 at 0x14074C803. The host keeps that item's owner
  even when a created item names the keeper in another cell. A holder's own 16059 receipt supplies its moved count.
- The alarm still names the real player in the crime record. During it, 39515 looks up the actual doer. 39557
  records the witness's own detection before 39631 (0x140703CA0) can test it again. The latter can report a
  guard search at 0x140703D19 and otherwise reads the criminal at 0x140703D5E. An unseen witness takes the
  42507 and clear path (0x140704201). A seen witness retains a positive 37764 result for that player, even
  after the doer's copy has gone. No engine call holds the findings mutex.
- 21435 (0x140331740) writes a double through argument four. 0x140331800 is the simple item case.
  During host dialogue line judgment, a gold condition on the player or candidate gets the combined spendable
  count. A script or a private menu count has no such context.
- Faction.PlayerPayCrimeGold (55805) reads g_thePlayer at 0x140a34b30 and dispatches
  vtable +0x5d8 at 0x140a34b43 (40659). The other caller is the console handler (22625).
  A guest chooses the fine topic 267DB in the shared arrest dialogue. Its script runs on
  the host, where the party bill is split. A guest-only call cannot settle that bill.
  In Skyrim - Misc.bsa the fragment for arrest INFO 267E0 passes true, true
  (confiscation and travel). After recognition topic 2A37F, INFO 3ADAE passes true, false
  (confiscation in place). Both display the same fine topic. A guard staged after the
  alarm has no confrontation package (40076). The fixture starts its greeting through
  37200 and the guest selects the replies. During assault the guard meets the host
  away from the fight so the stranger can keep attacking the guest until payment.
- TESObjectREFR::SetOwner (20198) records change 0x40 at 0x14030076b even for the
  existing owner. Restoring an untouched chest after assault therefore introduced a
  host-only difference. Cleanup compares ownership before writing.
- 40659 (0x14075A660) reads the price again at 0x14075A77D and calls 37511(player, null, price) at
  0x14075A78B. Capture that bill once for the host inventory split. 0x14075A808 calls 16120 on the stolen
  container if requested. The third argument to 40659 queues travel at 0x14075A848, it does not impose a sentence.
- 40655 (0x140759E50) can defer the operation during a paired animation. It computes the sentence at
  0x14075A0CA, stores the days at player +0x730 and when taking inventory calls 0x14075F920. That function
  calls 16120 at 0x14075F968 before moving other belongings into a different chest and giving a lockpick.
  Skyrim handles the host's own lists. 16120 (0x14023B240) excludes ownerless and quest-object lists at
  0x14023B318–327, checks a warning's owner filter at 0x14023B35A and calls 16059 at 0x14023B482.
  Guests' matching stacks go into that same host destination through observed holder edits.
- The pending travel enters 40656 (0x14075A180) or 40661 (0x14075AA50). Cross references to 40661 include
  0x14074312A and 0x14075A5FB. The latter is in the sentence completion routine (0x14075A390), which reads
  bounty at 0x14075A464 and player skills at +0x9C0. The call at 0x14075A560 to 0x14078E5A0 takes **bounty**,
  not days, to select skills and clear progress (0x14078E622). Relay just this call to guests. The host
  runs the time loop at 0x14075A59F, restores its own inventory, then queues release. Arrival is observed
  by the existing travel path. No second travel instruction or extra time advance is issued by crime.

These are code reads. Native detours, arrival, evidence inventories, quest scripts, guard dialogue and the
interaction with UI jobs still require live verification.

## Permission, lock checks and change notifications

Steam 1.7.104, read 2026-12-12.

- At 0x14074C711–71D, 40533 calls 20210 with the taking character, faction checks enabled and
  requires-owner false. The guest tests this after finding an owner and sends one bit with the pickup.
  Only an accepted matching stack produces a grant. That grant is the deed, so a later failure to present the
  pickup on the guest cannot cancel the alarm. Host pickups keep their own 37422. The host values actual
  holder withdrawals marked Steal without testing the host player's faction membership again.
- 51981 (0x140950420) reads the target through 406271, checks for an owner twice and calls 41408 with
  the player at 0x140950476. It never checks 20210. It uses the player for perk entry 86 and jail status.
  On a catch it calls SetEscaping or TrespassAlarm. The only menu field it touches is reported at +0x121,
  written at 0x140950517 and returned at 0x14095052A or 0x140950530. An initially clear scratch menu is
  sufficient for one host roll. TryLock scopes 406271 to the resolved reference and restores it on return.
  41408 calls 37758 at 0x140786449. The latter goes through 39515 at 0x1406A232C, so the host keeps the
  player-specific witness exclusions while looking up knowledge of the picker. The roll still runs with
  the host's perks. A catch reaches the guest asynchronously and cannot undo an unlock already completed.
- The gold setter (0x140758E70), modifier (0x140759040) and clear (40653, 0x140759AA0) call the map
  insert-or-assign at 0x1407664B0. They each fetch the event dispatcher from 0x14076E8E0 and send through
  0x14076B6D0 at 0x140758F83, 0x140759172 and 0x140759B69. Its sink call is at 0x14076B803.
  The callback just signals a read between frames. 24505 and the expiry in 24504 (0x1403B4AF0) cover
  faction-only changes. 37422 covers the warning counter. Publishing retains changes during arrival.
- Copy upkeep still asks 41408 on the host to keep detection states fresh **before** an alarm. A request
  feeds a later pass. The result of the warming call cannot judge a deed. See the [Bannered Mare
  measurements](crime.md#measured-on-the-duo-2026-11-04). That same pass maintains attack-on-sight and
  trespass on the copies because 37578 clears the NPC flag at 0x140691B63. Idle passes skip bounty and faction reads.
- An evidence deposit [prepares an untouched chest](rewrite-commerce.md#when-a-chest-can-roll)
  with 16038 before using 16040 if the chest still lacks a change list. A reader
  defers the move. A refused deposit leaves the guest bag intact and logs the cumulative failure count.
  After a warning waits, recheck the owner's life and native handle before insertion. While a guest is
  connected, HostInventory::Reward debits the exact list by the observed insertion and sends NotifyAmount.
  After departure that same debit goes to the character's offline record. The character waits to rejoin
  until its last return completes. The host save gate covers both the pending callback and the transfer.
  No grant or reward history is involved.
- Before 40659 or 40655, record the lives of the faction's NPCs currently pursuing a player. Clearing
  combat on one player can change another NPC's target. Only after the fine or a confirmed sentence
  does Combat retire those grudges while Skyrim finishes stopping the controllers.

## Acceptance references

Numbers follow the original declarations in `dc4d621a2:Code/tests/games/crime_flows.cpp`.
[The source map](../../../scripts/rewrite_coverage.tsv) gives each active assertion and changed expectation.
The game fixtures supply Skyrim's observations, including alarm calls, detection levels, sentence costs and
the keeper found by 41382.

| Old cases | Current checks and scope |
| --- | --- |
| 1–3, 11, 13 | justice_flows and justice_tests cover reports, overwrite, empty join, enemy-only changes and lock decisions. Copy flags still need Skyrim. |
| 4–8 | Keeper, hidden guest and deferred assignment checks. R1 now freezes sight at the deed even after departure. |
| 9–10, 12 | Successful withdrawal, owner warning, reader delay, untouched chest and refusal. R2 takes all players' stolen lists. The host deposits directly without waiting for a guest copy. |
| 14 | Both guests see the forced greeting and rebuilt list. One submission leads to jail, service or escape. justice_save_flows checks skill loss on departure and a rewind. |
| 15–16 | A host drop and a guest pickup use different native references. The alarm selects the same owner in either cell. Production 41382 lookup still needs a live created-item check. |
| 17–19 | Caught victim, successful withdrawal from a different local form and original leveled owner. |

Start native verification with a guest taking an item seen and unseen by the same owner, a fine with
only the guest holding stolen goods, then a guest breaking a pick.

## Serving with a guest still on the way out

[Steam 1.7.104, read 2026-12-12](../journal/1.7.104/rewrite-justice.tsv). The skill call
at 0x14078E5A0 takes a pointer to the skill block pointer and an integer bounty. It scales the bounty
by the float at 0x1420A8DE0, rounds down, and for each loss calls 0x14078F360. The selector reads
only the 18 current XP values, starting at +0xC and spaced 12 bytes apart. It keeps the smallest
strictly positive value below FLT_MAX, keeping the earlier index on a tie. Index 18 ends the loop.
The only write at 0x14078E622 clears the selected float. No random roll, actor lookup, skill gain
event or message occurs inside these two functions.

The host can therefore ask the original function for the loss count using a local Skills block with
all 18 XP values positive. This respects the running game's scale even if the host has no progress
left. Apply those losses to each connected guest's last recorded XP for a save or departure before
its next report. The actual guest runs Skyrim's call on its own current skills once available and
signals a character read, so unreported practice can change the result. The host's own player takes
the existing native call once. Neither the scratch block nor any pointer to it survives the call.

## The first detection state

[Steam 1.7.104, read 2026-12-12](../journal/1.7.104/rewrite-justice.tsv). The unseen branch in 39631
(0x140703CA0) asks 37757 for the criminal at 0x1407041C7, then for a victim actor if present at
0x1407041DC. A missing state jumps past both 42507 and the clear of process +0x440. The caller at
0x140705053 does not consume a return value. For a player deed with no sight at 39557, keep the
witness pending until the actual doer's state exists or its life disappears. The check uses the
presence of that state only. Later visibility cannot prove sight at the deed (crime R1).
The coop check covers the doer. The victim-side wait of Skyrim's ordinary unseen path is outside
this substitution.
