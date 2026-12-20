# World globals, triggers and scripted visuals

Steam 1.7.104, 2026-12-12. Static reads are in
[the journal](../journal/1.7.104/rewrite-globals.tsv). Addresses below are VAs. No live run for this change.

## Variables

* Papyrus SetValue (55923 at 140A39EC0) tests flag 40h and stores xmm3 at [r8+34h] at 140A39ECB.
  The interpreter (23329 at 140386320) reads Script+40h at 140386364. Opcode 15h reaches 1403864B7,
  checks 'G' at 1403864E1, takes a signed reference index (1403864EB, 140386512), calls 21909 at
  140386518, and stores xmm0 at [rax+34h] at 140386607. Resolve the operand before running the
  instruction. Queue the ID after it returns. Reading the final value covers a refused or redundant write.
* Every guest loads a host save. HostObjects retains only shared IDs written since this world opened,
  including a change back to a former value. It coalesces writes by exact float bits. A guest starts
  its repair table from the loaded game, preserving any newer notice that arrived first. NotifyGlobals
  retains all 24 low bits including the light plugin index. Neither path sends calendar globals (35h
  through 3Ah), constants, temporary forms or identified personal counters. Direct memory writes
  outside the two observed writers have no dirty signal.

### Character counters

* In the installed masters, PlayerVampireQuest points to PlayerIsVampire and VampireFeedReady.
  PlayerWerewolfQuest references the shift-back timer and DLC1WerewolfTotalPerksEarned. PerksQuest
  references PerkMasterTrader and ImperialLuck. The 28 exact editor IDs and two default-object perk
  pools have different owners. Seed personal records with the 28 editor IDs alone. The two available
  perk pools are shared under each-player's-own R1 and E4. Older private sheets may contain these
  IDs. Skip them on install, when seeding known counters and in guest CTDA substitutions.
* Learn the ID on a personal VM write, even one assigning the previous value. In solo the 104651
  scope borrows the native's calling frames. Only on a write, check for the local player, an active
  effect on that player or OnPlayerLoadGame. An alias handle alone names a quest. During a visit
  use the existing personal invocation, including registered timers. An input hold is never solo.
  A newly learned ID or changed counter wakes progress capture. Only IDs cross the leaf lock.
* Clear before revert. A verified local co-save seeds IDs from this account's saved character.
  Read live values when capturing. For a guest install, require the defaults and validate all extra
  IDs as mutable plugin GLOBs and all values as finite before writing. Replace the ID set with
  that character's set. The guest reports its own learned IDs. The host cannot prove their script
  provenance. A guest report never writes a host GLOB.
* PersonalState permits 256 counters. Using `scripts/re/dialogue_census.py` with DEFAULT_PLUGINS,
  the five installed masters have 928 winning GLOBs after excluding flags 0x20 and 0x40 and the six
  calendar IDs. All 28 editor IDs match. Dawnguard's DOBJ 00000031 DNAM adds AVWP (02006939)
  and AVVP (02006938). Inspect that override directly because the last DOBJ alone lacks those slots.
  These 28 personal defaults leave 228 learned slots. This counts the initial set. Scripts can discover more.
* At capacity keep defaults and the verified record ahead of early solo discoveries. Later writes to
  known counters still update them. Extra discoveries stay out of the sheet and cannot prevent a save.
  Warn once at capture. A personal write still reaches the world's privacy filter. That filter tracks
  actual installed IDs for this visit, independently of the portable limit.
* The count, up to five bytes per ID and four bytes per float cost at most 2,306 bytes. The decoder
  rejects a larger count before allocating rows, including any oversized file from the brief higher
  limit. An invalid replacement cannot overwrite an existing portable record. No byte layout changed.
  PartyRecords compares counters only when accepting a sheet. Script views compare and share the
  immutable pointer even when a changed actor requires a new view.
* No generic ownership bit exists. A mod's first encounter can still precede any personal write or
  verified record. Solo alias timers without a player frame, plugin senders without that frame and
  raw memory stores do not establish ownership. An ordinary solo save without a co-save cannot
  carry learned IDs across a reload. Per-character quest instances remain separate work.

### Available beast perk points

52538 writes the pools directly (the prior GlobalEvents hook, change-events.md). Read both default
objects around the call and queue just the changed ID and difference. A personal script's award
to one of those same objects also counts. A guest sends only its difference. The host checks the
player's current life and the actual default-object identity, applies whole changes in arrival order
and publishes the final total including zero. The request bounds a single change to 255 points in
either direction. The host trusts the guest's local award. If two players spend the final point
simultaneously the total stops at zero. The second local perk cannot be rolled back by this path.
Verify both menus, script awards and an older traveler on Steam 1.7.104.

### Judged global conditions

The 29924 adapter uses the host's last accepted sheet for this world, guest and actor life. An
explicit line, script or story player wins. An otherwise unaddressed package can identify its
registered guest subject. GetGlobalValue (CTDA 74) with a direct GLOB operand uses that character's
value. A personal comparison global becomes a constant in a local copy of the condition. Shared
operands, indirect alias or package arguments and unaddressed reads remain native. No TESGlobal is
swapped. This does not redirect arbitrary Papyrus GetValue calls or replay a condition after a report.

Offline inspection of the five installed base masters found direct global reads in INFO (2,305),
PACK (428), QUST (231) and SCEN (47). DLC1VampireTutorialScene1 (020191E8) checks
DLC1VampireLevitateStateGlobal (02015FC8) against zero and one. DLC1PlayingVampireLine (0200587A)
is a story choice and stays shared. These records establish usage, not a live guest evaluation.

## Contacts

The host already receives a contact from its live guest copy. See the measurement of iInTrigger and
the Soljund control in [Papyrus guest scripts](papyrus-guest-scripts.md). A world box takes its actor
from the OnTriggerEnter, OnTrigger or OnTriggerLeave argument even inside another player's script.
A guest suppresses its second world delivery. The existing 104800 dispatch, VM query, update timer and
party sight paths handle the rest. No synthetic network trigger competes with Havok. This requires a
loaded box and a physical copy on the host. It does not simulate unloaded cells.

Bleak Falls trigger 709D2 has the word wall properties for look target 709D4, word 13E22, shout global
7096D and MS13 stage 60. The flow in spatial_flows.cpp exercises contact, player identity, timer, camera,
distance, global and enabler 493B7. The fake supplies the script's writes. Use guest-reads-word-wall to
check actual teaching, quest advancement and the draugr in game. Teaching, stages and aliases belong to
their respective handlers.

## What the effect queue receives

* VisualEffect.Play (55308, 140A1C850) checks the cell and node at 140A1C886 and 140A1C899, submits
  the art at 140A1C91B and shader at 140A1C94C. EffectShader.Play (55778, 140A33FA0) calls 19872
  at 140A34052. Interpreter callers include 14035DB8B and 1403694BB. The two apply routines,
  19872 and 22769, tail-jump at 1402F7602 and 14036D350 to 34762. No success byte is assumed.
* 34759 stores target and aim handles at +38h/+3Ch (1405DB0A5, 1405DB0F8). 34762 writes lifetime
  at +10h (1405DB48D), controller ownership at +41h (1405DB495), calls initialization at 1405DB4A5
  and submits at 1405DB4BE to 41386 (140784AD0). Submission can enqueue a task via 36975 or reach
  41439 directly. Capture before that split, while the originating call is still on the thread.
  34826 sets the camera controller vtable (190289) at 1405DC444 and rotation at +30h at 1405DC44E.
  Read those only on submission. The list walk never dereferences the controller.
* VisualEffect.Stop (55309) reaches 41396 and 41395 at 140A1C9FC and 140A1CA1D. EffectShader.Stop
  (55779) jumps to 41395 at 140A340DF. The visitors match target and shader (+108h) or art (+B8h)
  and set finished (+40h) at 1407853BD and 1407854CD. 34769 checks finished or age (+20h) past a
  nonnegative lifetime. A shader can start finished, as recorded in [change events](change-events.md).
  Send a live flash once and omit it from arrivals.
* Gather owned effect values under magicEffectsLock at startup and arrival. Release it before resolving
  references or sending. Live starts require the host's nonpersonal script or interpreter. Spell
  controllers stay with magic. The target and aim use actor lives and object births. A story's player
  argument resolves to each viewer's own player, as in the old dragon absorb flow. Check both ends in
  dragon-soul-reaches-party. Actor subgraph animation uses the one-shot path below.
* An effect at a player's camera is that player's own view, so it goes to that player's game alone (`SeesVisual`).
  Already running when the session opens, it was sent as an ordinary effect and hung on the host's copy
  (`native-mounts-bank`, FXCameraAttachFluffEffect B94ED, 2026-12-20). VisualEffect.Play reads the form (RFCT): art +20h
  (140A1C8DD), shader +28h (140A1C8E1), flags +30h, bit 1 the camera (140A1C8F8) and bit 2 its rotation (140A1C902).
  The list snapshot now finds the camera bit from the running art. No art in Skyrim.esm is used both ways (29 and 69).
* A save's preexisting standalone effects lack script ancestry in the list snapshot.
  Later snapshots match live submissions by target handle and art or shader. Identical overlapping
  plays share stop semantics. A submission proves queueing, not successful eventual 3D attachment.
  Short effects expire while waiting for a model. No engine clock or queue is mutated.
* A placed enchanted item glows by itself in each game. When its 3D is set, 19730 (1402EB8F0) applies the
  enchantment's MGEF enchant shader (+A0h) to the item at 1402EBAB7, with lifetime -1. Off the main thread it
  queues task 70 for 19848. The check passes when the enchantment is constant (vfunc +2A8h is 0) or the charge
  is not 0 (11706 gives -1 without ExtraCharge). Nothing in the record or the save names that effect.
* Game.ClearTempEffects (140A2ACF7) is 41398 (140785670). It finishes and releases every effect in both
  lists (+E8h, +108h), through task 86 off the main thread. A story script calling it is a shared world
  action. MQ206 Fragment_4 moves the player into the Time-Wound and clears 0.001 s later, which ends the
  pickaxe 1019D3's glow on the host only (elder-scroll, 2026-12-17). A cell unload clears instead through
  41388 -> 41462, for effects whose +18h cell is that cell (34759 stores the target's cell at 1405DB0B1).
* The clear relays as a `NotifyWorldVisual` that names nothing (`stop`, no target, facing or form). The host
  hooks 41398 and relays it under the same gate as other script visuals: a host world script or the
  interpreter, never a guest, a personal script or the quit teardown (14065478F). Papyrus' native 55562
  tail-jumps with the singleton in rcx and returns None, so 41398 is `void(ProcessLists*)`. Each guest applies
  it only after landing the trips it had ordered when the clear arrived. Otherwise the vision's load sets the
  item's 3D after the clear and the glow comes back.
* The two lists hold every temp effect of the game: +E8h decals, particles, debris, blood and SPG effects
  (BSTempEffect*), +108h shader and model reference effects and summon placement effects
  (ReferenceEffect), on every reference including copies. 41398 ends them all on the host, including the
  host's effects on its copy of each guest's player, so a guest ending its own and its copies' effects shows
  what the host shows. Visuals the host relays after its clear wait for the guest's clear and then play.
  An effect a guest starts on its own player during the trip's load would end too, though the host never cleared it.

## Retirements

The global operand tests now live under unit/world. The dormant GlobalEvents hook also routed guest
console commands, so keep it as porting evidence until that work is covered. Its old detours cannot be
installed alongside these. The dormant Papyrus/WorldEvents event filter is superseded by Dispatch and
DeliverScript, but its old bridge still names it. Retire those together. Preserve the unported world
write, system quest, trap, animation and reward scenarios.

## Scripted actor subgraphs

[Steam 1.7.104 read](../journal/1.7.104/rewrite-storycases.tsv), 2026-12-12. Actor.PlaySubGraphAnimation
54734 obtains the actor's graph manager at 0x140A019D0, copies the event at 0x140A019E2 and calls
63372 at 0x140A019F5. It logs failure and releases the string and manager. 63372 visits attached
managers recursively and returns whether any graph accepted the name at 0x140BC1750.

Dispatch copies the actor handle and bounded name for that specific native. A completed void call
reports an attempt even if Skyrim logged failure. The receiver waits up to the normal flash deadline
for a ready copy, holds its manager for one invocation and never retries a submitted event. It cannot
replay the script or send the event to the actor's main graph. Check a guest dragon kill live for the
dissolve on the actual loaded model, the two ends of the soul effect and the timing of graph attachment.
