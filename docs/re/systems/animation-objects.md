# Animation objects: props an idle holds (2026-11-16)

A prop an NPC holds in a furniture idle (Alvor's forge hammer, Hilde's tanning dagger, Embry's lean) is an
animation object (ANIO, `TESObjectANIO`, form type 0x53), not an equipped item. All read in IDA, 1.7.104, unless
marked measured.

## The engine path

```
idle's first clip starts (a clip generator's triggers in the behaviour, e.g. IdleBlacksmithForgeEnter)
  -> graph event AnimObjLoad, payload = the ANIO's editor id
       AnimationObjectLoadHandler::Handle (42888): TESForm::LookupByEditorID, formType 0x53
       -> AnimationObjects::Load (43571): adds entry {ref handle, ANIO, visible=false} unless that pair
          is there, queues the model (QueuedAnimationObject)
  -> graph event AnimObjDraw, same payload
       AnimationObjectDrawHandler::Handle (42889)
       -> AnimationObjects::Draw (43572): finds the pair Load made; model attached: clears its
          NiAVObject hidden bit (+0xF4 bit 0); still loading: sets visible (+0x20); no entry: nothing
idle ends: the ANIO's unloadEventName (+0x60) as a graph event
  -> TESObjectREFR::ProcessEvent (20102, its last case) -> AnimationObjects::OnUnloadEvent (43577): detach, remove
the reference's 3D goes (TESObjectREFR::Release3DRelatedData, 19302)
  -> AnimationObjects::RemoveAllFor (43573): every entry of that handle removed, no detach
```

- `AnimationObjects` (singleton 400328): `+0x08` an inline array of 0x28-byte entries (data `+0x08`, capacity
  `+0x10`, size `+0x18`), `+0x20` a 0/1 spin flag both Load and Draw take. Entry: handle `+0x00`, ANIO `+0x08`,
  attached model `+0x10`, queued load `+0x18`, visible `+0x20` (`engine/AnimationObjects.cpp`). CommonLibSSE-NG
  calls the array `BSTArray<BSTSmartPointer<AnimationObject>>`; Load's stride (`40 * i`) says inline entries.
- **Drawn** is not entry `+0x20` alone: Draw on an attached model clears the model's kHidden and leaves `+0x20` false.
  Save (43579) writes `visible || (attached && !(attached->flags & 1))`, and `AnimationObjects::IsDrawn` matches it.
- **Saves:** global data 0x3EA. `AnimationObjects::Save` (43579) writes ref, ANIO and drawn (above) per entry;
  `AnimationObjects::LoadGame` (43580) calls Load, then Draw if visible. A loaded game shows its props without
  replaying any trigger.
- **When the triggers fire** (measured, duo trace 2026-11-16, Riverwood): the tanning idle fires AnimObjLoad/Draw
  again at each `00NextClip`, so a copy without the dagger has it within one loop. Alvor's forge idle and Embry's
  lean fire them only as the idle starts. Corrected 2026-12-18: at the forge only the hammer's draw comes with the
  state. The iron's draw is a trigger of `BlacksmithForgePull` at 2.0 s (`mt_behavior.hkx`; host, duo: 2.0 s after the
  hammer). A copy that skips that clip for want of its file draws the iron at once ([file loads](animation-file-loads.md)).

## Why copies lacked them

A copy's graph replays its owner's stream from a sync point (`docs/design/graph-input-stream.md`). The triggers are the
graph's own output, so a copy already on the stream as its owner enters an idle gets them (measured: Alvor's tanning
idle, both games `[468903, drawn]`). A copy that starts later, such as after its 3D loads again (the party left and came
back, RemoveAllFor emptied it) or for a guest arriving, loads its owner's graph mid-idle through Havok's restore. No trigger
runs, so the copy has no prop. Measured on the duo: host Alvor `[[830991, loaded], [830992, drawn]]` at his forge,
his copy `[]`, for as long as he stays (`copy_holds_furniture_prop`).

## The fix

Props now come with the sync point, the way a save's load restores them. The owner's point carries
`AnimationObjects::Of(holder)` (`Payloads::GraphSyncPoint::AnimObjects`). Once the copy's replayer loads the point, it
calls `IGraphTarget::HoldAnimObjects`, which runs `AnimationObjects::Hold`: Load (43571), then Draw (43572) if drawn,
as 43580 does. Load ignores a pair that's already there. After that, the copy's stream runs the owner's later triggers
and unload events itself.

Readout: snapshot `state.anim_objects` (ANIO, drawn), compared owner against copy. The MCP's `expect(check="props")`
checks every copy against its owner.

### A point taken as the idle starts (2026-12-18)

**Read** (IDA, 1.7.104). An event sent between two graph updates (63591) enters its states at once. Their enter events
(59365) go into the character's queue (`hkbCharacter` +0x80) and wait there:

```
63358, one manager update
  -> 63587 for each graph: 58329 (the behaviour's update), then 63583 drains the queue
       (up to 5 passes; what is left is cleared; after LoadState it is only cleared)
  -> 63588 hands the drained events on: AnimObjLoad and AnimObjDraw reach 42888 and 42889
  -> 63589 generates the pose
```

So the queue is empty after an update, but not always before the next one. The owner's point is taken just before 58329.
If the idle was entered since the last update, the point has no prop yet, and the copy's restore empties its own queue,
so the copy never gets one.

**Measured** (duo, riders-hit-through-each-other, 2026-12-17): a hunter's point had 4 events waiting, with
`IdlePickaxe_Floor` at time 0. The owner held 203139 (`AnimObjectPickAxeWall`), the copy nothing. 14 of that run's 651
points had events waiting.

**So** an owner's point waits for an empty queue (`CanTakePoint`), which is the next update unless another event came in
between. The log names the events it waits for.

**Measured with the wait** (duo, the same scenario, 2026-12-18): a cheering NPC's point waited for `IdleOffsetStop`,
`AnimObjLoad`, `AnimObjDraw` and `HeadTrackingOff`, and was taken 17 ms later with `AnimObjectCheerSlow` running. The
owner and its copy both ended with prop 619124, drawn. The hunter's pickaxe itself did not come up again in those runs.

### Replacing a prop on graph restore

Rechecked 43577 at `0x1407d88f0` in IDA on Steam 1.7.104, 2026-12-12. The first argument is
the singleton, the second points at the holder handle and the third at a pooled event name.
It compares the name pointer with ANIO +0x60 at `0x1407d89c3`. Every matching entry for the
handle is removed. Attached models go through QueueNodeDetach before their references are
released. 43573 alone omits that detach. The control toggle at the end checks for the player
handle. Playback only invokes this operation on a copy.

A copy may have missed an unload while its graph was unavailable. After a successful restore,
drop stale entries, then apply all desired props through 43571/43572. An unload can have dropped
a wanted prop with the same event name. See `GraphJob::Apply` and the cup and hammer case in
`graph_playback_flows.cpp`. This is checked against the engine code and an in-process game.
A live interrupted idle remains a separate check.
