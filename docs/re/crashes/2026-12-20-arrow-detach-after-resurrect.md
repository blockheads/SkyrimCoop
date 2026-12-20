# 2026-12-20: host crash in ArrowDetachHandler after a console resurrect (not attributed, parked)

**Symptom.** The host crashed at 15:01:43 during a death-host-npc probe in session (the bandit's facing run). It
happened in the staging of the second revived fight. Evidence is in suite-two's worktree,
`build/suite-two-tmp/crash-1501/`: the SKSE crash log `crash-2026-12-20-15-01-43.log` and both plugin logs, with the
heap quarantine's history.

```text
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at SkyrimSE.exe+072068A   cmp byte ptr [rcx+0x1A], 0x29
RCX 0xDBDBDBDBDBDBDBDB  (the heap quarantine's poison: freed memory)
RBX (ArrowDetachHandler*)   RDI (Character*) "Bandit" [0xFF00083C]
[ 0] 39806+0x2A  AIProcess::GetCurrentWeapon          ([rcx+0x1A] is the weapon's form type, 0x29 WEAP)
[ 1] 42858+0x20  ArrowDetachHandler::Handle
[ 2] 38447+0xC9  AnimEventHandlers__Dispatch
[ 3] 37997+0x78  BSTEventSink<BSAnimationGraphEvent>::Handle
[ 4] 38951+0x5A  ActorMediator::Handle
[ 5] 20036+0x188 BSTEventSource<BSAnimationGraphEvent>::SendEvent
[ 6] 63588+0x81  BShkbAnimationGraph (queued event delivery)
[ 7] 63358+0x214 BSAnimationGraphManager::Update
[ 8] SkyrimCoop.dll+0x2361D0  Mounts.cpp:142 ManagerUpdate::Hook (detour on 63358: calls Real only)
[ 9] 32899+0x58  IAnimationGraphManagerHolder::UpdateAnimationGraphManager
[10] 20123+0x9B  TESObjectREFR (animation update)
[11] 41453+0x79  RunOneActorAnimationUpdateJob
```

The heap quarantine named it: "RCX = 0xdbdbdbdbdbdbdbdb was read from FREED memory: the pointer it came from is a use
after free".

## Staging steps (the probe, `fights.fighter` per fight)

The probe spawned a fresh bandit for each fight, and the form id FF00083C was reused: the history shows two
Character objects with it, 0x875A3360 (earlier) and 0x8CA23BB0. For the second one, in order:

1. 15:01:38: `removeallitems`, then `equipitem 12EB7 1` (the sword). The same frame, the host's graph recorder logged
   "FF00083C's sync point waits for 5 raised events: AnimObjectUnequip, IdleOffsetStop, InterruptCast, arrowDetach,
   tailCombatIdle". So an arrowDetach was in his graph's event queue.
2. Killed (QueueKill and KillImpl 37896, about 4.7 s before the crash).
3. `resurrect`: Resurrect and ResetInventory ran 0 ms before the crash (the hook counters' "last 0").
4. The next animation update delivers the queued arrowDetach. ArrowDetachHandler asks AIProcess::GetCurrentWeapon,
   which reads a weapon pointer the inventory reset had freed.

## Whose

From the logs alone: our graph stream did not deliver or replay that arrowDetach on the host's own bandit.

- The only line of ours that names it is the recorder (GraphPlayback.cpp, `ActorAnimation::Step`). It only reads the
  owner's event queue, to put off a sync point while raised events wait.
- Replay runs on copies (`s_replaying`), and the host's bandit is no copy.
- `GraphSendEvent` (63591) ran at the same moment. It passes the engine's own sends through or drops one, and never
  sends one.
- `Operation` (23329) is the console's script op, the resurrect itself.
- Our only stack frame, ManagerUpdate on 63358, calls the original update and nothing else.

Not read: whether a game without our plugin crashes the same way, with removeallitems and an equip while an
arrowDetach waits, then a kill and a resurrect within about 5 s. That is the deciding test. It only shows when a
staging resurrects an actor whose graph still holds an arrowDetach (a bandit spawned with a bow). Parked:
nothing is changed for it.
