# 2026-12-29: host frozen in the walk down an actor's nested state machines (open)

**Symptom.** The host stopped for good in `kill-moves-every`, on the wolf's second row (run `20261229-124659`, seen
once). The main thread waited for its job threads (`0x6568F8`) and one of them, 444, never came back. No other of the
1170 stall reports kept from the suite has these frames.

**Where.** Read from the stack and the disassembly of 1.7.104.

```text
Character::UpdateAI 37347 -> 39637 -> 39578 -> 39667 -> DrawWeaponMagicHands 37279
  PerformAction 38949 -> NotifyAnimationGraph 32901 -> SendEvent 63591
    59386 -> 59382 -> StartTransition 59383 -> SetActiveState 59390+0x182
```

UpdateAI's work is an owner's, so this was one of the host's own actors, not a copy. Which one is not logged. Our
frames only pass the calls on.

59390 leaves the old state, then walks down the machines nested in it and leaves each (`0xAF7F86` to `0xAF7FEF`):

- 59401 gives the machine nested in the current state, from a table of the behaviour's own data (graph `+0xB0`);
- GetNodeClone 58359 gives this graph's clone of it (map at graph `+0xE0`), or the template when it has none;
- the walk ends at a machine that is not active (`+0x88`) or has nothing nested.

Leaving a machine clears its entered bit but not `+0x88`, so the walk never ends if the chain comes back to a machine it
has left.

**Not shown.** That the chain was a ring is inferred from the one sample, which lay inside this loop. The table is a
tree, so the map would be what is wrong, such as an entry for a freed clone whose memory another machine now uses.

**Next time.** The watchdog now logs each thread's registers. In 59390 `rsi` is the machine that changes state, `rdi`
the one the walk has reached, `r12` the graph and `r15` its context.
