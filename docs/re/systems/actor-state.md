# Actor state beside the graph (2026-11-18)

Who writes each bit of `ActorState` (flags1 at `Actor+0xC8`, flags2 at `+0xCC`), and so where a copy gets it
(one-simulator.md, piece 2). Read in IDA 1.7.104 unless marked.

## What an action writes (39004, `coop_ApplyActionGraphEffects`)

Run by `PerformAction` 38949 and `ForceAction` 38953 after the graph took (or refused) the action's event. A copy
on its owner's stream plays no action, so none of this happens on it by itself.

- **Attack state** (flags1 bits 28-31): only its start. 1 (draw), 6 (bash, attack data flag 2), 8 (bow/crossbow,
  weapon types 7 and 9); `0xA -> 0xB` for one event; the `pa_Kill` actions 1.
- **Sneak** (37951 `Actor::SetSneaking`): graph int `iIsInSneak`, the perk entry 69 spell on entering, flags1 bit 9.
- **Sit state** (flags1 bits 14-17) by event: 2, 3 (`HorseEnterInstant`), 4 (`chairExitStart`), 6, 8.
- **Block** (flags2 `wantBlocking` 0x100): set by action 45 (`kActionLeftAttack`) with the block-start event,
  cleared by 47 (`kActionLeftRelease`). No graph handler writes it.
- **Recoil** (flags2 0x400 / 0x800) on the recoil events.
- **Sprint** (65/66): 37948 sets one graph bool and nothing else, so the stream carries it.
- **Moves and turns** (97-105): one graph int each.
- **A kill move** (`pa_Kill...`, strnicmp): 38613 on the actor (no killer) and on its target (killer: the actor).

## What a copy's own graph handlers write

They run on the events a streamed copy's graph raises (graph-input-stream.md):

- attack state after its start: `weaponSwing` 42810 -> 2, `HitFrame` 42828 -> 3 (only from 2), `AttackWinStart`
  42812 -> 4 (13 for bow states), `AttackWinEnd` 42813 -> 5 (14), `attackStop` 42814 -> 0
- recoil cleared: `recoilStop` 42815
- sit state's ends (42868, 42881, 42835), knock state (42879, 42880), weapon state 3/0 (42824, 42825)

## A kill move (38613, 38614)

`Character::EnterKillMove` 38613 sets `kIsInKillMove` (0x4000 at `+0x204`), starts a deferred kill and stores its
killer's handle at `+0x108` (`Actor::killerHandle`). Its only caller in 1.7.104 is 39004 (xrefs): no graph handler
enters a kill move. `EndKillMove` 38614 clears the flag and kills an actor with a recorded killer.

`KillImpl` 37896 records the killer of any death, and `Actor::Resurrect` 37321 leaves it. A player whom the other player
had killed, back on its feet, then died at the end of its own next kill move (2026-12-22): 38614 runs on the attacker
too. A revival clears the handle (`KeepKiller`, asked by the revival callbacks). Skyrim alone never revives its player.

## Flying, and a kill in the air

Read in IDA 1.7.104.

- Fly state (flags1 bits 18-20) is written by `Actor::SetFlyState` 37947. Leaving 0 starts a non-scripted deferred
  kill (38616) and coming back to 0 ends it (38618), as `FlightLandEndHandler` 42848 does on landing.
- So `Actor.Kill` on a flying dragon only counts: `KillImpl` 37896 sees the hold (38619) and returns through
  `DeferKill` 38617. The dragon keeps its health and dies when it lands. Where it cannot land, it never dies.
- Take-off asks `Actor::IsAllowedToFly` 37220: a race that flies, `allowFlying` (flags2 0x1000) set, `flightBlocked`
  (0x200) clear. A loaded actor's orbit (28887), patrol (28922) and combat flight (48854) all ask it. An unloaded
  actor's orbit (28890) does not.
- `allowFlying` is set as the actor is made (37972). After that only `SetAllowFlying` changes it (console 22656, Papyrus
  54744 and 54745). The console form needs no 3D, so an actor placed disabled can be grounded before its AI runs.
- As the hold ends, `ActorProcess::EndDeferredKill` 40036 queues the counted kill for `g_thePlayer`, whoever dealt it
  ([kill moves](kill-moves.md)). On the host that names the host's player for a dragon a guest killed in the air.

## So: one writer per bit

```text
the record's ActorState part     sneak, life states but dying/dead, wantBlocking,
(ActorStateService)              drawn hands; a kill move for a copy made mid-move
its owner's flags, with each     everything else: attack state's and sit state's start, recoil, and
action on its stream and each    the bits not read yet (movement 0-8, swimming, fly state, staggered,
sync point (FromSnapshot)        allowFlying...), as before the record
the copy's own handlers          the rest of attack, sit and recoil; knock; weapon draw 3/0
the copy's own body              knock state, weapon transition (kept from snapshots)
```

Only the bits read here moved to the part. The others still come with their owner's flags as they always did: who
writes them on a copy is not read (an audit on 2026-11-18 caught a first version that dropped them from actions).

`sync/animation/ActorStateRules.h` holds the masks; UnitTests `[actor-state]` checks they never overlap.

- A part is applied when the copy's stream playback reaches the owner's frame it was read at, so it never runs ahead
  of the graph it goes with. Off its stream, at once.
- Attack state stays on the stream: a part arriving out of order with the handlers would rewind a swing (a late 1
  over 2, and `HitFrame` 42828's "only from 2" fails). Death stays there too, with its death clip.
- Two copies of one pair enter their kill move at the action on the stream, both in one frame
  (`ReplayState::EntersKillMove`): entered from each one's own part they were two frames apart (`host-kill-move`,
  2026-11-18, each copy has its own playback clock). The part enters one only for a copy that missed the action.
- A kill move's end is the copy's own `KillMoveEnd` (42871) while its pair plays (in an instance 32808, or
  `bIsSynced`). A copy still in one its owner left, with no pair playing, is taken out: its killer handle cleared
  first, then 38614, which queues its kill only with a killer (read in IDA).
- Hands: the owner declares them once settled (drawn or sheathed), never while dead or dying (its hands drop with its
  death, which its copies play later). A copy that shows the other one is put right (`ShowWeaponDrawn` on its
  stream, else `SetWeaponDrawnEx`), and is looked at again until its hands settle as its owner's: 37279
  (`DrawWeaponMagicHands`) leaves weapon state 1 (or 4) when its action is refused and 2 (or 5) when taken, never 3
  (read in IDA), so a refused draw is tried again every 0.25 s (`kHandsRetry`). This replaced a 0.25 s poll.
- Cost of the owner's read (flags, weapon state, name per owned actor, each frame), measured 2026-11-18 with about 80
  wolves on the host: 152 us a frame mean (597 max), of 6 ms of our update; 13 us on the guest.

## Names and factions

Their own parts (rare changes; one part would resend them with every crouch).

- **Name:** the owner reads each of its actors' `GetDisplayFullName` (19781) after each frame. That covers what raises
  nothing: SKSE's `SetDisplayName` (ExtraTextDisplayData written past the alias hooks) and `SetName` on a player's
  base (names.md). A quest alias on the host (24011, 24012) renaming an actor another game owns is sent to that owner
  (`NotifyActorName`), whose part carries it on. The event carries the name as the call left it: by the time it is
  handled, a copy shows its owner's name again.
- **Factions:** declared on `FactionEvents`' hooks (37686, 37688, 37677, 37381, 54735); a copy takes them when they
  arrive and again when its 3D is in.

## A copy's swing target (38603, 38608, 47272)

`HitFrameHandler` 42828 -> 38603 -> `Actor_GetTarget` 38608:

- `ExtraForcedTarget` (0x9D, read by 12037) wins only while `IsInCombat` (38562) is false, and skips cone and reach:
  `DealDamage` at any distance. A copy's `IsInCombat` there is its own answer (false), so a forced target on a copy
  would hit whatever it names. Not used.
- Else `Actor_PickSwingTarget` 47272 with `GetAttackReach` 38538: with `currentCombatTarget` (`+0x104`) set, only that
  actor, in the swing cone (47297) and within reach after both bodies (47273), or none. With none, the nearest live
  actor in the cone, the player included. This holds for the player's own swing too: a wolf that fights them and stands
  in the cone takes the blow, even when somebody else stands nearer.
- 38603's second chance (`CalculateCurrentHitTargetForWeaponSwing` 38628) keeps a target for an NPC only if it is its
  `+0x104`.

A copy's `+0x104` is its owner's combat target: since 2026-11-25 its own controller's target, set from the owner's
(`CopyCombatGroups::Hold`, `SetTarget` 33235), which 37273 keeps; before, written directly and kept past 37273 by a
hook. A fighting copy's `IsInCombat` is now true, so a forced target no longer wins over its combat target, as for
any NPC. So by the code, an NPC copy's swing lands only on its owner's
target, within reach on the game where it lands. Measured on the duo (2026-11-18): the host's wolf fighting the guest's
copy, the host's player staged in front of it and nearer (gap -37 against the guest's farther place): on the guest the
wolf copy's `+0x104` read the guest's player and 47272 picked the guest. The 2026-11-06 reading of the nearest
(combat-targets.md) did not come back; bugs.md's "An NPC copy's swing picks the nearest" closed.

## What a copy's start leaves out (2026-11-22, piece D step 0)

Read in IDA 1.7.104 unless marked.

- **The draw's end writes Drawn, nothing else does.** `RightHandWeaponDrawHandler` 42824 (`weaponDraw`): each hand's
  weapon 3D to its hand node (Actor vfunc 0xB4, 37374 -> 38000 reparents sheath <-> hand), then ActorState vfunc 0x15
  (Character override 38821: iMagicEquipped, iLeft/iRightHandType graph ints; base 38979 writes weapon state 3).
  The sheathe's end is 37169 (42825's body), the same with 0. 38979 skips the write while the opposite request is
  pending (4 for a draw, 1 for a sheathe). 37279 (`DrawWeaponMagicHands`) leaves 2 when its draw action is taken.
- **So a copy at 2 waits for a `weaponDraw` its graph must raise.** Measured on `late-join-client` (2026-11-22, 3
  of 4 failed): the host player's copy is put up off its stream ("hands up ... (weapon state 0)": 37279 takes the draw,
  2), its stream's sync point restores its graph 60-500 ms later, and it stays at 2 with the sword in its hand slot
  against its owner's 3. Inferred, not traced: the restore (58373) displaces the draw clip before its `weaponDraw`
  reaches 42824 (the log's "events dropped" counts the queue, unnamed). `PutsHandsRight` then waited on `IsAnimating`
  for good. `Actor::ShowWeaponDrawn` (42824 / 37169 called directly) settles any state.
- **Sit state comes with the spawn's graph state and with each sync point (2026-12-06).** The actor flag words
  travel in the spawn's snapshot: `LoadAnimationGraphState` (or `LoadGraphStateFlags`, AnimationSystem, when the
  stream started first) takes the owner's flags1 except the part bits and flags2 except the weapon bits (read in our
  code). That snapshot is read when the host announces the actor, which can be before it sits: at a cell's load an NPC
  enters its chair instantly (`IdleChairEnterInstant`; `ChairEnterHandler` 42831 sets 3, read in IDA) in its first
  graph updates, and its copy's stream begins at a later sync point, so the copy never replays that enter. Measured
  (`seated-owner-copy-sits`, 2026-12-06): Embry announced at 40.013, his copy's stream from update 3, seated graph,
  sit state 0 against 3. So `GraphSyncPoint::Sit` carries the owner's sit state at the point's update and the copy
  takes it with the point (`IGraphTarget::LoadPoint`): the graph it loads and its sit flag are of one moment. No
  furniture handle: only `AIProcess::SetSitSleepState` 39912 stores it (middle-high +0x208), and a copy runs no AI.
- **Hand slots by equip slot.** `ActorEquipManager::EquipObject` 38894 defaults a weapon to RightHand (38911).
  `coop_RealEquip` 38929 keeps the passed slot when 38926 says so (the race's flags bit 30, a weapon, a hand slot
  passed) or when the item's own slot has parents and lacks UseAllParents; else the item's own (a bow's BothHands).
  `ActorProcess::AddEquippedObject` 39192 fills each hand the slot covers. Measured (`rejoined-guest-sees-rider`,
  2026-11-22) for one bow: our repair's RightHand equip of Faendal's Hunting Bow (13985) on his copy left
  `[13985, 13985]`, so the repair is not what leaves the scenarios' `[0, bow]`. Measured 2026-11-23: after a rejoin Faendal's copy is
  at `[0, bow]` at its first repair; the writer is not read (hand-slots.md).
- **A copy's last action** (`ActorExtension::LatestAnimation`) is read by the harness's comparison and the owner's
  resurrect stamp (`HookResurrect`), nothing else in our code: on its stream the graph is its owner's.

## A race switch and a copy's hands (2026-11-28, werewolf-turn-crash)

Read in IDA 1.7.104 unless marked; names in this branch's journal.

```
owner: SetRace (ShiftBack) -> Actor::SwitchRace 37925 (returns at once if race == actor+0x1F8, or dead)
  TESNPC::SetRaceForm 24669 (npc, race): race == npc+0x158 (its race) -> false, nothing done; else sets it -> true
  true -> the actor's part: equip flag 36, ActorState::ResetForResurrect 38989 (flags1 = 0; flags2 & 0xFFFF9008 | 0x1008:
          weapon state 0, sheathed), StopInteractingQuick, vfunc +0x728
  either way: actor+0x1F8 = npc+0x158, RecomputeActorValueDamagedFlags 38480, vfunc +0x8C0 (keepOriginal false; not
          named), CastPermanentMagic 38753, UpdateMagicAndRegen 38785
  -> a new graph (measured: its stream restarts, copies wait for a sync point); TESSwitchRaceCompleteEvent -> RespawnRequest
copy (guest): NotifyRespawn with looks -> ApplyActorLooks: FormState::Load puts the race in its NPC first, then SwitchRace
  -> 24669 false: no 38989, weapon state kept. That trace saw GraphDeleting.
     A private base can leave the old graph attached (see the 2026-12-20 reading below).
```

- Read 2026-12-11: vfunc +0x8C0 is `Actor::InitValues` (vfunc 0x118, CommonLib's name; Actor 37922, the player's
  40490 calls it first). Its base part (24723) works the NPC's values out again only for an auto-calc NPC
  (`IsAutoCalc`, vfunc 0x3E) with a race and a class (24765): skills from the race's boosts and the class, health,
  magicka and stamina from the race's starting values plus the NPC's offsets. Then 38478 and
  `ResetActorValueCaches`. With `keepOriginal` set, none of this runs.
- So a copy's state is never reset by its own race switch; its record and stream put it right. Its weapon state stays
  what the old race's graph left (a werewolf's 3) until then.
- Measured (`host-beast-form-stays-host`, 2026-11-28, 2 of 3 failed on dev `24ef56113`): the owner's hands-down record
  reached the guest before the looks, while its copy was still the werewolf and off its stream (waiting for the new
  graph's sync point). `ActorStateService` played `SetWeaponDrawnEx(false)` on the werewolf's graph: a Sheath action
  (`46BAF`, `WeapUnEquip`), the copy's latest action, which its owner never played (its own latest stays
  `IdleWerewolfTransformation`). Inferred, not traced on the copy: a beast's graph draws again after a sheathe (the
  owner's trace shows `weaponSheathe`, `weaponDraw` at once), so the copy read 0 (the record done), then 3, and its
  race switch kept 3 (its end state 3 measured). End comparison: weapon
  state 3 against 0, action `46BAF` against `13002`. A passing run took the same forced sheathe but its graph was
  rebuilt before the redraw.
- Fix: a copy with no point loaded into its graph yet (`GraphStreams::AwaitingPoint`: not held in a pair; a queued
  point, or one its old graph dropped as another project's, still waits) takes no hands action and stays due; on its stream it gets `ShowWeaponDrawn` (GameTests "A copy whose owner turns back from a
  werewolf plays no sheathe of its own"). A copy not yet fed by its stream (a fresh spawn) is unchanged.

## A private base and the old skeleton (Steam 1.7.104, 2026-12-20)

The [transformation observations](actor-ai-and-copies.md#a-vampire-lord-lands-on-the-first-sneak-press-steam-17104-2026-12-20)
showed the old human animation graph still attached to a copy with the new race and body garment.
A point from another animation project cannot be replayed on this graph.

- `ActorCopies::SetAppearance` creates a private NPC with the requested race already installed. In
  `Actor::SwitchRace` (37925), `TESNPC::SetRaceForm` (24669) compares the requested race to the NPC's
  race at +0x158 and returns false. This skips the call to `SetEquipFlag(process, 0x24)` at 0x1406ADA9B.
  The actor's race pointer still changes at 0x1406ADB1C. The value refresh at vfunc +0x8C0 (37922)
  recomputes values and resets caches.
- `SetEquipFlag` (39907) ORs a byte into middle-high +0x311. The reader (39911) returns zero when
  there is no middle-high data. `AIProcess::Update3DModel_Impl` (39395) waits for queued work and
  takes the full replacement path for bit 0x20. It clears the reference's 3D at 0x1406F681D
  (`TESObjectREFR::Set3DLocked(0)` -> `Actor::Set3D(0)` 37178 -> `TESObjectREFR::sub_19730` ->
  `Actor::DetachHavok` 37307, removing the layer-30 capsule and layer-8 biped bodies from `bhkWorld`
  and clearing `loadedData->flags &= ~1`), reloads 3D via `a2->Load3D(0)` at 0x1406F682A, and
  asks its cell to attach 3D again at 0x1406F6862 (`TESObjectCELL::AttachReference3D` 19413).
  `PlayerCharacter::Load3D` (40458, 0x140747949) calls `InitHavok` itself, so `0x14` keeps Havok,
  whereas `Actor::Load3D` (37177, 0x1406713E0) never calls `InitHavok` on an NPC copy — leaving a
  copy in an interior cell (`Character::UpdateCellAttachment` 37352 returns immediately on interior
  cells) permanently detached from `bhkWorld` (arrows/shouts pass through, ragdolls freeze
  `in_world: false`) if only `0x24` is requested.
- Setting bit `0x10` as well (`0x34`, matching `papyrus::Actor::SetRace` 54758 which adds `0x17`
  over `SwitchRace`'s `0x24`) causes `Update3DModel_Impl` at 0x1406F6AC0 to run
  `TESObjectREFR::SetScale(a2, refScale * 0.01f)` (19665, 0x1402E6F80) after the new 3D attaches.
  Because `refScale` is unchanged, `SetScale` skips `AddChange(16)`, destroys the old race's
  controller (`Actor::Func168_37306` at vfunc +0x540), and calls `Actor::InitHavok` (37308 ->
  `Character::sub_37171` -> `Actor::MoveHavok` 37551), rebuilding the race-sized capsule and
  reattaching both capsule (layer 30) and biped bodies (layer 8) to `bhkWorld`. `Actor::DoReset3D`
  (40255) uses `0x17` on the immediate path and does not request bit `0x20`.

## A copy's sheathe (2026-12-06, dialogue-refused-start)

Read in IDA 1.7.104 (commented there): `Actor::DrawWeaponMagicHands` 37279 keeps the weapon state in `actorState1`
bits 5-7. A sheathe from 3 runs `ActionSheath` (default object +576) through `TESActionData` 41557: taken, 5; refused, 4.
A draw from 0 runs `ActionDraw` (+568): taken, 2; refused, 1. A request the other way first undoes a pending one (4 -> 3,
1 -> 0).

Measured (MCP trace `20261206-144826-mcp-lydia2`, `startcombat` then `stopcombat` on Lydia):

```text
host:  WeapEquip taken (2) ... weaponDraw (3) ... stopcombat: Unequip taken (5) ... weaponSheathe (0)
guest: WeapEquip from the stream ... its own weaponDraw (3) ... Unequip from the stream ... its own weaponSheathe (0)
       about 200 ms behind; never 2 or 5 (its actions come from the stream, not 37279)
```

- So through a sheathe (about 1 s) the owner reads 5 and its copy 3, then the owner 0 and the copy 3 for the copy's
  lag. The harness's desync check keys on the field, not its values, so a check started at `stopcombat` saw
  `weapon_state` apart in every sample: `dialogue-refused-start` failed 3 of 4 runs with "host 0 vs copy 3", checking
  as it removed the foe right after `stopcombat`. It now waits for both games to read Sheathed first.
- A sheathe asked during the draw: the draw's end showed 3 for one frame, then 4 for about 46 frames until `Unequip` was
  taken. The owner's per-frame read (`ActorStateService::ReadPart`) takes only 3 and 0 as settled, so it did not
  declare those hands up; the copy followed from its stream anyway. Not seen to leave a copy wrong.

### A pending draw or sheathe asked again (2026-12-11, IDA 1.7.104, read)

- In 37279 a draw asked at 2 or 3 does nothing, and at 0, 1 or 5 runs `ActionDraw`: a pending draw (1) asked again
  is tried again (`0x140675997`). A sheathe asked at 5 or 0 does nothing, and at 2, 3 or 4 runs `ActionSheath`
  (`0x140675AB9`). A request the other way while one is pending only undoes it (1 -> 0, 4 -> 3) and plays nothing.
- 37279 never retries by itself. `AIProcess::UpdateHighProcessAI` 39637 asks again (vfunc 0xA6, `0x140705C20` and
  `0x14070601F`) on each high-process pass of a non-player while the weapon state is not the one it wants. An actor
  whose AI does not run keeps a 1 or a 4 until something asks again.

## Death's graph and speech flags (2026-12-11, IDA 1.7.104, read)

- `flags2` (`Actor`+0x204 on 1.7.104) `SHOULD_ANIM_GRAPH_UPDATE` (0x100): `Actor::KillImpl` 37896 clears it on one
  of its ragdoll branches (`0x1406AB42A`), not on every path. Set by `Actor::StopInteractingQuick` 38697 on every
  call (`0x1406D2A70`), `MoveToHigh` 37621, `MoveToLow` 37622, `AIProcess::SetSitSleepState` 39912 (state 7),
  `Actor::InitiateGetUpPackage` 37569, 37171 (when not in a ragdoll state) and `ReanimateEffect::Start` 34750 (a
  search for an `or` of 0x100 into `+0x204`; a write through a register was not searched).
- `CAN_SPEAK` (0x2000): `Character::UpdateAI` 37347 works it out on every run (`0x140679E64`): set when the actor is
  not paralyzed, not dead (vfunc 0x99), knock state 0 and life state not 3 (unconscious); else cleared. The
  player's update (40748) runs 37347 too (`0x1407602DD`, unless the camera is in one state).
- `Actor::Resurrect` 37321 writes neither flag, and does not look at the answer of the graph's reset action
  (`0x140678643`).

## Copies and value readback in the rewrite

Compare a restored current value with tolerance for the magnitudes of the permanent and
temporary modifiers. A small remaining value may result from subtracting two large numbers.
Stop after the first readback. A registration change or a value callback (38470) wakes that
copy. If Skyrim refuses a write without a callback, the next owner report or registration change
will retry it. The actor remains available to graph playback while a stat differs.

## Actor alpha (`MiddleProcess::alphaMult`, 2026-12-01)

Read in IDA on 1.7.104 (journaled in `agent-third-party-natives.tsv`, plus `40098` in `agent-shout-kill-crash.tsv`),
and inspected in IDA on 1.6.1170 (`docs/re/journal/` tracks `1.7.104/` only):

- `MiddleProcess::alphaMult` sits at `+0x2C8` on both 1.7.104 and 1.6.1170 (`ActorProcess::SetAlpha` 39961,
  `ActorProcess::GetAlpha` 39960), initialized to `1.0f` when middle-high process data is constructed (40098).
- Values `> 1.5f` are **not** clamped to `1.0f`: `papyrus::Actor::SetAlpha(afTargetAlpha, abFade)` (54746) and console
  `GameFunc::handler::SetActorAlpha` (22391) encode `!abFade` (instant snap, default `abFade = false`) as
  `clamp(afTargetAlpha, 0.0, 1.0) + 2.0f`. Thus `2.25` means `0.25` opacity applied immediately without fading.
- `Actor::UpdateAlpha` (38721) reads `alphaMult` via 39960; if `> 1.5f`, subtracts `2.0f`, multiplies by invisibility
  and `ActorProcess::GetHighAlpha` (39458), re-adds `2.0f`, and calls `Actor::SetAlpha` (38722, vtable `+0x708`),
  which writes `ActorProcess::SetFadeAlpha` (39611) and `BSFadeNode+0x100` (`unk100`).
- `BSFadeNode::OnVisible` (105485) → `BSFadeNode::UpdateFade` (105486) checks `fadeNode+0x100`: if `> 1.5f`, it snaps
  `currentFade` (`+0x130`) and `unk140` (`+0x140`) immediately to `a2 - 2.0f`; otherwise it lerps toward `a2`.
  `ShaderReferenceEffect::Update` (34913) also reads `alphaMult` via `Actor::GetAlphaMult` (38724) and subtracts
  `2.0f` when `> 1.9f`.
- Therefore a copy showing `1.0` against an owner's `2.25` (measured on GTS QASmoke resident NPC Eurydice) is a real
  visual difference (opaque vs 0.25 alpha). `ActorStatePart` carries `Alpha` and applies it to copies via 39961 and
  `Actor::UpdateAlpha` (38721), keeping the record pending while `middleProcess` is null (`ActorStateFields::HasAlpha`).
