# Script dispatch on Steam 1.7.104

[Read-only IDA journal](../journal/1.7.104/rewrite-scripts.tsv). No live measurements. See also
[Papyrus](papyrus-guest-scripts.md), [dialogue](rewrite-dialogue.md) and [CTDA](conditions.md).

## A queued call belongs to one invocation

* SendEvent 104800 dispatches to each attached script through VM +312 at 0x1414b3ab0. A timer is
  one delivery even when several scripts receive it. The INFO event sink 53997 uses +328 at
  0x1409df997. It can bypass SendEvent. Capture ActiveLine at the query, including the end stage.
* RawFuncCallQuery 104943 copies self at 0x1414c6619. The arguments' count and data come from
  +0x18 and +8 at 0x1414c667c and 0x1414c6683. This is where the activating copy in OnActivate
  can identify the doer after the native press scope ends.
* A query can die before a stack receives it. CommonLibSSE-NG RawFuncCallQuery slot 0
  (252599, 0x141b29828) points to 105032. At 0x1414c8a29 it saves the deletion flags,
  destroys the arguments at 0x1414c8a32 and tests bit 0 at 0x1414c8a84 before freeing 0x50
  bytes at 0x1414c8a92. Retire the pending query before the destructor. A stack already owns
  its own copy by then.
* 104848 takes the stack and the query smart pointer. At 0x1414b9987 and 0x1414b9994 they go into
  the same message. Associate them before the push at 0x1414b99b7. A false result still goes through
  the overflow path at 0x1414b9a44 and 0x1414b9aea returns the original result. 104848 is also called
  for an already-running stack: `CodeTasklet::ExecuteCall` (105204, 0x1414d2ffb) passes `this`
  (`CodeTasklet*`, an `IFuncCallQuery` never constructed by 104943) with `inTasklet=1` into
  `VirtualMachine::ProcessCall` (104853), which re-queues `(stack, query)` through 104848 when the
  target object is uninitialized (0x1414ba558), locked by another stack (0x1414ba6f5), or when
  `!callee->CanBeCalledFromTasklets()` (vfunc +0x98, 0x1414ba9a0 -> 0x1414ba9b3); 104884 also
  re-queues pending calls at 0x1414bf7aa. Because the tasklet query is absent from 104943's table
  and a retried `RawFuncCallQuery` was already consumed on the first push, a miss in `Start` must
  leave the stack's existing cause (and seller) intact. Keep the cause until Stack destruction
  (104480), including latent waits and migration between threads.
* NativeFunctionBase::Call 104651 reads stack +0x60 and copies frame +0x28 at 0x1414a9cb7. A
  completed nonlatent call writes stack +0x70 at 0x1414a9e28 and returns 0. Scope PlayerRef changes
  to the call. The comparison site is CodeTasklet 105220. 53954 and 53955 publish delayed jobs.
  A cast runs later in 55744, with its own copy of the cause.

## The picker's statistics

In the installed scripts, `TIF__00036A32.Fragment_0` calls `FavorDialogueScript.Persuade`
(lines 53–64). After Speech XP it increments Persuasions. Bribes and Intimidations must
both be nonzero for achievement 28. [Console observations](console.md) identify a separate
misc-stat table in each game. `Game.psc` and the [native inventory](../papyrus_natives.tsv)
give the signatures. Skyrim and DLC script calls use achievement IDs 1 through 75.

Only Skyrim's static `Game.QueryStat`, `IncrementStat` and `AddAchievement` with matching
signatures qualify. The guest checks the local binding again. Host picks, causeless host
calls and local personal scripts keep Skyrim's own implementation. A guest deed waits
through 104851 on the host. The guest queues the typed operation via `DispatchStaticCall`
under its own player cause. Even a void increment finishes before the next query from
that stack. See [the VM evidence](papyrus-guest-scripts.md) for 104651, 104853 and 104807.

The host accepts one answer from that guest for that actor life and ticket. It resumes
only the original live stack. Departure, refusal or five seconds without a reply give
zero for a query and no value for a void call. Replacement discards the old wait. At
most 32 waits are outstanding. The save gate includes these waits because Skyrim has
no functor to restore them. A successful increment returns just the owner's
[global 0](player-save-state.md) for the host's character record. An unreadable block
leaves the previous value and raises a bounded warning. A late native may still run
after timeout. Its change then relies on subsequent character publication. These
operations never enter the party reward history.

Check `[player-stats]` in UnitTests, HostAuthorityTests and GameTests, then
`dialogue-picker-gets-speech-experience` on 1.7.104. The guest log records completion
of the native call. It cannot establish a Steam unlock. This rewrite has no live
measurement here.

## Payment and screens

* RemoveItem 56218 allocates 0x30 bytes. At 0x140a483ed–0x140a4841a it fills the stack (+0xc),
  source and destination handles (+0x10, +0x14), item form (+0x18), evaluated count (+0x1c),
  silent flag and VM pointer before calling 53955 at 0x140a4844b. CommonLibSSE-NG's vtable
  218376 slot 1 (0x1419a7fb0) points to **56098**. Its ordinary item path passes the count to
  removal at 0x140a41aa1. Its result is an empty Variable constructed at 0x140a41b23–0x140a41b33.
  Replace only the deduction, leaving the latent queue and return to Skyrim.
* PayFine 40659 reads the amount again at 0x14075a77d. Its call to PayGoldToContainer 37511
  at 0x14075a78b returns to 0x14075a790. The latter reads inventory at 0x14068a94c. The caller
  ignores its result, then handles confiscation separately at 0x14075a808.
* At CTDA item 29924 retain comparison order. The subject of 653–655 is the NPC. These three
  routines load g_thePlayer inside the calculation, even with the correct NPC subject and target.
  37498 loads inventory at 0x1406882fb, calls GetGoldAmount at 0x140688323, then independently
  loads player level, Speech and perk owner at 0x140688349, 0x1406883a3 and 0x140688411.
  37499 loads those at 0x1406884b6, 0x140688510 and 0x14068857e. It calls powf at 0x14068856c,
  applies perk entry 46 at 0x14068859c and truncates at 0x1406885a1. 37500 loads player
  Speech, level and perk owner at 0x1406885f2, 0x140688650 and 0x140688675. It applies entry
  43 at 0x140688698. Use the picker for these inputs and the party balance for affordability.
* Barter 50955 takes the actor. OpenInventory 54728 can force ContainerMenu 51140 mode 3.
  ShowTrainingMenu 55582 passes its fourth argument to 52942. The receiving game needs its
  own live representative for the actor.

## Further direct paths

* Guard dialogue uses CTDA 497. 22627 passes the optional faction to 21704. That path reads
  the host player's gold at 0x14033cb21, falls back to the subject actor's crime faction at
  0x14033cb30, then compares against player vfunc 0xB8 at 0x14033cb4e. Faction.CanPayCrimeGold
  55793 calls the same vfunc at 0x140a349b3 before reading gold at 0x140a349bc. Use 40641 for
  the host's bounty and the published party purse for both. Keep confiscation separate.
* 53987 finds a stage fragment at 0x1409de537 and calls VM +320 at 0x1409de6d9. The native scope
  covers that synchronous path. Spell.Cast 55747 writes its stack id at 0x140a32f31 and calls
  QueueDelayFunctor at 0x140a32f80. 55744 resolves the source and target handles at +0x18
  and +0x1c (0x140a32a05 and 0x140a32a1b). The blame handle at +0x20 is separate, read at
  0x140a32a35. Resolve a player target again at execution, preserving the source, blame
  and explicit NPC targets. 105220 compares object handles at 0x1414d60b9–0x1414d60df.
* 54076 takes its own filter lock at 0x1409e86c3, starts with a true result and checks its
  form and reference at 0x1409e8709 only for an existing list. Release the player's extra data
  and alias array locks first. The empty probe distinguishes unfiltered aliases as described in
  [inventory changes](inventory-changes.md). Query the live filter again after a load.

## Lifetime, cost and limits

* A host activation with a guest copy as akActionRef identifies the guest at 104943. Comparison
  with PlayerRef is scoped to that stack. Game.GetPlayer, native arguments and player aliases
  use the current local representative. A deed retains the player through death and return.
  On departure the script keeps the retired player number only as attribution. A chained
  activation cannot claim the host through a PlayerRef argument. Personal debits still
  require the original player and life at both the callback and the host inbox.
  [Party prices and story gifts](rewrite-script-items.md#scope) can settle after departure.
* A player-directed spell chooses at 55744. Keep the living doer, else prefer the nearest
  living character to that spell's actual source in the same cell or exterior worldspace. With
  no usable distance prefer the living host, then roster order. No eligible player cancels
  the directed cast. A personal effect cannot choose someone else. This covers the target of
  Cast and RemoteCast. The source and blame still use Skyrim's captured handles. Other
  causeless operations currently use the living host or roster fallback. See
  [world conditions and sight](rewrite-conditions.md) and [scenes](rewrite-scenes.md)
  for the decisions made outside a native call.
* 104651 pins one view and takes one stack lookup. The bounded per-thread cache verifies both
  pooled names and the IFunction address. Dynamic arguments stay per call. A collision causes
  reclassification. The VM registry mutex is a leaf. SendEvent can already hold the world
  lock. Hold the mutex only for value lookups and posts, never for an engine call, a VM
  operation or another lock. 105220 avoids the registry unless comparing against PlayerRef.
  No timing measurement has been made.
* For R9 an event with a nonzero return address outside the executable counts as a plugin
  event. This includes third-party plugins and can include a trampoline. Our own filtered
  alias relay keeps its explicit world cause. An alias identifies its quest, even if it holds
  the player. A guest receives plugin events, OnPlayerLoadGame and personal timers on aliases.
  Ordinary engine item, equip and location events also run for aliases of an identified
  personal quest. Events on a shared alias still belong to the host.
* Menu orders wait up to two seconds for the matching local actor and process. Once an open
  is issued the ordinary order completes. A [guest gift](rewrite-commerce.md#a-guest-gives-valdr-a-potion)
  waits for the movie, selection queue and close before returning the value to the issuing stack.
  See [personal notices and controls](rewrite-notices.md) for the other screen effects.
* The host applies completed script prices through the ordered inventory path. Save publication
  waits for posted payments. A continuation can observe the previous publication before that
  frame. VM ancestry is transient. A loaded stack without a known cause cannot recover its
  original picker. A guest can [request a stage](../../../Code/sync/scripts/rules/Orders.cpp)
  from a personal quest. The host validates the sender and the shared target before acting.
  Actual crime payments belong to crime in the integrated game. Keep the party eligibility
  read for guard dialogue and Faction.CanPayCrimeGold here.

## Checks still owed

Run UnitTests and GameTests with `[scripts]`. On Steam 1.7.104 check a guest lever with a
PlayerRef comparison, a guest purchase and fine, a timer across death and return, a statue
after its doer leaves, a late trainer process and a guest MCM event. Measure a script-heavy
host area with and without the dispatch hooks. The fake exercises decisions and frame order.
It cannot establish hook ABI, VM locking, 3D availability or menu input in Skyrim.

## Reading personal quest registrations on 1.7.104

[Read-only journal](../journal/1.7.104/rewrite-personal-scripts.tsv). The game-time path is a separate heap.
Form.RegisterForSingleUpdateGameTime (55876) sets r9b to 1 at 0x140a37a66. The repeating 55880
clears r9d at 0x140a37bc6. Both tail-call 53939 (0x140a37a81 and 0x140a37be1) with SkyrimVM,
hours, handle and the single flag. At 0x1409d96c5–0x1409d96d5 it takes at least 1/60 hour
(0x1418d56d0) and truncates hours times 41.666668 (0x1419929d0) to ticks, 1000 per game day.

53939 locks VM+0x724 at 0x1409d9702–0x1409d9712. At 0x1409d9727–0x1409d975a it searches the
pointer array at +0x748, count +0x758, by handle at entry +0x10. A new 24-byte entry gets
single, due, interval and handle at +4, +8, +0xc and +0x10 (0x1409d985d–0x1409d9867).
Replacing a registration writes interval and due only (0x1409d979b–0x1409d97aa). 54036
takes the clock lock at VM+0x694 and reads +0x6a8 at 0x1409e380e.

For real time 55879 tail-calls 53937 at 0x140a37b81. The multiplier at 0x141b5bffc is
1000. The interval is clamped to 33–86400000 ms (0x1409d92c4–0x1409d92ec). Same lock and
entry shape, array +0x730, count +0x740 (0x1409d931b–0x1409d936e and 0x1409d947d–0x1409d9487).
54034 reads +0x6a0 at 0x1409e370e. The two Form unregistration wrappers 55887 and 55888 pass
the handle in rdx to 53938 and 53940 (0x140a37f5e and 0x140a37fae). They lock +0x724 and
select +0x730 and +0x748 at 0x1409d961b and 0x1409d99fb. These are direct registration
paths. No timing or load ordering was measured in a running game.

## How a quest belongs to one character

On 1.7.104 the ALFR arm of BGSRefAlias::Load (24013, 0x1403a0490) compares 0x52464c41
at 0x1403a0ebf, writes the fill type at +0x20 at 0x1403a0ecb, looks up the compiled form at
0x1403a0f09 and obtains its handle at 0x1403a0f48. The type-1 store at 0x1403a0f4d–5b
writes that handle at +0x28. A script can fill an empty type-1 slot later. Check the authored
reference on the reference alias (25042), independently of its current fill.

Each game inspects its installed quests when the world opens, including stopped quests.
A single alias forced to PlayerRef in a quest without stages, objectives, scenes, dialogue,
quest category or story event is evidence of a player helper. In the five masters plus
Survival Mode shipped with Steam 1.7.104 the records matching that shape were
SurvivalModeMainQuest (local 898), Survival_PlayerInfoQuest (897) and the three needs
(894, 896, 899). Check QUST DNAM, INDX, QOBJ, ENAM, ALST/ALLS and ALFR in the winning
records, with ALFR 0x14. The code uses no Survival editor IDs. Survival_MainQuestPlayerAlias.psc
30–32 restarts updates on load. Survival_NeedBase.psc 101–103 and 137–142 register the next
game-time update. A mod with the identical authored shape but world-wide effects is still
ambiguous. A world controller without that evidence stays shared, even if a player effect
calls it or tries to start it.

Three transformation records can already be active before a callback and have stages.
PlayerVampireQuest (Skyrim.esm EAFD5) has no player alias, PlayerWerewolfQuest (2BA16)
has six stages and no ALFR, and DLC1PlayerVampireQuest (Dawnguard local 71D0) has three aliases.
The last is resolved by editor ID because its master index varies. See PlayerVampireQuestScript,
WerewolfChangeEffectScript 24–36 and DLC1VampireChangeEffectScript 19–25. These exceptions
also let the first synchronous stage run privately. Other ambiguous staged helpers remain shared.
The learned list lasts one world. An incoming call, a runtime fill, a stage request and a
character record cannot extend it. A save carries variables only for locally recognized quests.

## Calling a personal script

[ScriptFunction::Call 105466](papyrus-guest-scripts.md#calls-into-a-quest-system-quests-2026-10-28)
at 0x141479510 sees the callee's frame. A nested story call into another player's
quest completes here with an empty result. A supported call travels once to that character.
An unsupported call for the local player runs unchanged. The cache checks the function,
receiver type, pooled name pointer and parameter count. A reload reusing all four can still
misclassify a method. The receiver always checks the installed binding independently.
The population profiler's `script_method` covers the decision, excluding Skyrim's original.

The receiver requires the current character, an independently owned quest and a directly
declared normal void script method in the bound type with no named states. It verifies
every parameter against the installed signature before dispatch (see the VM argument
check 105148 in [Papyrus](papyrus-guest-scripts.md)). Up to eight arguments carry booleans,
signed integers, finite floats or the recipient's Actor. No arbitrary object handles, native
functions, events, fragments or inherited methods. An accepted dispatch proves submission
only. Code inside an installed script still runs with that script's ordinary capabilities.

QF_VC01_0005C625.psc 48 calls PlayerVampireQuestScript.VampireCure with one player Actor.
DLC1VampireTurnScript.psc 347 calls VampireChange with the same argument shape. R6 makes
only the story cure party-wide, so that dispatch retains the specific method check.
A local effect keeps its own recipient. A guest stage write (e.g. PlayerVampireQuestScript
196–198) needs a live sender, an owned source, a reference to the shared target on the
host's bound source and an existing eligible stage. The host cannot prove the guest took
that branch. The guest receives no synchronous success result. At most sixteen distinct
orders can wait, including the ones deferred for travel. Duplicate orders coalesce.
A stage accepted before departure can run immediately. A later request received
in transit stays queued until the guest arrives. The sender need not run the script
again. Death, a new life, disconnect or a new world invalidates the pending request.

`Runtime::PersonalScriptStatus()` returns learned quest IDs and per-world counts keyed
by `kBodyDropNames`. A refusal warns once per reason per world on the frame thread.
A travelling recipient misses that relay. There is no replay after arrival or a failed
dispatch. A local disease timer is the VM's own registration. A relay dropped during a
load cannot reliably be inferred later from a changed race or a timer.

## Character script rows

`PersonalState::scripts` replaces the fixed vampire record. Up to sixteen plugin quest
IDs each carry at most 64 fields keyed by bound script and variable name (128 bytes each,
case folded), plus `clocksKnown` and two update registrations. Field bits represent a
boolean, signed 32-bit integer, finite float, elapsed game days or a stable Race form ID.
A missing race is zero. The VM also stores editor wiring as object properties. Only the
typed `::CureRace_var` is carried among those forms, because PlayerVampireQuestScript
130–157 assigns the mortal race alongside twenty editor race constants. The vanilla cure
itself checks the current race. Arrays, strings, alias script fields, execution state and
suspended stacks do not transfer. Bump the enclosing record and wire versions together.
Earlier layouts require their old reader and must fail the version check.

PlayerVampireQuestScript 52, 187 and 220 use LastFeedTime in game days.
Survival_NeedBase 84 and 373–374 and Survival_NeedHunger 230–244 use lastTimeInGameHours
in hours. These two declared timestamps move as elapsed days and are rebased on the
destination calendar. Ordinary floats retain their bits. No hunger stages, thresholds or
timer periods are inferred. For each clock a one-shot carries remaining ticks and a
repeating update restarts with its observed interval, losing the phase. A known absent
registration removes the inherited one. The two locks above are tried separately.
A busy clock leaves the destination registrations alone. Registration changes go through
53937–53940 after all matching fields and resolved forms have been prepared.

A busy, missing or incompatible binding can leave optional state unavailable. It cannot veto
character capture or installation. Skips warn once and increment the process-wide
`skippedState`. Variable slots are read between frames on pinned objects, with a busy
check rather than a VM-wide transaction. The race-return guard recognizes the two
properties used by PlayerWerewolfChangeScript 127/402 and DLC1PlayerVampireChangeScript
153/625. Without WerewolfBeastRace or VampireLordRace the requested race passes through.
A mod's own beast form and resuming a transformation in progress across worlds remain
unproven. The `personal-scripts` scenario checks the guest's disease, return, hunger and
cure using AbVampire01 (2E1C3) and AbVampire02 (ED099). It has not been run in this lane.

### How much state travels

`PersonalScriptStatus().capture` describes the last full native read. `candidates` counts distinct
quest IDs. `quests` and `rows` count carried quests and fields. `omittedQuests` counts bound
quests skipped, including `overflowQuests` probed after the sixteenth accepted quest. The
probe stops at the first binding and says nothing about that quest's fields. A stopped quest
with no bound script uses no slot. The two base-game transformation quests are tried first,
then the discovered IDs in the order supplied by the game. Invalid records consume no slot.
An unreadable timer alone does not discard the fields.

`restore` describes the last installation attempt, including an empty one. `unrestoredQuests`
and `unrestoredRows` count whole rejected quests and all their saved fields. `unmatchedRows`
counts saved fields whose script, name or kind was absent in a fully read destination layout.
A busy binding proves no mismatch. One additional destination field can prevent the whole
quest from loading even with zero unmatched saved fields. These two observations can come from
different characters across a load. `skippedState` accumulates across reads and restores.

A carried `Choice.selection` includes the sheet. A catalogue and a selection from the host's
own records carry no sheet. The selected guest's co-save travels in the `NotifySaveChunk`
image. Every full `RequestCharacterSheet` includes script rows, including a report due to
another change or a reward checkpoint. `RequestSkillPractice` carries only changed skill
experience. A voluntary exit compares the full sheet and can flush a report and a local
portable record.

### Guest field reports

Papyrus has no event for a variable write. Every ten seconds of ordinary play the guest
checks the current life's personal quest fields between frames. A scheduled full read
supplies the fields when one is already due. A full progress or reward report restarts
the interval. A timer registration records the cause of the next update without asking
for a character read. Idle hosts do no field sampling.

`RequestScriptFields` sends just the changed non-clock scalar values reliably. Quest ID,
script name, variable name and kind identify each existing slot regardless of binding
order. The host checks the sender's installed character and life and the same outstanding
reward gate as practice. Both list lengths are bounded on decode. Duplicate quests or
slots, absent slots, invalid values, changed kinds and elapsed days reject the entire
request before the first write. Repeated values leave the cached save intact. A real edit
invalidates the host's in-memory party archive so the next save sees it. This path takes
no second native read and writes no guest file.

A new binding or changed layout needs a validated full character report to establish
slots. This alone still leaves the file for the next normal checkpoint. A missing quest
can be busy. Retain the last known quest when space permits, giving current observations
priority at the sixteen-quest limit. A readable quest with an unreadable timer keeps
`clocksKnown` false. Elapsed days and update registrations only travel on full reports.
A bag write and the last report can differ. At exit compare the current sheet with both,
including any intervening field report. A full checkpoint supersedes queued rows before
the last network pass.

The host counts refused field reports. For a valid batch on the current character and
life with missing slots, a changed layout or an outstanding reward, it asks that guest
for a fresh sheet at most once a second. `NotifySheetRequest` names the installed
character and actor life. The next full progress report answers the request even if the
fields never change again. An outstanding reward takes precedence. Its marked report
also satisfies the request unless it omits a known binding. In that case a follow-up
checkpoint can include the omitted values. A repair alone causes no disk write, tries
at most three reads with the usual 250 ms backoff and cannot prompt another repair.
Malformed or stale batches count as refusals but elicit no request. After an invalid
update the guest's baseline can stay ahead until the next full report.

Only the host sees its save boundary. It saves the last guest values accepted by then
without a round trip. An unsampled, refused or in-flight change can still be lost on a
host load. Busy bindings and loading can extend the interval. An abrupt exit can also
leave the portable file behind the host's last accepted rows.

### Measuring the native sample

`QuestScripts` calls `ForEachBoundObject` under the VM's attached-scripts lock. The
visitor only copies names. Each `FindBoundObject` takes that lock separately
([1.7.104 lookup 104792](../journal/1.7.104/agent-piece-10.tsv)). The adapter checks and
reads pinned objects after the calls return. Field samples skip both timer heaps and
stop at sixteen accepted quests. Unbound or unreadable candidates can increase the
number of lookups. The adapter takes `s_rowsLock` only to publish the finished counts.

`Runtime::PersonalScriptStatus().samples` reports `count`, `lastMicros`, `totalMicros`
and `peakMicros` for the loaded plugin. `last` contains `candidates`, `quests`, `rows`
and `omittedQuests` for that sample. The steady-clock interval covers native candidate
selection, binding, slot reads, validation and pin release, excluding the later diff,
encoding and status publication. Full reads leave this observation alone. For a live
Survival cost record `lastMicros` as `count` advances, alongside `last.rows` and the
quest counts. Compare like row counts and report any omissions. The 95-row native time
still needs a Steam 1.7.104 run.

The Steam 1.7.104 Survival ESL's QUST VMAD scripts and their PEX variable tables (including
Survival_NeedBase, excluding arrays, aliases and object properties) give 17 Hunger fields,
53 Cold, 2 PlayerInfo, 7 Conditions, 0 Main and 16 Exhaustion. The five quest IDs and 95 rows
add **4,357 bytes** to the minimal sheet in the UnitTests Survival fixture (424 to 4,781
bytes). This is an offline wire calculation using the actual name lengths, one-byte ticks,
five-byte values for 27 nonzero floats and four negative integers, and one-byte values for
the rest. Live fields and timers vary. The fixture has a three-byte placeholder base and no
other scripts. The same fixture requires one Hunger and one Cold edit together to fit
under 128 bytes of request payload with small character and life IDs. For a live comparison use
`Wire::ToBytes(sheet).size()` on the completed character command's sheet, then clear
`personal.scripts` on a private copy and repeat. No extra encoding runs on a frame or a VM call.

### Personal calls on another game's NPC

`PersonalScriptStatus().npcMethods.named` counts guest dispatches by the native function's
declaring type and name. Compare two samples in one loaded plugin. The first 64 distinct
pairs keep counting. Further names, missing names and names over 128 bytes increment
`npcMethods.other` per call. A single leaf lock protects these counts and the row observations.
No VM or game function runs under it.

The observation in `Dispatch::Call` follows the initial suppression decision. The cause must
be personal and addressed to this guest. The receiver must have a form handle matching a
registered non-player copy in the guest's published actor view for the same world.
This includes pre-existing NPCs. An argument or a temporary form number alone cannot
prove ownership. There is no equivalent published ownership check here for non-actor objects.

The count records calls reaching this point, including reads and methods with a separate
relay. It cannot show who placed a reference, whether a call succeeded or which game applied
it. For example 56199 on a registered NPC can use `ScriptInvocation::MoveCopy` and the host's
`MayMoveNpc` check. Ticketed disable has its own route. Receiving a placement does not confer
general authority to issue later native calls on the host.
