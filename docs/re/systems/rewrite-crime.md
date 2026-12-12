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
