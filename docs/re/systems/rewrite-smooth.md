# Actor movement and first visibility on Steam 1.7.104

This change uses the prior engine reads linked below. The additional read below used the 1.7.104 database without editing it.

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

## Placed actors leaving the host census

The host checks the old handle once on departure. A disabled or deleted reference is disabled
on the guest, never deleted. A missing handle has no inferred position. A known move can take a
plugin actor beyond the guest grid. The guest takes an owner beside the alias before that move,
keeps its original handle and identity and relinquishes the owner on ordinary world release.
A new world discards those identities. A return to this grid adopts the same reference.
During the visit the existing 19727 refusal and both job completions (13022, 13023) keep
unannounced guest actors off screen even if an enable or attachment races the transition.

Read 2026-12-12 in the 1.7.104 database, 15330 at 0x1402049c0 through 0x140204b95.
DIL starts clear at 0x140204a0b. A refusal from virtual +0x238 jumps at 0x140204a1c to
0x140204b78, bypassing the owner write. An already persistent reference takes 0x140204a40
to 0x140204a4c and still reaches the extra list owner call at 0x140204a53. DIL is set
at 0x140204b3c, returned in EAX at 0x140204b7f. We require both success and ExtraPromotedRef.
The existing [demotion evidence](copy-lifecycle.md) explains why 15331 must never run on
a refused promotion. Using the reference as our owner assumes another caller has not already
used the reference itself as owner. This follows the previous measured alias case.

A released placed actor ends only our matching type 27 delete-when-done package after the
registry has withdrawn it. [The package reads](actor-ai-and-copies.md) cover 29582 before
38959, the unchecked procedure lookup in 21521 and the synchronous selection in 37474.
A matching address, type and flags cannot distinguish an identical replacement at a reused
address. The live release and stored-package checks are still necessary.

## Copy state between frames (Steam 1.7.104)

36564 runs the main-thread callback before the original main loop (Intercepts/Frames.cpp).
Plugin.cpp routes it through OnlineFrame or the harness, then Game::BetweenFrames and
Copies::BetweenFrames. This is where RestoreState runs, never on the 53926 VM update or in
a graph job. It writes sneak (flags1 bit 9), block (flags2 bit 8) and only transitions between
alive (0), essential down (7) and bleedout (8) in flags1 bits 21–24. See
[the actor-state reads](actor-state.md). A death can begin in a pool writer. Check again
after that call and leave dying, dead, reanimated and restrained life states to Skyrim.
The masked operations preserve unrelated bits in the word observed at the write. They
do not synchronize with plain stores by Skyrim or preclude a later graph update.

Only guest **player** exposure affects the host's witnesses. Stealth::BetweenFrames reads the
local player, the host inspects remote players and AcceptExposure requires a player life.
Senses::Publish only installs exposure on player copies, Senses::Pass hides a copy's result
against the local player, and the guest eye uses the host answer. The remaining direct
reader of an NPC copy's iActionValue in this path is diagnostics (EngineReads.cpp).
Skyrim owns that NPC's noise and its countdown throughout the visit. There is no captured
NPC noise, held timer or cleanup write. This deliberately removes the old held-noise test's
premise. Player bump, muffle and release are covered in stealth_flows.cpp.

The population command reports copy_waits.draw_corrections per game. Count each requested
draw or sheathe after its 250 ms grace period, including retries after a refusal. An initial
request, a clip finishing on time or a dead actor does not count. This measures requests,
not whether the native action subsequently finished.

## Faction changes

A membership list no longer appears in Condition, ActorReport or its readback. Use the
[writer list](change-events.md) for 37677 (rank), 37688 (remove), 37686 (console add),
37381 (crime faction) and 54735 (clear all, [typed void return](typed-natives.md)).
The latter two can bypass an individual rank edit. These hooks forward only a signal.
While input is open the adapter coalesces form numbers under a lock, never a saved actor
pointer. A form number can wake a read, it cannot authorize a write.

The first resolved owner or a signal reads the base and ExtraFactionChanges. A changed
list, including a final empty list, travels once as its own reliable row for that actor life.
The host verifies owner, current life and unique ascending plugin faction IDs. It retains
the latest row through the visit and sends it after the actor image to later arrivals.
No persistent row is needed across a load. The next owner reads Skyrim again. The copy
compares on arrival, replacement model or local faction write. It uses the two rank natives
only for differences, with a fresh registration check per write. Dynamic factions lack a
cross-game identity and are excluded. A mod editing a list directly around all five writers
has no signal until a fresh read. These are effective ranks, not a crime-faction override.

During regeneration the frame still checks source and installation keys. No membership
vector is built, copied into the published copy view, or serialized by a health update.
The population flow counts reads on both games over five health changes. It also exercises
an unavailable neighbour, guest-side drift, a replacement model and late admission.
