# World globals, triggers and scripted visuals

Steam 1.7.104, 2026-12-12. Static reads are in
[the journal](../journal/1.7.104/rewrite-globals.tsv). Addresses below are VAs. No live run for this change.

## Variables

* Papyrus SetValue (55923 at 140A39EC0) tests flag 40h and stores xmm3 at [r8+34h] at 140A39ECB.
  The interpreter (23329 at 140386320) reads Script+40h at 140386364. Opcode 15h reaches 1403864B7,
  checks 'G' at 1403864E1, takes a signed reference index (1403864EB, 140386512), calls 21909 at
  140386518, and stores xmm0 at [rax+34h] at 140386607. Resolve the operand before running the
  instruction. Queue the ID after it returns. Reading the final value covers a refused or redundant write.
* HostObjects seeds from the plugin table once, coalesces dirty IDs by exact float bits and sends current
  values on arrival. A guest corrects local writes from that table. NotifyGlobals retains all 24 low bits
  including the light plugin index. Neither path captures the calendar (35h through 3Ah), constants,
  temporary forms or known character counters. A raw store outside the observed writers after seeding
  has no dirty signal. External plugins writing directly to memory remain outside this coverage.
* In the installed master data, PlayerVampireQuest points to PlayerIsVampire and VampireFeedReady.
  PlayerWerewolfQuest references the shift-back timer and DLC1WerewolfTotalPerksEarned. PerksQuest
  references PerkMasterTrader and ImperialLuck. Use exact GLOB editor IDs and the two default-object
  perk pools. Carry those in PersonalState across replacement of the player's world. Restoration
  requires the complete local ID set and finite values before writing anything. StatsMenu close already
  signals progress, so its direct perk edits need no shared-world interception.
* A personal VM write also excludes its ID for this world. There is no general ownership bit for an
  unfamiliar mod's GLOB. Its earlier value can enter the initial table, and discovering it at runtime
  does not add it to the portable character. Per-character quest instances remain separate work.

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
  dragon-soul-reaches-party. Actor subgraph animation is outside this relay.
* A save's preexisting standalone effects lack script ancestry and camera options in the list snapshot.
  Later snapshots match live submissions by target handle and art or shader. Identical overlapping
  plays share stop semantics. A submission proves queueing, not successful eventual 3D attachment.
  Short effects expire while waiting for a model. No engine clock or queue is mutated.

## Retirements

The global operand tests now live under unit/world. The dormant GlobalEvents hook also routed guest
console commands, so keep it as porting evidence until that work is covered. Its old detours cannot be
installed alongside these. The dormant Papyrus/WorldEvents event filter is superseded by Dispatch and
DeliverScript, but its old bridge still names it. Retire those together. Preserve the unported world
write, system quest, trap, animation and reward scenarios.
