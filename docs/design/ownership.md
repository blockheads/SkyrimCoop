# Ownership: proof to act

The plan (2026-12-07), written to be implemented one PR at a time by an agent that follows it literally. Built and
proven: the lease for kill moves, and both tokens made by the bridge (phases 1 and 2) (GameTests `[kill-move]`, the duo's `kill-moves-cross`,
`kill-move-drops-at-blow`, `kill-moves-by-weapon`). Everything else here is not built.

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
2. **A token holds a form id only.** `OwnedActor::SessionId()` goes; `ClaimService::Borrow` looks the session id up.
3. **Owned means "not a copy"**, with or without a session: an offline actor is owned, as `IsLocal()` says today.
   Nothing may start to require a session where it did not.
4. **The maker is the bridge**: two non-virtual methods on `IActorIdentity` (`Own`, `Copy`), built on its
   `ActorExists` and `IsActorCopy`. `ClaimService::Own` goes.
5. **Sites that ask both the flag and a component** (a reused form id: `CharacterService.cpp:211`, `:407+410`,
   `:511+521`, `ActorStateService.cpp:91+108`) keep both tests. The component test is routing.
6. **EITHER and READ methods stay on form ids.** So does `DeleteActor` on an actor in no session.
7. **An acting call that made no test before**: its caller makes the token and skips the call with a `spdlog::debug`
   line when there is none. That is a behaviour change: each is listed in its phase and needs its feature's flows green.
8. **Hooks that weigh two actors or a rule's input stay as they are** (listed in phase 5).
9. **Bodies get the token, not the lease.** Their protocol (`BodyAuthority`, Fiedler's numbers) does not change; the
   proof sits where a holder publishes its state, not on the bridge (phase 6).

## The two protocols behind the one rule

```
actors: a lease (ClaimService::Borrow, HostClaims)      bodies: touch and number (BodyAuthority)
  ask the host, begin at once                             take at the touch, no message of its own
  pending -> held | refused                               AuthSeq / HoldSeq ride the body's own stream
  refused: undo what began                                the newer number wins, the loser is corrected
  one action, seconds, a handful at once                  hundreds of bodies, spreading by contact
  given back by letting the lease go                      given back by coming to rest
```

An actor cannot be taken silently (its AI and scripts are the host's; a take is `CharacterService::TakeOwnership`), so
the host answers. A body cannot wait a round trip, so its claim rides its state.

## Every PR, the same way

1. Read this phase's rows in the inventory and each method's callers again (`grep -rn "MethodName(" Code`), the
   engine's too: the sync inventory read only `Code/sync` callers.
2. Change the port's signature, its two implementations (`Code/engine/Bridges/`, `Code/tests/games/Fake*.cpp`), then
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
`OwnedActor`, `Lease`, `KillMoveService` on them (this branch). Nothing to do but ship.

### 2. The tokens, finished (done 2026-12-07)
As written below, with one change: the test is a GameTests flow (`[ownership]` in `pair_claim_flows.cpp`), since
`IActorIdentity` has no fake outside GameTests.

- `Code/sync/core/ActorProof.h` becomes `ActorProof.h`: `OwnedActor` and `CopyActor`, each a form id, private
  constructor, `friend class IActorIdentity`.
- `IActorIdentity`: `[[nodiscard]] std::optional<OwnedActor> Own(uint32_t) const noexcept` and `Copy(...)`, non-virtual,
  from `ActorExists` and `IsActorCopy`.
- `ClaimService::Own` goes; `Borrow` takes `const OwnedActor&` and finds the session id (`Utils::GetSessionIdByFormId`),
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

### 4. Mounts on `Lease`
After phase 3, and not while a mount flake is open in `docs/bugs.md`. `Lease` needs two additions first, each with a
`UnitTests` case:
- **A lease this game did not ask for** (a passenger handed the reins, `HostClaims::PassOn`): `ClaimService::Adopt(kind,
  forId)` returns a held lease for a claim heard with this game's actor as `ForId` and no pending lease.
- **A give-back that sends the feature's own message first and waits for the graph's next update** (today's
  `GiveBack(id, false, false, before)`): `Lease::Return(std::function<void()> aBefore)`.

Then `MountService` keeps one `Lease` for its ridden mount in place of `m_riddenMount` plus its hand-built
`ClaimRequest` (`MountService.cpp:180`) and its `GiveBack` call (`:450`). Its other state (`m_drivers`, `m_partyMounts`,
`m_heldRides`, `m_pendingRides`) is not ownership and stays. Proof: GameTests `[mount]`, the duo's `guest-rides-host-horse`
and the horse scenarios `affected` names.

**Stopped before building (2026-12-07): the two additions are not enough.** Read whole, a ride's claim differs from
what `Borrow` sends and from what a lease assumes, in ways the two additions do not reach:

1. **Its members.** `Borrow` puts the acting actor first, locked (`ClaimService.cpp`, `Borrow`). A ride claims the
   horse alone: `HostRides`' rule allows only `Members.size() == 1` and reads `Members[0]` as the horse, as do
   `HostClaims::OnClaim`'s "the same claim again" and `MountService::OnRideRefused`. Borrowed, every ride is refused.
2. **Its tick.** A ride's claim carries `Tick` 0 (`MountService::OnMountEvent` never sets it; `PassOn` resets it),
   and a lease hears its answer by `(Kind, ForId, Tick)` (`LeaseOf`). Two ride leases of one rider cannot be told
   apart. Case: get off, get back on before the give-back left. The host takes the second ask as the same claim and
   answers its asker nothing (only `NotifyMount` to the others), so that lease stays pending. The player's ride then
   ends (the give-back ends it: `NotifyDismount`), the lease is let go pending, and the next ride's `NotifyClaim`
   reaches this stale lease first. It is held and at once given back: a give-back today's code never sends, with no
   `DismountRequest`, so the new ride's horse goes back under its rider.
3. **A repeat.** `Borrow` answers a second ask of a held claim with an ended lease and no message. Today a ride sends
   it, and the host re-grants (`NotifyMount` to the others).
4. **Not only the player rides.** `OnMountEvent` claims for every rider this game simulates (the host's NPCs on
   horses: the hook posts for any local actor, `ActorHooks/Mount.cpp`). `OnDismountEvent` gives each back. One
   lease for the player's mount leaves the hand-built `ClaimRequest` and the `GiveBack` in place for NPCs. A lease for
   each rider is allowed, but it meets 1-3 the same way.
5. **Ended by the host's word.** A ride the host ends while the claim is still held (`HostRides::Removed` /
   `PlayerLeft`: `NotifyDismount` before `Release`'s give-back) clears `m_riddenMount` and sends nothing. Letting a
   held lease go there sends a give-back.

So mounts need, beyond `Adopt` and `Return(before)`: a `Borrow` that claims the targets alone (1); a way to answer a
ride the host takes as the same claim, or claim ticks that tell rides apart, which is a wire change (2, 3); and a
lease let go with no give-back (5). That is not one small addition, so none was built. The smallest proposal is to
keep rides off `Lease`. Their claim is a one-member hold with the host's own repeat and pass-on rules, and
`ClaimService::GiveBack` (which a ride uses once) already says it plainly. `KillMoveService` stays the lease's model.

### 5. The engine's hooks (97 tests in 38 files: 34 branch, 25 in bridges, 21 gate a copy, 14 a rule's input)
After the hook migration (the `Detour` work) has landed. Engine tokens are the engine's own, since they hold the actor:

```cpp
// Code/engine/ActorExtension.h
struct OwnedRef { Actor* pActor; };   // made only by Actor::AsOwned()
struct CopyRef  { Actor* pActor; };   // made only by Actor::AsCopy()

// a hook whose first decision is the flag
if (const auto cCopy = apThis->AsCopy())
    return OnCopy(*cCopy, ...);
return OnOwned(*apThis->AsOwned(), ...);
```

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

### 6. Bodies: the same hold, proven where a body's state is published (built 2026-12-07, #242)

**One idea for both.** A player interacts with something its game does not simulate; its game simulates it for the
interaction and hands it back after. That is a **hold** (glossary), and a kill move's lease and a body's claim are both
one:

```
                  an actor (ClaimService, Lease)        a body (BodyAuthority, Claim)
interact          a kill move, getting on a horse       Touch (push, hit, drop), Grab
start at once     the pair plays while pending          the body moves this frame
the host decides  grants or refuses (HostClaims)        Accept: the newer number stands
lost              refused: the pair is ended            Hear: the host's state replaces this game's
exclusive         the lease                             Grab (a HoldSeq beats any AuthSeq)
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
  the claim), not ownership tests. Left alone. Separately, `HookDamageActor` posts `HitEvent` before it tests a
  cancelled blow (`ActorHooks/Combat.cpp:39-44`): a possible bug for `docs/bugs.md`, by the bug-fix flow.

## Not verified

- Each inventory's own list (their last sections): the sync one read no engine callers and not the fake; the engine
  one did not check in IDA whether its about 20 unchecked actor hooks can get null.
- How long the flag and the components differ around spawn and `OnActorAdded`.
