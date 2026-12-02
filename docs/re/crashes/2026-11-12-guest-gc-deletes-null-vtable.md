# 2026-11-12: guest crash in the garbage collector's job, a null deleting destructor (not investigated)

**Symptom:** the guest crashed as `guest-rides-across-border` began, 3 s after `mounted-guest-leaves` ended, in a run of
29 scenarios' second round. `EXCEPTION_ACCESS_VIOLATION`, RIP 0, called from
`coop_GarbageCollector_DeleteNextForm` (36479 + 0x73) under `GarbageCollector::sub_36468` and `Job_Garbage` (39077), on a
job thread. Crash log `prefix-client/.../SKSE/crash-2026-11-12-12-22-16.log`.

**What the code does (read in IDA):** 36479 takes the last entry of the collector's array (`+0x20`, count `+0x30`), has
`TESDataHandler` forget it, and calls its deleting destructor (vtable slot 0, argument 1). RIP 0 means that slot was
null: an entry already destroyed, or one that was never a form. A temporary exterior cell `FF000A70` ("Wilderness",
flags `0x200A`) was on the stack at `RSP+130`; whether it is the entry is not known (its RTTI still read as a cell).

**What ran before:** in the same session `host-rides-horse` had failed with the guest's own player's skeleton 2100
units above its feet (bugs.md, "A rider after a spectated kill move": dev's plugin has that too), then
`guest-rides-host-horse` and `mounted-guest-leaves` passed. Our last calls before the crash: `HookLoad3D` 399 ms,
`HookUpdateSynchronizedClip` 6.8 s, `HookDriveToPose` 6.5 s.

**Not known:** which object the entry was; whether the graph input stream's changes of that day (mount pairs and deaths
on the stream) are involved. The same scenario passed 4 of 4 and 1 of 1 before it on those builds, and 4 of 4 again after. First time this stack is seen in this checkout's crash logs.

**Next:** `scripts/coop_test.py repro` with the heap history on (crash-debugging: tooling first), running
`spectator-watches-kill-move host-rides-horse guest-rides-host-horse mounted-guest-leaves guest-rides-across-border`.

**2026-11-27:** the same class as [the cell-attach crash](2026-11-27-guest-cell-attach-null-virtual.md), whose
investigation found `UnequipAll`'s walk reading a node its unequip freed under a copy's worn-set reset (fixed there).
Whether this crash was one of its victims is not known: no heap history was on for it.

**2026-11-28, read in IDA (`agent/idle-clips-crash`).** What the entry can be: the array at `+0x20` is filled only by
`GarbageCollector__DestroyForm_36460` (inside a job, outside a load; elsewhere it destroys at once), and its callers
are `Actor::ResetReference_37292` and `Character__RerollLeveledBase_37323` (a leveled actor's old base on a re-roll)
and `BGSCreatedObjectManager::DecrementRef` (a created potion or enchantment at count 0). RIP 0 at 36479+0x73 is
that form's vtable read from a freed block: the form was destroyed by someone else between the queue and the job. On
2026-11-12 the copy code gave a placed leveled copy the owner's base (`SetActorBaseFormId`), the double destroy that
[leveled-copy-base.md](../systems/leveled-copy-base.md) found and fixed (2026-11-23: a re-roll destroying a record the
copy took; 2026-11-27: a recorded temporary base destroyed by a second reference's load, measured on the duo as the
collector's job reading a freed base, crash `08-28-24`). Not related to the idle-clips crash of the same days: that
was our clip callback (not a form, not engine memory) freed under the animation file job.

**Closed 2026-11-28.** The five scenarios this note named are gone (merged into the mount scenarios by the tests
audit). Their successors (`guest-mounts-bought-horse` (now `party-buys-horse-host`), `guest-rides-spawned-horse`, `horse-passes-between-riders`,
`party-shares-a-horse`, `rejoined-guest-sees-rider`, `riders-hit-through-each-other`,
`riders-pass-through-each-other` (now `riders-hit-through-each-other`), `two-players-race-for-horse`) ran with the heap history and quarantine on: no crash
in either game. The double destroys that can put a freed form in this queue have fast tests: GameTests `[copy-level]`,
UnitTests `[base-change]`.
