# 2026-12-23: host crash in the list of idles that wait to replay (Skyrim's own race, guarded)

**Symptom.** The host died in `wedding-walks-both-players` (run `20261223-023340`, once in two runs), at 20122+0x79 under
`RunOneActorAnimationUpdateJob` (41453). No code of ours is on the stack or performed the action.

**Verdict.** Two of Skyrim's frame jobs use one actor's list at once. The clip file job adds to it under the actor's
`animationLock` (middle process `+0x1E8`). The animation job walks it with no lock.

## Mechanism

Read from the disassembly of 1.7.104.

```text
writer: Job_Animation_files (39061)
  63980 -> 63997, holding each finished load's lock: 39625 gave the actor's animationLock
    RunActionAnimationLoadedCallback::Run 39762    the action whose clip files had to load
      41557 -> PerformAction 38949 -> 39004
        an idle with a replay delay: new {idle, seconds}, the list at [ref+0x68] grows by one,
        and only THEN the pointer is stored in the new slot

reader: Job_Actor_animation (39054)
  41453 -> 20122, just before the graph update (20123)
    takes the frame's time off every entry's seconds and frees the finished ones
```

The frame's job table (RVA `0x20B4D00`) starts "Animation files" before "Actor animation". The syncs between them
are named for the player's animation, and both jobs were
[measured side by side](../systems/animation-file-loads.md#a-request-under-a-graphs-lock-2026-11-22). A walk between
the grown count and the stored pointer reads whatever the slot held.

The log agrees. The actor was `585FC`, one of the host's own wedding guests: its graph alone missed the last frame's
update. The last PerformAction, StartPair and clip file job ran on another worker, 440, at the moment of the crash.
That 39762 was on that worker's stack is inferred.

Measured with a temporary counter in the guard: in three rounds of the scenario another thread held the actor's
`animationLock` as 20122 started four times, for `585FC`, `19DD5`, `19DD6` and `1A69A`, all wedding guests. No list
grew in those four meetings, so the meeting is common and the bad read rare.

A crowd makes it likelier: only an action whose files were not loaded runs on that job, and only an idle with a
replay delay enters the list.

## The guard

`UpdateReplayDelays` (`Code/adapters/World/FrameGuards.cpp`) hooks 20122 and takes the same `animationLock` around the
walk. The walk takes no other lock than the allocator's, so no new lock order arises.

## Why our log lacked the crash

The handler only took access violations. The bad pointer was in `rbp`. The processor raises a stack fault for an
address through `rbp` or `rsp` that no pointer can have, and Wine reports that as `EXCEPTION_STACK_OVERFLOW` with no
parameters (`segv_handler`, `TRAP_x86_STKFLT`, `dlls/ntdll/unix/signal_x86_64.c`). So the first exception passed
unlogged, and CrashLogger's own fault was the first we wrote. The handler now takes both, and logs the registers.
It also tells what the slot held: a value that is no address, not null.
