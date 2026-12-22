# Host story and guest journal on Steam 1.7.104

Read-only IDA inspection of `SkyrimSE_1.7.104_unpacked.exe`, 2026-12-12.
[Function reads](../journal/1.7.104/rewrite-quests.tsv) use Address Library IDs and RVAs.
Addresses below are instruction VAs. These findings describe the native paths. The live checks at the end remain open.

## An alias fill runs gameplay

`ForceRefIntoAlias` (25052) takes the quest write lock, clears an old occupant via 25051 at
`0x1403d508d`, promotes the reference at `0x1403d511a`, writes the map at `0x1403d511f` and calls
`InitializeRefAlias` (24011) at `0x1403d5141`. The calls below depend on the alias and the target.
The host does all of this once. Guest presentation never calls Force or Clear for either kind of alias.
It makes one exception to leaving the fill alone, the [binding of a lying item](#a-lying-item-gets-its-binding).

| Native work | Evidence | Guest ownership |
|---|---|---|
| Reroll an eligible leveled base | 24011 at `0x14039feb2` | Use the host's actor and its current life. A second roll can change the actor. |
| Add an alias instance to the reference | 19652 at `0x14039ff14` adds through 12046 | Leave package and event association to the host. This read establishes the association, without proving a direct script launch. |
| Set each alias faction to rank zero and add spells | `0x14039ffaf`, `0x1403a002e` | Personal knowledge belongs to the character owner. Shared actor effects belong to actor and effect sync. Exact coverage of temporary faction and spell changes needs a separate check. |
| Interrupt a package and check for a replacement | `0x1403a0062`, `0x1403a0074` | Host AI drives copies. The guest package hook at 39114 suppresses follower package selection and keeps ordinary copies idle. Driven mounts have their own handling. |
| Add the alias's inventory list with quest and slot | 19704 at `0x1403a010a` makes inventory changes at `0x1402e8778` and enters the list routine at `0x14022d340`. It calls the inventory add at `0x14022d594`. | Use holder and character inventory rows. The NPC holder GameTest checks one item before, during and after displaying the role, with no further inventory writes. |
| Apply a quest display name | `0x1403a01b2` | Avoid overwriting names on a copy or the local player. Display names and already formatted quest text need a live comparison. |
| Reserve the form, store alias text, invalidate name caches and refresh active scenes | 25052 after initialization, alias flags 1 and 0x100, `0x1403d51ee`, `0x1403d51fb`, `0x1403d5234` | Keep reservations and scene changes on the host. Answer fresh presentation reads locally. Avoid clearing unrelated cached names. |

Clearing also changes the world. 25051 calls 24012 at `0x1403d4d74`, including package reevaluation
(`0x1403a02a2`), faction removal (`0x1403a032f`), spell removal (`0x1403a03ae`), alias and name
cleanup, followed by a possible demotion at `0x1403d4f34`. A location fill (25054) calls 25053,
updates its map and reservations and can store text at `0x1403d55d9`. Both native maps and the
effects already in the transferred save stay in place on the guest.

## A lying item gets its binding

A quest item's alias sits in its reference's extra data (0x88) and moves into the bag with the list.
The games agree on a pickup by that list, and a created reference has no other shared identity. A
role filled after the guest's world loaded was displayed only, so the guest's item stayed plain.
For a created one, Skyrim's own pickup then ran on the guest and the host heard nothing. For a
placed one the host answered `DifferentStack`. After a host's pickup the guest's copy was not taken.

19652 is the first step of 24011 and writes nothing but that list: it marks the reference changed
and calls 12046, then 12718. It does not look for an existing instance, so a second call would add a
second entry. `Journal::Bind` calls it once for a newly shown reference role, on an item reference
only, after checking the list. An actor's role stays displayed only. The guest's quest slot remains
empty, so `BoundItem` remembers which reference holds the alias. A role that clears leaves the
binding in place, as with one from the transferred save: the clear can arrive before the pickup.

An item created while the party plays (a console placement, a drop) has a different FF form in each
game. The role names it by its drop's action (`DropAction`, the part of `DropId` both games know).
Sent as a bare FF form it became `Unshared`, and the guest was never told to bind it.

`HeldObject::Get` hands out world objects and leaves items to the inventory. `Journal::Bind` used it until 2026-12-19, so
no binding ever ran in Skyrim: the guest's item kept change flags 7, without 19652's 0x80000000. `BindItem` now takes only
a `HeldItem`, so a reference held as a world object does not compile.

The host records a created item when it is placed, before a quest can bind it. `ResolvePlaced` compares the lying item with
that record, so a bound one was refused as `Gone` (alias-item-guest-drops, 2026-12-19 19:37). It now accepts a binding the
record lacks, read from the host's own reference. A recorded binding that changes or disappears is still refused.

## Where the displayed target comes from

* 25066 returns a reference handle through its second argument. 25067 returns a location.
  Only the calls listed in `RuntimeVersion.h` see the guest's displayed slots. Both getters
  take the quest's read lock and release it before returning. 25066 writes the out parameter at
  `0x1403d85ce` and `0x1403d85dc` and returns that address. 25067 reads the location at `0x1403d8688`.
  Each `SwapCall` saves and invokes that site's previous E8 target, including earlier wrappers.
  The guest substitutes the result after the read. A changed instruction other than E8 is left
  untouched and logged. A later patch may bypass the overlay. The two getter entries stay native.
  The condition dispatcher's entry at 29924 stays with its owner. Three of its alias reads use
  the same call-site substitution.
* Objective target readers 25284 and 25285 ask for the reference at `0x1403e2c11` and
  `0x1403e2d5c` on the alias path. For an existing objective, 40510 can just update its state at
  `0x14074a96b`. HUD refresh 51612 calls 40515 at `0x1409347af`. The active objective walks
  at `0x14074b273` and `0x14074b45c` use 25025 and 25026, which revisit 25284 at
  `0x1403dd9a5` and `0x1403dd745`. This lets a late copy become visible without another notice.
* Text lookup 23884 calls the getters at `0x14039984c` and `0x14039992c`. This helps when
  the engine asks again. Stored alias text on an old instance may survive. The overlay also covers
  the checked alias condition readers in the runtime table. Other callers, including maintenance,
  still see the original save. In particular, 12728 compares at `0x1401884fc` and can call 24012
  at `0x140188537` on a mismatch. A general substitution here could tear down a real alias.
* For a placed target outside the guest's loaded cells, 15328 loads from the plugin at
  `0x1402047af`, promotes at `0x1402047c6`, records successful handles at `0x140204810` and
  finishes loaded forms at `0x140204845`. This is real engine work, even though no alias is filled.
  15330 adds the owner at `0x140204a53`. 12747 deduplicates the owner pointer. The journal tracks
  only its own promotions by handle across slots and quests. After the final slot clears it calls
  15331 with the original owner and immediate removal disabled. Actors can queue. Removing the last
  owner at `0x140204cbb` can store changes for a detached reference at `0x140204d1e`.
* Missing copies and shared creations get an explicit empty slot pending a local address. A new actor
  must have a ready binding for the exact reported life. A stopped quest hides even a saved target.
  An unshared creation keeps the saved lookup. The host rechecks quests naming temporary forms once
  a second because a new shared identity currently sends no alias event. Attach and detach events
  consult the host's immutable watched set before taking the journal's leaf lock.

## Running flags, startup and shutdown

`Journal::Open` publishes the running and stage-wait bits. This lets dialogue and conditions see the
quest and passes the objective gate in 23933 at `0x14039b54a`. Loading dialogue (25086) skips quests
that start enabled. A live entry that ends the quest can need a short running interval for display.
The final record restores the host's story flags, retaining local tracking and other private bits.

| Other reader or writer | Effect and boundary during guest play |
|---|---|
| 25003 tests running at `0x1403d0cc0`, can fill directly at `0x1403d0cff` or start at `0x1403d0d12` | Refuse shared ensure, set-stage and fill. 32483 can call 25048 directly at `0x14053a631` and tests AL at `0x14053a636`. Refusal returns false and clears the output. |
| Direct resets and queue writes | Console 22539 and VM 56680 reach 32485 at `0x1403643e4` and `0x140a5f788`. Refuse shared reset (25014), start and shutdown queue entry (32485 and 32486) and individual alias writes (25051 through 25054). |
| Story teller startup | 32485 resets, calls 25046 at `0x14053aabd` and appends to the startup list at +0x40 at `0x14053aafa`. Writing flags alone adds no list entry. For existing entries, 32487 calls 25000 at `0x14053b14a`, clears 0x80 at `0x14053b1c4` and calls 25015 at `0x14053b1d3`. Refuse shared startup stages and begin-on-start scenes. The latter checks scene +0xa0 bit 0 and calls 24140 at `0x1403d14bb`. |
| Running list inherited at +0x58 | 32487 tests enabled at `0x14053ade0`. When disabled it can run 25001 at `0x14053adf9` and 25047 at `0x14053b00d`. Both 25000 and 25001 execute stages directly via 25252 at `0x1403d0b63` and `0x1403d0bf3`. Guard both paths. 25047 can still stop scenes at `0x1403d3b7a`. Guard its bulk clear 25049 at `0x1403d3b8b`, which otherwise reaches 24012 at `0x1403d4703`. |
| Existing scenes | 24140 inspects the owning quest's flags at `0x1403a8199` and `0x1403a820a`. 25017 and 25018 can tick active scenes. Worker 25104 tests scene +0xb0 before 24125 and 24126 at `0x1403db366` and `0x1403db3b4`. Saved active scenes may continue or end locally. The journal does not take ownership of scene playback, the native lists or arbitrary mod listeners. |

## Stage, objective and story paths

* 25004 advances the current stage at `0x1403d0e1e`. 25252 sets the done bit at stage +2 and
  walks the items at +8. It calls 25260 at `0x1403e1a60`. For a live notice the guest selects
  the host's item by quest, stage and item index. Passing true to 25260 skips the condition check
  at `0x1403e1f82`. It can fail or complete the quest, call 40509 at `0x1403e2014`, record an
  instance entry via 25076 at `0x1403e202c` and send the stage event at `0x1403e20f4`.
  At VM sink 53987, withhold every shared guest stage including an unsolicited one. Invoke the
  callback's slot 1 as in the no-fragment path at `0x1409de71f`. Host events proceed to 53429.
* Failure via 24988 sets both bits (0x42) at `0x1403d0402`. Completion via 24991 also reports
  status. Read the resulting flags before issuing a further notice. 23933 can display the quest
  start once (0x20), enable local tracking through 24993 (0x800), send the objective event at
  `0x14039b744` and update the player's list through 40510 at `0x14039b75b`. Reset 25014
  clears the shown bit at `0x1403d145a`. The host reads final state between frames.
* 40509 inserts newest first into the player's journal at +0x580 and may try to start another
  quest at `0x14074a871`. The guest guard on 25003 covers that call. Quiet catch-up counts saved
  occurrences, then uses 40509 and 25076 for missing ones in chronological order. 25076 looks for
  an existing current instance at `0x1403d8c18` and can return without one. `Journal::Word` gives a guest
  the host's current start first ([the words of a start](quest-change-form.md#the-words-of-a-start-read-2026-12-19-17104)).
  An entry from an earlier start that this game never had is still recorded under the current one,
  because the history does not carry its start.
* 32359 locks the queue at `0x140533a0e`, builds via 32330, then assigns an event ID. At queue
  time copy the registered schema and values only. 32330 asks 32352 for the member list at
  `0x1405328ad`, then reads 32-bit handles and integers (types 0 and 3) and aligned pointers
  for the other supported fields at `0x1405328d7` through `0x14053293e`. The host validates the sender's live actor, waits up to five seconds for its ready
  copy, rebuilds native fields and submits the event. Kills and direct quest starts stay on the
  host. There is no guest command to choose a quest or a stage.
* 32483 calls the normal visitor 32372 at `0x14053a6eb`, then can start quests through 32485
  at `0x14053a7d0`. Guests skip that visitor. The host keeps the event ticket over a timed-out
  pass and counts an arrival only for the first party member entering the location. The player
  context applies while the visitor runs. Attribution of deferred scripts needs its own evidence.
  The script owner must mark personal quests with `QuestInput::Personal` for each world before
  shared work starts. Unclassified quests default to shared. Outside actionable play the native
  paths are available for loading and solo play.

## Measurement and live checks

1. Run `native-quests` for a quiet join, refused guest stage, live fragment counts, completion,
   reset and radiant picks. Compare `native_roles`, displayed `roles` and `marker_reads`. Check
   real map and compass targets with tracking on, alias text, an item-bearing NPC and the player's
   own alias. Repeat with a scene already running in the host save and with a wrapper installed.
2. Load a role outside the guest's attached cells through `LoadFromPlugin`, visit that cell normally
   and check for one reference. Clear it both attached and detached. Try two quests sharing one
   target, then stop and restart with a new target. Check actor demotion after the queue drains.
3. On a late save query the host with `{"cmd":"quest_status","quest":889850,"census":true}` after
   one join. `snapshot_bytes` counts encoded quiet notifications including the world stamp and
   opcode, before transport framing. Compare `snapshot_role_records` to `shared_running`. Counts
   accumulate within the harness session. The extra scan runs on demand. Unchanged running rows
   with roles are retained for unsaved writes and local identities. The fake save flow with 1,000
   old completed quests expects two records and two history occurrences. Its current fields cost
   42 bytes by layout (11 for world and opcode, 3 counts, 17 for records, 10 for history and 3 bits
   rounded up). Actual traffic on a late Skyrim save still needs measuring.
4. Run `native-story` for a party arrival. Also verify a guest acting alone, a delayed first copy,
   script attribution after startup and a modded personal quest.

## Verified call sites

On 1.7.104 each of the following five-byte E8 instructions resolved to the indicated getter in
the unpacked image. The site retains its own previous target at runtime.

| Caller and offset | Call VA | Getter |
|---|---|---|
| 25284 + 0x31 | `0x1403e2c11` | 25066 |
| 25285 + 0x6C | `0x1403e2d5c` | 25066 |
| 23884 + 0x4C | `0x14039984c` | 25066 |
| 21655 + 0x46 | `0x14033a736` | 25066 |
| 21658 + 0x82 | `0x14033a952` | 25066 |
| 21660 + 0x82 | `0x14033ab52` | 25066 |
| 29924 + 0x13F | `0x1404a7c4f` | 25066 |
| 29924 + 0x352 | `0x1404a7e62` | 25066 |
| 29924 + 0x3B4 | `0x1404a7ec4` | 25066 |
| 23884 + 0x12C | `0x14039992c` | 25067 |
| 21654 + 0x3E | `0x14033a67e` | 25067 |
| 21656 + 0x3E | `0x14033a7ee` | 25067 |
| 21661 + 0x3C | `0x14033ac9c` | 25067 |
| 21665 + 0x3D | `0x14033aedd` | 25067 |
| 21666 + 0x3D | `0x14033af7d` | 25067 |
| 21687 + 0x35 | `0x14033bcd5` | 25067 |
| 21689 + 0x35 | `0x14033bde5` | 25067 |
| 21690 + 0x3D | `0x14033be7d` | 25067 |
| 21691 + 0x3D | `0x14033bf3d` | 25067 |

## Conditional alias-fill candidates (Steam 1.7.104, 2026-12-21)

`TESQuest::FillAliases` (25048, `0x1403d3d10`) calls `TESQuest::sub_25063` (25063, `0x1403d5ef0`) per
`BGSRefAlias`. For fill type `0` (conditional / closest-match / in-loaded-area) it does not scan
`ProcessLists`; it walks loaded cells (`TES+0xC0` interior via `25105` `0x1403db3d0`, exterior grid
`TES+0x78` via `25114` `0x1403dbcf0` and sky cell), and unless `flags & 0x20` (in loaded area) all
interior cells (`TESDataHandler+0xD10` via `25105`), worldspaces (`25116` -> `25112`/`25115`), and
unloaded location special refs (`25117` -> `0x1403dd210`, ESM persistent refs only). Fill type `7`
(linked-ref children) also feeds each child through the same visitor at `0x1403d6a19`.

Every live-reference scanner calls `25160` (`0x1403deaf0`, `uint32_t(void* visitor, TESObjectREFR* candidate)`,
returning `BSContainer::ForEachResult`: `1` continue, `0` time-slice stop). `25160` explicitly checks
`candidate && candidate != g_thePlayer && !(candidate->formFlags & 0x20) && !(candidate->inGameFormFlags & 1)`
before running `TESCondition_IsTrueParams` and appending to the candidate array; when `candidate == g_thePlayer`
it returns `1` without touching the array or timer. A guest player's copy is an `Actor` in the cell with
`candidate != g_thePlayer`, so `WIDragonKilled` (`0x50CE3`) cast it into `WIDragonKilledScene` (`0x50CE6`).
`Hooks::AliasCandidate` (`Detour<25160>`) returns `1` when `AliasFillCandidate` rejects a player copy
(`ActorCopies::PlayerCopy`). Forced (type `1`), story-event (type `3`), external (type `5`), unique-actor
(type `6`), and `ForceRefIntoAlias` (25052) never call `25160`.
