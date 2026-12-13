# Harness observation points on Steam 1.7.104

Read in the unpacked 1.7.104 executable on 2026-12-12. The [journal](../journal/1.7.104/rewrite-handlers.tsv)
records the reads. These checks reuse the existing typed signatures in `Functions/{Forms,Misc,Havok}.h`,
the former working harness and the address library. Only a harness build registers the extra
[intercepts](../../../Code/hooks/Intercepts/TraceDetours.h).

- **14607 and 14608.** Both take a form and flags. They tail-call the same change recorder at
  0x140616ce0 with false or true as its fourth argument. Only the low byte of the result indicates
  a recorded change. The 14607 hook already returns `bool`. Only 14608 needs an explicit mask
  on its wider result. The counter observes the same result as the normal world callback. Removing flags at 35511 is outside this count.
- **32374.** The manager's second argument is the event-processing code. The third is an event
  pointer. It may be null. At 0x140534780 the second word is the event type and at 0x1405347b2
  the first word is its id. The fourth argument describes a node or quest on the matching cases
  from code 3 onward. Capture the ids before the original call. A visit at 32372 alone cannot
  establish that a node passed.
- **60849 and 61525.** CommonLib's hkpEntity::Activate calls the island operation with the world
  and the entity's island at 0x140b4b03b. The entity is kept in thread-local scope only across
  that call. The operation sets the active bit and appends the island to the world's list when
  its index was 0xffff. The two routines leave intermediate values in registers. As in the
  original typed Havok hooks, the activation observer consumes neither as a status code.
- **63980.** AnimationFileManager's per-frame job drains pending work and runs completions via
  63997. The harness can hold this particular job for a deletion scenario. It returns zero while
  held, as the old ClipLoads hook did, and otherwise calls the original once. A snapshot holds
  only the manager lock. Private lock and callback addresses are compared outside that lock.
  The harness intentionally delays completions in two guest scenarios. `copy_deleted_while_clips_load`
  holds across the turn and removal (30 s and 10 s waits, with a release for initial idles).
  `instant_clip_load_replaced` watches for at least 45 s and gives both readers another 120 s to arrive.
  Both release in `unstage`, even
  after a missed reply. World loss and harness shutdown clear the hold. The frame poll releases
  a stranded job after three minutes, and status reads never extend the deadline. Player builds
  have no 63980 intercept.
- **37511.** A fresh check of the payment forwarding hook confirmed the three incoming arguments.
  The call at 0x14068a95d supplies the inventory changes, source, amount and destination in that
  order. The two known callers retain their classification. Other calls go straight through.

The harness-only callbacks still need live scenario coverage after the rewrite.

## Ingredient and enchantment knowledge

The harness command `knowledge` reads the form directly in
[ItemFixture](../../../Code/harness/TestHarness/Play/ItemFixture.cpp). It reports the low four
bits of an ingredient's known effects and its use count. For an enchantment it follows the base
link, when present, and reports the player's knowledge flag there. This command only observes.
The scenario still has to eat the ingredient or disenchant an item at the table. The read can run
with that menu open because it holds no pointer into the inventory.

## Connection diagnostics

The harness `status` command samples named routes in `line.connections`. This walks ENet's
reliable command lists and can query the live Steam connection for its ping. Keep status
polls outside profiling intervals. The player build fetches this detail on demand for
`/perf`. Its rate counts both directions before transport compression, excluding local
delivery. The sample ends at the time of the command and spans up to ten seconds. When
the message buffer fills, the next complete millisecond after the last eviction starts the
sample. The HUD shows the measured interval.

## Player copy readback

The carry probe compares the observed copy with the representation sent to that game. It checks the outfit
and hands separately. `state` uses `SameCondition`, the same rule that schedules a correction. Health,
magicka and stamina each tolerate the larger of 0.0001 and four float epsilons scaled by the largest
absolute target component in that pool. The comparison ignores an unspecified mount owner and a dead
actor's draw state. Gaze, biped, furniture and seated state have their own playback paths. A passing
`state` flag provides no evidence for those paths. A copy's outfit also says nothing about the owner's
unequipped quest items. Arvel's journal must be checked in each player's own inventory.
