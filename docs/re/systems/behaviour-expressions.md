# Behaviour expressions (hkbEvaluateExpressionModifier)

Read in IDA on 1.7.104 (travel-graph-crash, 2026-11-28) for the guest crash of 2026-11-22
(`crash-2026-11-22-03-04-37.log`, gone since): a null read at `+0x18` in 60025, from 59686, 59311 and 58329, under
our graph hooks (63587 from 63358). Names below are ours, in the IDA database.

## The path

```
BSAnimationGraphManager::Update (63358), under the manager's graph lock (+0xA0)
  -> BShkbAnimationGraph update (63587, our HookUpdate)
    -> hkbBehaviorGraph update (58329, our HookBehaviourUpdate)
      -> SingleModifierUpdate (59311): enabled (+0x48)? ActivateModifierOnce (59312), then update (vfunc +0x28)
        -> hkbEvaluateExpressionModifier::Update (59686)
             expressions (+0x50) non-empty?  no check of +0x58
             for each expression: hkbCompiledExpressionSet::Evaluate(+0x58, ...) (60025)
               first read: set+0x18 (its op count), at 60025+0x17   <- a null set faults here, address 0x18
```

60025's other `+0x18` read is the Havok memory router's (`TlsGetValue(hkMemoryRouter::tlsSlot)`), but it reads
`[router+0x10]` first, so a null router would fault at `0x10`. So a fault at `0x18` is the compiled set's read (read
in IDA; which instruction faulted on 2026-11-22 is inferred, its log is gone).

Our hook at 63587 reaches the real update in three ways (`GraphStreamHooks.cpp`): passed through, as a recording
owner (`interpAllowed` cleared first), or from a copy's stream replay (`streams.Replay`, which runs the copy's graph
with its owner's steps). The surviving stack summary does not say which.

## Where the compiled set comes from

| Function | ID | What it does with +0x58 |
|---|---|---|
| Precompute (vfunc +0x58) | 59688 | null -> builds an `hkbCompiledExpressionSet`, compiles each expression (60024) |
| PrecomputeNodes | 60113 | walks the graph's template nodes (from +0x80), calls precompute on those whose class passes a lookup |
| CloneNode (vfunc +0x60) | 59690 | from GetOrCreateNodeClone (58360): copy ctor 59684 |
| copy ctor | 59684 | new expression array, but **shares** the template's set (AddReference) |
| Activate (vfunc +0x20) | 59687 | clears the expressions' flags; builds nothing |
| Release (from dtor 59030) | 58977 | releases and nulls +0x58, then +0x50 |

Read in IDA: a clone gets the template's set as it is when the clone is made (59684). PrecomputeNodes has no caller.
Skyrim compiles in the job that loads a behaviour file instead (read in the disassembly, 2026-12-30): 63946 walks the
loaded graph's nodes (65232) with a `CompileExpressionFunctor`, whose 63920 calls +0x58 on each expression modifier.
Nothing compiles a clone later.

Measured on the duo (2026-11-28, harness `graph_expressions`): `0_Master.hkb` has one expression modifier,
`BodyMorphWeightExpressionModifier` (2 expressions), enabled in the third-person graph of both players, a host
player's copy, Lydia's copy and a Riverwood NPC's copy (disabled there and in the first-person graphs). Every clone
and template held a compiled set, before and after a party travel.

## The host's crash of 2026-12-30, and the guard

`kill-moves-every` (run `20261230-183252`): the same fault, with its log. The modifier was `StopCombat_EEM` of a bear
placed 45 ms before (`FF000940`), in the first update of its graph, on a job thread. The dead bear before it had lost its
graphs 277 ms earlier. A graph on its first update has released nothing, so its clone never had a set: way 1 below. How
the clone came to be made from a template without one is not shown; nor is a part of ours in it.

`ExpressionUpdate` (`Code/hooks/Intercepts/Graphs.cpp`) calls the modifier's own precompute when its set is missing, before
59686 reads it, and logs a warning with its name. The clone then has its own set.

Measured with a build that empties every modifier's set once: without the guard both games crashed while loading, at the
same instruction (`60025+0x17`); with it 61 modifiers were compiled and `client-melee-kill-credit` passed.

## Two ways to a null set (inferred)

1. A clone made before its template was precomputed: shares null, faults when enabled and updated.
2. An update while the node is released (58977 nulls +0x58 before +0x50), by a releaser outside the manager's graph
   lock: it passes 59686's +0x50 check and reads +0x58 null.

The readout `graph_expressions` (harness, `{"cmd": "graph_expressions", "actor": id}`) lists an actor's expression
modifier clones, each behaviour once per graph, with whether the clone and its template hold a compiled set;
`uncompiled` counts clones with expressions and no set, enabled or not. An actor with no graph manager is an error,
not an empty list.

The duo's heap quarantine does not hold these: the clone (59690) and the set (59688) are allocated from the Havok
memory router's heap (TLS router +0x58), not the engine heap the quarantine wraps (read in IDA).

For the next crash: the modifier is `rbp` in the unwound 59686 frame (its name at +0x38); 60025's live
`rbx`/`r13` are not reliable for it.
