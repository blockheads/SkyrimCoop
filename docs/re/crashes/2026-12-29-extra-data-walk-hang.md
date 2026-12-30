# 2026-12-29: host frozen saving a reference's extra data (open)

**Symptom.** The host stopped in the save of `coop-baseline`, 29 seconds after joining (run
`20261229-180247-guest-theft-warned-suite`, seen once). The party's own save 28 seconds earlier took 330 ms.

**Where.** Read from the stack and the disassembly of 1.7.104.

```text
BGSSaveLoadManager::Save_Impl 35727 -> 35599 -> TESObjectREFR::SaveGame 19528
  ExtraDataList::SaveGame 12094+0xC0
```

12094 takes each entry in turn (`r15`), writes it by its type and goes on to `[r15+8]` until there is none
(`0x174AA0` to `0x175432`). No other thread was at work or waited for a lock the main thread held.

Ten seconds after the stack was taken the main thread still held a list lock taken in 12094 (`0x284FA798`, read).
None of the other 12256 plugin logs kept from the suite has a stall here.

**Not shown.** That the list was a ring is inferred: the sample lay at the head of this loop and the lock was still held.
Which reference it was is not known. Our `ExtraDataList::Add` links only an entry it has just made, so it cannot close a
ring alone. A freed entry given out again is unlikely: the test games hold freed blocks back. An entry linked a second
time while still in the list would close one.

**Next time.** The watchdog now logs the main thread's registers too. In 12094 `r15` is the entry and `rsi` the save
buffer. The reference is at the held lock's address minus `0x88`. The walk of
[nested state machines](2026-12-29-nested-machine-walk-hang.md) froze the same day, also in a walk that may have been a
ring. No link between the two is shown.
