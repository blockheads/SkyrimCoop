# Ownership: proof to act

The plan (2026-12-07), written to be implemented one PR at a time by an agent that follows it literally. Built and
proven: the lease for kill moves, and both tokens made by the bridge (phases 1 and 2) (GameTests `[kill-move]`, the duo's `kill-moves-cross`,
`kill-move-drops-at-blow`, `kill-moves-by-weapon`). Built, GameTests only so far: rides on the lease (phase 4).
Everything else here is not built.

The numbers and tables come from two inventories read by agents, not re-checked line by line:
[`ownership-inventory-sync.md`](ownership-inventory-sync.md) (every port method and check site in `Code/sync`) and
[`ownership-inventory-engine.md`](ownership-inventory-engine.md) (every `IsCopy()` / `IsLocal()` in `Code/engine`).
Each PR re-reads its own rows before changing them.

## The rule

Code that acts on an actor takes proof of which side of it this game has. The proof is made where it is used, by one
maker, and never kept.

```
make (the bridge: it reads the engine's flag)
  bridge.Own(formId)   -> optional<OwnedActor>    this game simulates it (also with no session)
  bridge.Copy(formId)  -> optional<CopyActor>     another game's: this game only shows it

use
  owner's acts:  bridge.ActorPerformPlainly(const OwnedActor&, ...)   cannot be called for a copy
  copy's acts:   bridge.SetActorHidden(const CopyActor&, ...)         cannot be called for an owner
  reads, and acts right for both:  by form id, as today
```

What this buys, plainly: a wrong-side call stops compiling, and the 10 acting calls that test nothing today get a test.
It does not shrink the code: of 122 ownership tests in `Code/sync`, 37 become a `Own()` / `Copy()` call, 10 are the
places ownership changes, and 75 route data and stay.

## Decisions (made; do not reopen in a PR)

1. **The engine's flag is the truth for a token.** `ActorExtension::IsCopy()` is one bit, `IsLocal()` is its
   negation, and every write comes from `Code/sync/characters` through `SetActorCopy` (7 callers) or from
   `Actor::Create`. The components (`LocalComponent`, `RemoteComponent`) keep routing data. Why not the components: a
   held copy has neither and no session id but is acted on, and a spawning copy is acted on about 15 times before its
   `RemoteComponent` exists (`CharacterServiceSpawn.cpp:142` to `:207`).
2. **A token holds a form id only.** `OwnedActor::SessionId()` goes; `HoldService::Ask` looks the session id up.
3. **Owned means "not a copy"**, with or without a session: an offline actor is owned, as `IsLocal()` says today.
   Nothing may start to require a session where it did not.
4. **The maker is the bridge**: two non-virtual methods on `IActorIdentity` (`Own`, `Copy`), built on its
   `ActorExists` and `IsActorCopy`. `HoldService::Own` goes.
5. **Sites that ask both the flag and a component** (a reused form id: `CharacterService.cpp:211`, `:407+410`,
   `:511+521`, `ActorStateService.cpp:91+108`) keep both tests. The component test is routing.
6. **EITHER and READ methods stay on form ids.** So does `DeleteActor` on an actor in no session.
7. **An acting call that made no test before**: its caller makes the token and skips the call with a `spdlog::debug`
   line when there is none. That is a behaviour change: each is listed in its phase and needs its feature's flows green.
8. **Hooks that weigh two actors or a rule's input stay as they are** (listed in phase 5).
9. **Bodies get the token, not the lease.** Their protocol (`BodyAuthority`, Fiedler's numbers) does not change; the
   proof sits where a holder publishes its state, not on the bridge (phase 6).

10. **Ownership changes hands only when a guest's game must answer at once** (the user, 2026-12-08). The host owns
    every NPC and the world, always. A guest's game simulates something of the host's only where a round trip to the
    host cannot be waited for: a kill move (the pair starts on the press), a ride (its player's controls drive the horse
    every frame), a body it pushes or carries (it moves this frame). Everything else is a request: the guest asks, the
    host decides and does it, and the thing stays the host's. "Who is using this" on the host (a follower's trade, a
    seat, a chair) is a host rule, not a hold: `Hold` is not a mutex. A new hold needs that reason shown in play.

## The two protocols behind the one rule

```
actors: a lease (HoldService::Ask, HostHolds)      bodies: touch and number (BodyAuthority)
  ask the host, begin at once                             take at the touch, no message of its own
  pending -> held | refused                               AuthSeq / GrabSeq ride the body's own stream
  refused: undo what began                                the newer number wins, the loser is corrected
  one action, seconds, a handful at once                  hundreds of bodies, spreading by contact
  given back by letting the lease go                      given back by coming to rest
```

An actor cannot be taken silently (its AI and scripts are the host's; a take is `CharacterService::TakeOwnership`), so
the host answers. A body cannot wait a round trip, so its claim rides its state.

## Every PR, the same way

1. Read this phase's rows in the inventory and each method's callers again (`grep -rn "MethodName(" Code`), the
   engine's too: the sync inventory read only `Code/sync` callers.
2. Change the port's signature, its two implementations (`Code/hooks/Bridges/`, `Code/tests/games/Fake*.cpp`), then
   each caller. A caller makes its token on the line before the call:
   ```cpp
   if (const auto cCopy = m_actorBridge.Copy(cFormId))
       m_actorBridge.SetActorHidden(*cCopy, true);
   ```
   A test the caller already made with `IsActorCopy` on the same form id becomes that `Copy()` / `Own()`.
3. No token as a struct member, a container element, a lambda capture that outlives the frame, or a function's return
   value other than the maker's.
4. No behaviour change beyond decision 7. If a caller holds the wrong side (an owned actor reaches a COPY method), stop:
   the class in the inventory is wrong. Mark the method EITHER in the inventory, leave it on form ids, say so in the PR.
5. Build and run, in this order, `-j8`: `GameTests`, `UnitTests`, `HostAuthorityTests`, then
   `scripts/xmake-msvc.sh build -j8 SkyrimCoopPlugin`, then `scripts/check.sh`.
6. The duo: `scripts/coop_test.py affected` names the scenarios; run those. No full suite.
7. Update the inventory's rows (done / EITHER) and `docs/progress.md`. Leave it uncommitted for review unless told.

Stop and ask when: a method has callers on both sides; a flow fails and the cause is not the missing token; a
conversion needs a token kept across frames; a hook in phase 5 is not in its "yes" list.

## Phases

### 1. Land what is built
`OwnedActor`, `Hold`, `KillMoveService` on them (this branch). Nothing to do but ship.

### 2. The tokens, finished (done 2026-12-07)
As written below, with one change: the test is a GameTests flow (`[ownership]` in `pair_hold_flows.cpp`), since
`IActorIdentity` has no fake outside GameTests.

- `Code/sync/core/ActorProof.h` becomes `ActorProof.h`: `OwnedActor` and `CopyActor`, each a form id, private
  constructor, `friend class IActorIdentity`.
- `IActorIdentity`: `[[nodiscard]] std::optional<OwnedActor> Own(uint32_t) const noexcept` and `Copy(...)`, non-virtual,
  from `ActorExists` and `IsActorCopy`.
- `HoldService::Own` goes; `Ask` takes `const OwnedActor&` and finds the session id (`Utils::GetSessionIdByFormId`),
  returning an ended lease when there is none.
- `KillMoveService` and `IActorCombat`'s two converted methods follow.
- Tests: a `UnitTests` case beside the header (owned, copy, missing actor, a held copy is a copy); `[kill-move]` green.

### 3. The ports, a feature a PR (103 acting methods: 73 COPY, 10 OWNED, 14 EITHER, 6 UNSURE)
In this order; each row is one PR. "Adds a test" lists decision 7's sites.

| PR | Port | Converts | Adds a test at |
|---|---|---|---|
| 3a | `IActorCombat` | the 6 OWNED left, 3 COPY | none |
| 3b | `IActorSpeech`, `IDialogueBridge` | 3 COPY | `GuestDialogue.cpp:105,138,176,178` |
| 3c | `IActorMovement`, `IActorAnimation` | 4 COPY | none |
| 3d | `IActorState` | 8 COPY | `ActorValueService.cpp:416` (a held blow, applied frames after its test) |
| 3e | `IActorMagic` | 8 COPY | `MagicService.cpp:127-179`, `:230-238`, `:422-437`, `EffectVisualsService.cpp:225` |
| 3f | `ICrimeBridge`, `IActorItems` | 4 COPY | `CrimeService.cpp:44,50,65,71` |
| 3g | `IAnimationBody` | 13 COPY; `YieldPair` takes both | none |
| 3h | `IActorIdentity` | 24 COPY, 1 OWNED | `CharacterServiceLooks.cpp:84`, `CharacterServicePlacement.cpp:168,176`, `CharacterServiceSpawn.cpp:247` |
| 3i | `IPlayerBridge`, `IHostEngine` | 6 COPY, 1 OWNED | `DeathService.cpp:248` |

- 3e first settles `MagicService::ApplyCast`: it is a record applier and `CopyRecords::OnSessionId` runs appliers for
  an owned actor too (`CharacterServiceSpawn.cpp:482`). Read which side reaches it; if both, those methods are EITHER.
- 3h: in `OnCharacterSpawn` the copy exists from `SetActorCopy(true)` at `:142`; make the token once there and use it
  to `:207`. `SetupActorFaceGen` and `PaintFace` (`:105`, `:107`) run before it: move `SetActorCopy` above them only if
  the read of both shows no dependence on the flag; else they stay on form ids.
- The 6 UNSURE: `PayCrimeGoldToAllFactions`, `SetActorInventory` and `IActorMagic::ActorEquipShout` have no sync
  caller. Grep `Code/engine` and `Code/harness`; with no caller anywhere, delete them in their port's PR.
  `ActorEndMountPair`, `OpenFollowerInventory`, `RunConsoleOnTarget`: leave on form ids.
- Not in phase 3: `IFormBridge` (16 acting methods, where items' acting calls live). Its own PR after 3i, by the same
  recipe, once its methods are classified (the inventory skipped it).

### 4. Mounts on `Hold` (built 2026-12-07, second try)
One ownership pattern for both kinds: `Hold` is the guard over a claim (asked, held, refused, given back, or ended by
the host), and a feature keeps one per action. The first try stopped on five ways a ride did not fit; each became a
general change to `Hold` or the host's claim rules, with no new message or field:

```
HoldService::Ask(kind, owned actor, tick, targets) -> Hold   claims exactly targets (a kill move names its
                                                                   attacker, locked; a ride its horse alone)
HoldService::Adopt(kind, owned actor) -> Hold                   a grant this game did not ask for (handed the reins)
lease.GetState() / Refusal() / Taken()                           as before
lease.AskAgain()                                                  the same ask, same tick (a get-on the engine retried)
drop the lease                                                    give its members back (as before)
std::move(lease).Return(before)                                   the same, the feature's message sent first
std::move(lease).Forget()                                         the host ended the hold: nothing sent
```

- Ticks: a ride's claim carries its get-on's tick (was 0); `HostHolds::PassOn` keeps the claim's tick (was 0).
- The host's "same claim again" matches by tick too: a retried get-on (37905 again, `mounts.md`) asks again with its
  own tick (`AskAgain`) and the host tells the other games again (`NotifyMount`), which relinks the rider's copy taken
  off between tries; a new ride (a new tick) while the last is still held or going back is refused (`kHeld`). The
  first build deleted the re-ask, and the duo's `party-buys-horse-host` failed on it.
- A lease whose member the host passed to another game's claim ends (a driver handing over).
- `MountService` keeps one lease per rider it simulates (`m_rides`: the player and the host's NPC riders), in place of
  `m_riddenMount`, its hand-built `HoldRequest`, its `GiveBack` call and `OnRideRefused`. A refused or ended ride
  leaves at the frame's end (`RunRides`). `m_drivers`, `m_partyMounts`, `m_heldRides`, `m_pendingRides` are not
  ownership and stay. `HoldService::Holds` went; `GiveBack` is private.
- Tests: `[lease]` (exact targets, a re-ask answered, a let-go lease no repeat, `Return(before)`, `Forget`),
  `[mounts][lease]` (back on the horse before it went back; a ride let go before its grant; a retried get-on relinks
  the copy), the handover flows (`Adopt`).
- **Since 2026-12-09** (`hold-parts.md`): a hold is only a lock. `Adopt`, `AskAgain`, `Return`, `Forget`, `Taken`
  and `HostHolds::PassOn` are gone, and so is the re-ask (a retried get-on is the ride's `MountRequest`, which
  the host passes on as `NotifyMount`): a hold never changes holder (a passenger
  gets off with its driver), and dropping the last guard is the one way to let go. A taken member changes games in
  `HoldService::Move`, on every game alike. What a holder does to a held actor is the actor's event, not the hold's:
  the host passes it on from the holder alone (`HostRouter`'s `FromHolder`; a kill move's `ActorKillRequest`).

### 5. The engine's hooks (97 tests in 38 files: 34 branch, 25 in bridges, 21 gate a copy, 14 a rule's input)
After the hook migration (the `Detour` work) has landed. Built in the form decided below (copy logic in one place) for
`EquipManager.cpp`, detection, `ActorHooks/Combat.cpp` and Stagger. The tokens (`ActorTokens.h`) are the engine's own, since they hold the actor.

- The 25 bridge tests go with phase 3: a method taking a token needs none.
- **Split** (the inventory's "yes"): `EquipManager.cpp`, `CopyAiState.cpp`, `Combat/CopyCombatGroups.cpp`,
  `ReferenceHooks/World.cpp`, `ActorHooks/Item.cpp`, `ActorHooks/Speech.cpp` (its dead arms at `:34` and `:39` go),
  `Misc/SubtitleManager.cpp`, `Magic/ActorMagicCaster.cpp`, `Magic/MagicTarget.cpp`, `AI/KnockState.cpp`,
  `Effects/InvisibilityEffect.cpp`, 25616 in `Bridges/DialogueBridge.cpp`, 37356 and 37347 in
  `ActorHooks/Movement.cpp`, 39114 and 37570 in `References.cpp`. One file a PR.
- **Leave as they are**: `HookPerformAction` 38949 (the flag is one of five inputs to `ActionRules`), detection 42704
  and the hit path (`HitRules::PartyOf`: two actors), 20123, 42838, 58291, 58292 (the test is "copy or `KillHeld`"),
  `PartyAggro` 47191 and 38606, and all 14 rule inputs (their `UnitTests` take the bool).
- A hook with a "partly" (19790, 37996, 38959): only if the split leaves no shared code duplicated; else leave.
- Each touched hook: its signature against the community name and the disassembly (the repo's rule), in the PR.
- Proof: GameTests cannot see the engine. `scripts/check.sh`, then the duo for the scenarios `affected` names per file.

#### Decided 2026-12-08 (later): copy logic in one place

The user: "we just have copy specific logic in one place, for copies. Then all the feature files never have to worry
about handling copy logic." Why: in the hooks converted to the overload form (#249, #251) the owned side was empty in
most pairs (both of detection's, regeneration, the heal gate). Those hooks held no feature logic; they only said what a
copy is. A copy as the cause (another player's copy's hit) is copy logic too, DoDamage and Stagger included.

```
engine calls 38929 -> Split<38929>::Run (Hooks/Sides.h, one detour per ID)
  Before<Id> hooks, on the plain arguments (no actor; riders together; a guest's copy of the host's world hit)
  SideOf(actor): the one read of the copy flag
    copy     -> Code/hooks/Copy/<topic>.cpp   struct Equip : Hooks::OnCopy<38929>
                                                 static void* Hook(EquipManager*, CopyRef, TESForm*, EquipData*)
    owned    -> CopyCause<Id> in Copy/ (a copy as the call's second Actor*), may refuse
             -> the feature's file             struct Equip : Hooks::OnOwned<38929>
                                                 static void* Hook(EquipManager*, OwnedRef, TESForm*, EquipData*)
    a side with nothing installed -> Skyrim's own
each file: Hooks::Install<Equip>();   a Hook runs Skyrim's own as Real(apThis, aRef.Get(), apItem, apData)
```

- One struct per hook (the user, 2026-12-08): the ID is written once, on its base. `Real` is the base's protected
  static, so only that hook's body runs the engine's function: "it enforces us not to just call multiple different
  hooks within a hook. You should only ever have one call." `Install<T>` checks `T::Hook` against
  `Engine::SignatureOf<Id>` with the actor's `Actor*` replaced by its token: a mismatch, or a copy's Hook on the owned
  side, does not build. A hook not split by side derives `Hooks::Detour<Id>` and takes the engine's own signature.
- `Code/hooks/Copy/` (equipment, stealth, values, hits): every Hook takes a `CopyRef` and never reads the flag. A
  hook whose actor is not an argument (detection 42704: the witness is in `ActorKnowledge`) is a `Detour` there that
  makes the token once (`SideOf`).
- Feature files take an `OwnedRef` and never mention copies. `HitRules` stays the tested rule with no engine: `Copy/Hits.cpp`
  and `WorldHits`' guard ask it for their rows; the owned DoDamage only tells and applies.
- `scripts/check_copy_flag.py` counts the reads outside `Hooks/Sides.cpp`: 94 after the prototype (Detection,
  `ActorHooks/Combat.cpp`, `EquipManager.cpp`, Stagger).
- Every hook installed by an Address Library ID is now a struct (the hook conversion, 2026-12-08): `HOOK_ID` is
  gone, `Hooks::TrampolineOf` is left only for `Hooks::Chain` (CrimeBridge) and the harness's `Hooks::HookNow`
  (`scripts/lint.py`, `loose_trampoline`). `Copy/` holds the copy's side of animation, AI state, combat groups,
  head tracking, items, magic, movement and speech too. A hook calling its original from outside goes through one
  named `Plain`. A hook on any reference splits too: its actor is the first `TESObjectREFR*` when no `Actor*` is
  an argument (a non-actor has no side), and `OnNotCopy<Id>` takes every call but a copy's on the plain arguments
  (19787-19790, 20123, 52626). Left reading the flag in a hook: those whose actor is not an argument while both sides
  act (25616, 34144, 44108, 63050), two actors or a rule's input (58291/58292, 63092, 38949), and a split that would
  copy the shared tail (24716's boarding, 51140's follower trade); 50 reads outside `Copy/` in all.

#### Decided 2026-12-08 (last): two copy folders, three rules; what a copy takes is a row

The user, of `Code/sync`: "This is completely our own to own, and it's the worst code in the codebase." "wouldn't our
hooks / networking do most of the work, what does sync do other than be a translation layer?" Of `PerkService`
(117 lines: read the player's perks, write them on a copy): "this sounds like more copy specific logic > can't we just
do the same thing we did on the engine side > move this into specific files for copies, then we don't have to worry
about this whatsoever?" Of a declaration struct per feature: "why do we even need this? seems like boiler plate ...
we can take this one step further and get rid of this entire file". And: "really copies are the edge case, move all
their logic into one place, then all the other code should clean itself up because it doesn't need 100 if statements
checking if it's a copy or not". The layout: "Definitely same file name in both folders, features never mention
copies, engine level decides nothing"; "can we have the compiler / linter enforce this somehow as well?"

```
Code/sync/copy/<Topic>.h     decides about a copy; no Skyrim header (SkyrimCoopSync's build refuses one), fast tests
Code/hooks/Copy/<Topic>.cpp does it in Skyrim, refuses Skyrim's own: hooks (OnCopy, CopyCause) and rows
Code/sync/core/              the pipe: CopyRecords (+ Follows.h's spelling), CopyRecordsService, HostRecords
```

| Rule | Enforced by |
|---|---|
| 1. Features never mention copies | script: `check_copy_flag.py`, mentions of a side outside the copy places (677, from 690); a limit that only goes down. Proposed compiler half: `Copy()`/`Own()` take a passkey only `sync/copy` and `core` make (not built: 70-odd callers in features, and engine-untangle is in the ports now) |
| 2. Same file name in both folders | script: `check_layout.py --strict`, a `sync/copy` topic with no `hooks/Copy` file fails; engine-only topics (perks) are fine; tested (`test_copy_rules.py`) |
| 3. The engine level decides nothing | proxy: `Copy/.clang-tidy` caps cognitive complexity at 5; the 8 functions over it are listed by name in `lint.py`'s `COPY_DECIDES` and may only leave. The weakest rule: a loop over engine data counts like a decision, and a decision split into small functions passes |

**What a copy takes from its owner is a row**, one line in its topic's file in `Code/hooks/Copy/`:

```cpp
const CopyRow s_perks = Follows<RecordKind::kPerks>(Players, EveryFrame, &ReadPerks, &ApplyPerks);
//   ReadPerks(OwnedRef) -> Perks              this game's actor, read on the trigger
//   ApplyPerks(CopyRef, const Perks&) -> Applied::Done | Applied::Later
```

The compiler checks a row: the read takes this game's actor's token and returns the value, the apply takes a copy's
token and that value. `CopyRecords` (grown, not a second mechanism) owns the rest, worry by worry: which actor
(session id to form id, `FindWith`), mine or a copy (`SideAt`: the engine's `SideOf`), is it here yet (a part held
until `OnSessionId`), did the engine take it (`Later` is tried again each frame), what did I last send (the part the
record holds; only a change goes out), are we in a session (the service reads only while connected), clean up
(`Forget` on removal, `Clear` on disconnect), the late joiner (the spawn carries `HostRecords`' parts). One record
message carries every row; the host stores and relays without knowing kinds. Rows built: perks (every frame: RemovePerk
queues its change, 40682), factions (on `FactionsChangeEvent`), the name (every frame). The fake engine has its own
rows over its maps (`tests/games/FakeRows.cpp`).

#### Superseded 2026-12-08: a hook asks, the actor's side answers (the overload form)

Replaced the same day by the section above: `Actor::Ask` and the `On` pairs are gone.


The user's point: an actor is a copy from its spawn, yet every hook asks again (`IsCopy()` about 90 times in the
engine), so detection, regeneration, noise and equipment each carry "unless it is a copy". A hook should not ask; the
code that runs should already know its side.

Each engine call is a small named pair in its hook's file, one overload per side, and the hook asks once:

```cpp
// EquipManager.cpp
struct Equip
{
    // A copy wears what its owner wears: only our calls pass; its own engine's choices would differ.
    static bool On(CopyRef aCopy, const TESForm* apItem, const EquipData*) noexcept { ... return cOurs; }
    // This game decides, so its change is sent; not a consumable (a copy's game would use it up twice) nor a queued one.
    static bool On(OwnedRef aOwned, const TESForm* apItem, const EquipData* apData) noexcept
    {
        if (!apItem->IsConsumable() && !apData->bQueueEquip)
            PostItemChange(aOwned, apItem, *apData, false);
        return true;
    }
};

void* EquipHook(EquipManager* apThis, Actor* apActor, TESForm* apItem, EquipData* apData)
{
    if (!apActor || !apActor->Ask<Equip>(apItem, apData))
        return nullptr;
    return RealEquip(apThis, apActor, apItem, apData);
}
```

- **`Actor::Ask<Call>(args...)`** is the one reader of the copy flag for a hook and the tokens' only maker: it calls
  `Call::On(CopyRef, args...)` or `Call::On(OwnedRef, args...)`. A pair missing a side does not build.
- **Why this form.** The sides are a closed set of two: the practice for that is a variant and an overload set (Rust's
  enum and `match`), not a virtual interface, which is for sets that grow. The trait form (an `ActorSide` interface,
  `CopySide`, `OwnedSide`) was built first and dropped the same day: C++ declares every call three times before a
  body is written (16 lines of repetition for 8 calls), and it adds a virtual call to each hook.
- **Both answers in the hook's file, side by side.** The trampoline is local to that file, a pair is a few lines, and
  reading one beside the other is the point. `Host*` / `Guest*` are separate files because one game runs only one of
  them; every game runs both sides of an actor. There is no one list of what is asked of an actor: search `Ask<`.
- **Per actor, not per game.** A guest's own player and a horse it rides are owned on a guest; the guests' characters
  are copies on the host. The side follows the copy flag (decision 1), which a lease flips.
- **Kept true by the compiler and the gate**: the tokens' private constructors; a count of copy-flag reads in
  `Code/engine` that may only go down (`scripts/check_copy_flag.py`: 97 after 5b, 96 after the combat hooks,
  `Ask`'s own read included); then `ActorExtension::IsCopy()` / `IsLocal()` private with `Ask` their only reader, once what is left is a rule's input (phase 7).
- **Two actors in one call** (detection 42704, the hit path): the actor the call is about is asked (the witness), the
  other is an argument.
- Not an option: the engine's own "AI off" (`Actor::EnableAI(false)`, 37504) stops `Actor::Update` and the graph job
  too, so a copy would not animate (`docs/re/systems/actor-ai-and-copies.md`, Rejected).

The lists above ("Split", "Leave as they are") were sorted for an older sketch: read them as where the tests are, not
as what stays.

### 6. Bodies: the same hold, proven where a body's state is published (built 2026-12-07, #242)

**One idea for both.** A player interacts with something its game does not simulate; its game simulates it for the
interaction and hands it back after. That is a **hold** (glossary), and a kill move's lease and a body's claim are both
one:

```
                  an actor (HoldService, Hold)        a body (BodyAuthority, Claim)
interact          a kill move, getting on a horse       Touch (push, hit, drop), Grab
start at once     the pair plays while pending          the body moves this frame
the host decides  grants or refuses (HostHolds)        Accept: the newer number stands
lost              refused: the pair is ended            Hear: the host's state replaces this game's
exclusive         the lease                             Grab (a GrabSeq beats any AuthSeq)
handed back       the lease is let go                   the body rests
proof to act      OwnedActor, on the engine call        OwnedBody, on the state it sends
```

What differs is how the claim travels (a message; numbers on the body's own state) and that is all that stays
different. Neither protocol changes.

**Why the first try found nothing.** It looked for the proof on `IBodyBridge`. An actor's owner acts by calling the
engine; a body's holder does nothing to the engine (Havok simulates it), it *publishes the body's state*. The proof
belongs there.

**The shape** (`Code/sync/physics/BodyAuthority.h`; a sketch, the worker settles names against the code):

```cpp
class OwnedBody { BodyKey Key; Claim Mine; /* made only by BodyAuthority */ };

std::optional<OwnedBody> Own(const BodyKey&, uint32_t aMe) const;        // where Is(key, me) is asked to act
std::optional<OwnedBody> Touch(const BodyKey&, uint32_t aMe, uint64_t);  // was bool: taking a body gives its proof
std::optional<OwnedBody> Grab(const BodyKey&, uint32_t aMe, uint64_t);   // was bool
void Release(const OwnedBody&);                                          // was (key, player)
BodyState Publish(const OwnedBody&, const BodyFrame&) const;             // a holder's own state: no lookup, the proof carries the claim
BodyState Stamp(const BodyFrame&, uint32_t aReceiver) const;             // stays: the host telling a game whose a body is
```

- `GuestBodies` publishes only through `Publish`: its four `Stamp(frame, kMe)` sites, each behind a hand-written
  `Is(key, kMe)` today, take the proof instead. `cWasMine` and the `Is(...) && !Of(...).AtRest` pairs read off it.
- `HostBodies` is the arbiter: it follows the changed signatures (its own player's `Touch` / `Grab` / `Release`) and is
  otherwise left alone. `Accept`, `Hear`, `Spread`, `Rest`, the numbers and the wire stay as they are.
- The bridge (`IBodyBridge`) stays on `BodyKey` (the classification in `ownership-inventory-sync.md` stands).
- Made and used in one frame, never kept: `m_held` and the rest stay sets of keys.

**Done when** the bytes on the wire are the same (`[body-authority]` unit tests and the GameTests physics flows pass
with no expectation changed), no body costs a lookup more than before, and the physics scenarios `affected` names pass
on the duo.

**As built.** `Publish` is static (it reads only the proof). Two sites still use `Stamp(frame, kMe)`: the rests waiting
for the host's word (no ownership test there today, so none was added) and a ragdoll bone whose `Touch` failed
(`docs/bugs.md`). The moving bodies keep their proofs in a second vector beside the frames, since `BodyMotions::Mark`
fills the frames in between.

### 7. Keep it true
A gate step in `scripts/check.sh` (a script beside `check_layout.py`, no marker comments) that fails on:
- `IsActorCopy(` in `Code/sync` outside `IActorIdentity.h` and an allowlist file of the routing sites left after phase 3;
- `IsCopy()` / `IsLocal()` in a hook file split in phase 5;
- `OwnedActor`, `CopyActor`, `OwnedRef`, `CopyRef` or `OwnedBody` as a member, a container's element or a return type
  outside their makers.

## Not in this plan

- Host or guest: already split by file (`Host*`, `Guest*`).
- Either protocol's rules.
- `ClashUntil` and the held blows: both are an aborted pair's own state (set and read inside the engine, and keyed on
  the claim), not ownership tests. Left alone. Separately, DoDamage posts `HitEvent` before it tests a cancelled blow
  (`ActorHooks/Combat.cpp`, `Copy/Hits.cpp`): a possible bug for `docs/bugs.md`, by the bug-fix flow.

## Not verified

- Each inventory's own list (their last sections): the sync one read no engine callers and not the fake; the engine
  one did not check in IDA whether its about 20 unchecked actor hooks can get null.
- How long the flag and the components differ around spawn and `OnActorAdded`.
