# Behaviour expressions (hkbEvaluateExpressionModifier)

Read in IDA on 1.7.104 (travel-graph-crash, 2026-11-28) for the guest crash of 2026-11-22
(`crash-2026-11-22-03-04-37.log`, gone since): a null read at `+0x18` in 60025, from 59686, 59311 and 58329, under
our graph hooks (63587 from 63358). Names below are ours, in the IDA database.

## The path

```
BSAnimationGraphManager::Update (63358)
  -> BShkbAnimationGraph update (63587, our HookUpdate: passes through to the real one)
    -> hkbBehaviorGraph update (58329, our HookBehaviourUpdate: passes through)
      -> SingleModifierUpdate (59311): enabled (+0x48)? ActivateModifierOnce (59312), then update (vfunc +0x28)
        -> hkbEvaluateExpressionModifier::Update (59686)
             expressions (+0x50) non-empty?  no check of +0x58
             for each expression: hkbCompiledExpressionSet::Evaluate(+0x58, ...) (60025)
               first read: set+0x18 (its op count)   <- a null set faults here, +0x18
```

`+0x18` in 60025 has one other read: the Havok memory router's TLS block (`[TlsGetValue(hkMemoryRouter::tlsSlot)+0x18]`).
A thread with no router would also fault at `+0x18`, but 59686 reads the monitor stream's TLS block unchecked first
and would fault there (`+0x8`), so the crash points at a null compiled set (inferred: the log's faulting address is
gone).

## Where the compiled set comes from

| Function | ID | What it does with +0x58 |
|---|---|---|
| Precompute (vfunc +0x58) | 59688 | null -> builds an `hkbCompiledExpressionSet`, compiles each expression (60024) |
| PrecomputeNodes | 60113 | walks the graph's template nodes (from +0x80), calls each one's precompute |
| CloneNode (vfunc +0x60) | 59690 | from GetOrCreateNodeClone (58360): copy ctor 59684 |
| copy ctor | 59684 | new expression array, but **shares** the template's set (AddReference) |
| Activate (vfunc +0x20) | 59687 | clears the expressions' flags; builds nothing |
| Release (from dtor 59030) | 58977 | releases and nulls +0x58, then +0x50 |

So a clone has a compiled set only if its template had one when the clone was made; nothing compiles a clone's
later. PrecomputeNodes has no static caller in the image (no call, jump or pointer to it, measured with a byte
search of every code segment), and no other code calls a node's +0x58: when vanilla precomputes is not yet known.

## Two ways to a null set

1. A clone made before its template was precomputed: shares null for good, faults when first enabled and updated.
2. An update while the node is released (58977 nulls +0x58 before +0x50): a release racing an update on another
   thread passes 59686's +0x50 check and reads +0x58 null.

The readout `graph_expressions` (harness, `{"cmd": "graph_expressions", "actor": id}`) lists an actor's expression
modifier clones with whether the clone and its template hold a compiled set; `uncompiled` counts the clones that
would fault on their next update.

The duo heap quarantine does not cover this: Havok nodes come from Havok's own allocator (`hkMemoryRouter`), not the
engine heap the quarantine holds.
