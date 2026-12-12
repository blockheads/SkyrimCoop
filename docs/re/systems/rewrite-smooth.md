# Actor movement and first visibility on Steam 1.7.104

This change uses the prior engine reads linked below. It adds no detours or binary reads.

## First visibility

A registered copy waits on its own model. [QueuedReference completion](actor-ai-and-copies.md)
on the main thread (13022 and 13023) and the frame scan cover asynchronous attachment and synchronous
creation respectively. The root uses the [app-cull bit](death-disintegrate.md) at +0xF4. The adapter
remembers the bit only if it set it. It resolves the actor again and checks the live root before
clearing it. A root freed and reallocated at the same address between observations can escape the
identity check. We never dereference the saved address. Replacement of the world discards the old
registrations without touching the new world.

The first frame waits for a usable outfit, a controller landing, visible state and, if announced,
the graph job for this binding. The timestamp stops advancing at the first completed job. An ended
stream releases the pose wait. After 1 s of elapsed game-loop time the same model is shown even if
one prerequisite failed. The warning names the form and first outstanding condition. Later updates
can still repair it. A rebuild after a timeout starts a new hold for the replacement model.
This can flicker for up to another second. Check for it on the first live pass. A placed corpse can arrive in the save without a walking grant. The global
loading screen and the first draw before a placed actor is registered are separate concerns.

[38054 and 40335](actor-movement.md) distinguish a culled skeleton from a stopped graph.
The adapter acquires actor flags2 bit 29 for a held first pose only. Show and ordinary retirement
release our bit. [63587](animation-replay-recovery.md) has a near path when interpolation is
disallowed. The current GraphUpdate hook receives the job at 63587, and SkyrimGraph::StepGraph
already runs its recorded step with force false and interpAllowed false. Playback can therefore
continue without permanently raising the off-screen LOD. Culled bones can remain at their last
drawn pose. Check the first camera-visible frame, especially after a fast turn or a clip load.
The older Whiterun cost in the linked note measured an owner build and cannot establish the
cost of this guest.

## Movement and measurements

The shared playback clock carries sub-millisecond steering across frames. Short prediction errors
blend over 100 ms, larger errors over 300 ms. Beyond 256 units we drop the correction and use
the ordinary placement rule. A new life, model or teleport discards the old guess. A controller
job refuses a target in a different cell. The [movement notes](actor-movement.md) cover the
native ground step, airborne placement and old goals across travel.

The host reads its high and middle-high process lists. Players, riders, fighting or drawn actors,
airborne and noncolliding actors, and walkers within 2048 units horizontally of any reported
player use the 16 ms interval. Other walkers use 50 ms. No walk sample is needed for a reliable
rest. The 2048-unit radius is a starting choice, half a grid cell. No extra cells are loaded.
An NPC outside both host process lists remains outside this census.

The clock measures sample lateness at receipt. The time between sends is never added to the
delay. A 50 ms walker alone therefore adds no delay to 16 ms actors. The 60 ms base margin
covers a normal 50 ms interval. A genuinely late packet from either tier can set the shared
frame maximum for three seconds. The maximum delay target is 400 ms. A handover installs the
new writer and last authoritative pose immediately. When the receiver has already displayed
the inherited position for over 100 ms, its next late stride catches up using the same bounded
correction as a missing opening stride. A disconnect still places the final accepted pose.

For a central guest-in-Whiterun check, take two host `population` samples while the guest stands
in the market. Divide the differences in `sent_motion.samples` and `sent_motion.bytes` by the
difference in `frame_ms` divided by 1000. These count per-recipient actor motion payloads with
the envelope, excluding reliable edits and other traffic. On the guest inspect `copy_waits.count`,
`oldest_ms` and cumulative `timeouts` after arrival. Compare guest frame p50/p95 and visible gait
with the prior build. No live timing or traffic figures were collected in this lane.
