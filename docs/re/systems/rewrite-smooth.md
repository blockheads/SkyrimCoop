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
This can flicker for up to another second. Check for it on the first live pass.

A player's copy whose owner still reports from a cell this game has not attached has no clock: its
owner's game still loads there, and the copy waits hidden (arriving-later R6). `Place` cannot land such a
report (`CopyDestination` finds no cell), so the old 1 s showed the copy at its last spot while its own
game still loaded (party-fast-travels, 2026-12-17: the follower arrived 1.2 to 1.9 s before the leader).
The deadline counts from the owner's first report from an attached cell. NPC copies keep the plain clock.
`copy_waits.owner_away` counts such waits and `owner_away_longest_ms` keeps the longest, and the log names each
copy shown after one. The harness journals each game's `arrived` and `copy_shown` (wall clock) so that the
scenario can check the order on both games. A placed corpse can arrive in the save without a walking grant. The global
loading screen and the first draw before a placed actor is registered are separate concerns.

A high flyer lives in its worldspace's sky cell (read 2026-12-18, 1.7.104). `TESWorldSpace::GetSkyCell`
(20543, `0x140311640`) makes it on first ask: a runtime cell (FF id) at worldspace +0xF8, whose exterior grid is
never set. A child worldspace with parent-use flag 0x40 (+0xA2) shares its parent's (+0x158). The engine moves
flying actors into it (`Actor::TryChangeSkyCellActorsProcessLevel`, `Character` 19799, `Actor::WarpTo`), and
`TES::SetCurrentCell` asks for it on the main thread. Its unset grid read as (0,0), so the elder-scroll vision's
dragons were sampled in Tamriel's grid cell (0,0). No game had that cell attached, so `Place` never moved the
copy and it was shown late, "waiting for position", in every elder-scroll run. `NameCell` now names a sky cell
by its worldspace alone (`SkyCell`, the grid half `0x80008000`, never a grid cell). `CopyDestination` gives this
game's own sky cell when the game has a cell of that worldspace attached; otherwise there is still no
destination. When the dragon lands, its next sample names a grid cell and the copy follows. The old code
(dc4d621a2) keyed exterior cells by worldspace and grid too, and had no answer for the sky cell.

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

The host checks the old placed handle once. Only a disable or deletion disables the guest
reference. A missing handle or an ordinary departure carries no position. A retired reference
has no copy registration. While still a guest, UpdateCopy and ChoosePackage classify that NPC
as Hidden, suppressing 37347 and 39114. SuppressLocalAction also blocks 38561. Ending our
own matching idle package via 37474 can synchronously ask for another one, but it does not
give this NPC its own schedule while the guest gate is active. Already queued work, explicit
script moves and cell/loader jobs can still move or attach it locally. The 19727 refusal and
13022/13023 completions keep it off screen. Only the host scans NPCs and owns their reports.
On ordinary leave the guest gate is withdrawn and Skyrim can travel, sandbox and fight again.

A returning placed reference is resolved by plugin form, with a new life and registration.
A collected form waits for Skyrim to load it. A persistent one between exterior cells (19468)
can be adopted without a parent and placed at the current host destination before display.
The population flows cover local drift, loss of a reference until the grid loads it again,
a changed host handle and arrival at the new position. There is no copy-owned promotion or
demotion. A reference never reloaded by Skyrim or the journal remains unavailable.

**One consumer survives retirement.** A placed quest role in NameRole keeps its plugin form,
even if an actor life is available. Quests and the native journal resolve that reference for
the objective. The integrated journal retains its handle. Unlike a generated actor role, it
can still be a HUD target after its copy has gone. The host only sends a final position for
a reference with alias data. The guest only moves a reference already persistent when that
notice is applied. The journal decides what to keep. The journal flow exercises the role's
actual form across retirement, with and without persistence. This does not prove native
HUD refresh, cover subsequent off-grid moves or load a missing reference for an old notice.
An alias array can outlive a tracked objective, so this filter is conservative.

**Read on Steam 1.7.104** (rewrite-smooth.tsv). 20460 is not a map lookup alone. At
0x14030d1d2 it duplicates a TESFile and at 0x14030d1ef seeks the grid entry (20456).
It can allocate and construct a cell (0x14030d233, 0x14030d245), register it (0x14030d277)
and read from the plugin on the caller's thread (0x14030d290, 0x14030d29b). Physical disk
traffic depends on caching. Departure no longer calls it. For a generated exterior, 20528
at 0x140310820 just reads worldspace +0x88. We validate that existing cell and use it
for worldspace context. 56626 passes cell and world to 37313 at 0x140a5d536. 37313 uses
a supplied interior directly, otherwise selects by worldspace and position (0x140677426
through 0x140677463). No claim of zero I/O inside Skyrim's own move.

The discarded self-promotion path used 15330. At 0x140204a1c refusal skips the owner write.
An already persistent reference still reaches the owner call at 0x140204a53. Success is
returned through DIL at 0x140204b7f. See [demotion and alias ownership](copy-lifecycle.md).
Avoiding this extra owner also avoids having to infer whether someone else used it.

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
against the local player, and the guest eye uses the host answer. The plugin has no
direct reader of an NPC copy's iActionValue here. EngineReads.cpp is outside its build list.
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

Population's leveled_picks counts temporary NPCs actually returned by BuildLeveled during
the current visit. A match, a permanent base or an invalid pick adds nothing. Count before
SetBaseForm so a failed install still accounts for the allocation. A reroll can count twice
for one placed actor. ReleaseGuest resets the count. As for face replacement, the loader can
still own work against the previous base. This counter measures rebuilds, not reclamation.

## A shout learned after a transformation

The werewolf round trip in [form-state](form-state.md) adds 0xCF790 after the switch and
removes it after switching back. The existing aura observation reads the local player's base
shouts in list order with training. Changed training goes through the owner's reliable state
and its late snapshot. A changed shout list alone does not repeat a skill or perk write.
Replacing the private base clears the training binding, so the next installation restores
the new base. The usual scan covers a script that produces no effect callback. A transient
change entirely between scans can be missed. The race menu also withholds intermediate
appearance reports. A private base swap deferred by IsSavingOrLoading wakes the same
registration once saving ends.

Read on 2026-12-12 in a6fr, Steam 1.7.104. IDs checked against versionlib-1-7-104-0.

- Actor::AddShout 38718 reads the base at +0x40 and passes its spell list at +0xA0 to
  14932 at 0x1406d4218. It marks change 0x10 at 0x1406d4230. Actor::RemoveShout 38719
  checks membership, calls 14936 with R8D zero at 0x1406d42a8 and marks the base at
  0x1406d42b9. Matching the selected power at +0x1e8 also sends an equip event at
  0x1406d432f and clears the power at 0x1406d4383. Both paths can notify the process.
- The copy calls only the list operations on its own temporary TESNPC. Its hands own
  the selected voice. 14932 (0x1401f18e0) takes the list and shout pointers, checks for a
  duplicate, allocates the new array, frees the old one at 0x1401f1a6d and returns success
  in AL at 0x1401f1a82 or failure at 0x1401f1a86. 14936 (0x1401f1d10) matches pointers
  at 0x1401f1d44. R8B selects shifting on true or replacing with the last entry at
  0x1401f1d89 on false. It decrements the count at 0x1401f1d9b with no result contract.
  Remove from the end back to the common prefix, then append. No array is held across
  an append. The engine owns the resulting storage with the base.
- This requires the exact life, player registration, actor identity and private base,
  and runs between frames. No NPC, shared player base, equipped power or word unlock is
  edited. The native calls and presentation after a live beast-form change still need a
  duo run. Wrong-type or missing forms cannot be installed. Only plugin IDs travel.
