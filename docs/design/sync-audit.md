# Code/sync: an audit (read 2026-12-08, branch agent/sync-audit, on feature/ownership d59847c57)

No code changed. Numbers are from scripts over `Code/sync` without `*_tests.cpp` unless said; "read" means I read
the code, "counted" a grep, "inferred" a judgment from names and call sites. What I did not read is at the end.

> **Read with the decision that followed it (the user, 2026-12-08; `docs/design/ownership.md`).** Most of what
> this audit calls plumbing is copy logic: what a copy takes from its owner. It moves out of the features into two
> copy folders, `Code/sync/copy/` (decides) and `Code/engine/Copy/` (does), with a row per value in place of
> pattern A's declaration struct, which the user rejected as boilerplate. Patterns B to E stand as findings, not
> as a plan; streams and hand-over are redesigned one at a time afterwards. Section 11's seven PRs are superseded.

## 1. What is sync trying to do?

Four things, and a session around them. The hypothesis (state, actions, requests, plus the session) holds for the
messages; it misses one kind (streams), and it misses where the code mass is (showing a copy, not sending).

```
kind      what must hold                                    examples
state     the owner's latest value reaches every copy;      items, factions, name, AI state, perks, actor
          latest wins; a late joiner gets it                values, effects shown, locks, weather, the clock
stream    time-stamped samples from the owner, played on    movement snapshots, graph input ops,
          the copy a little in the past, blended            physics bodies
action    it happened once; it happens once, in order,      a hit, a cast, a projectile, a stagger, a line of
          on the copies (or on the owner: a hit on it)      speech, a mount, a trap, a routed script call
request   a guest asks, the host decides, everyone hears    claims, dialogue, wait, crime, party travel,
                                                            party items, death and respawn, containers
session   who is here and on which save                     join, save transfer, reconnect, players
```

About 97 notifications, sorted by name and handler (inferred, not each read): about 33 state (3 of them streams),
27 actions, 23 answers to requests, 6 session, the rest unclear.

**What does not fit the three:**

- **Streams** are neither latest-wins nor apply-on-arrival. They are buffered and played at a playback tick
  (`core/CopyClock`, `movement/InterpolationSystem`, `animation/GraphStream`, `physics/BodyPlayback`). Each of the
  three built its own buffer, clock use and late-sample handling.
- **Showing a copy** is most of animation, movement and physics, and none of it is sending. `AnimationSystem::Update`
  (299 lines) sends nothing. The hard part of sync is the copy's side: the engine refuses, is not ready, or does
  something by itself, and the copy must still end where its owner is.
- **Handing an actor over** (claims, `Lease`, `BodyAuthority`, take-backs) is a request whose answer changes who the
  owner is. It is the only place two games disagree for a while by design.
- **Routing a script's call** (`scripts/`): where a native runs, and who gets its answer. An action with a reply.
- **Host rules with no message of their own** (`combat/HostAggro`, `PartyThreat`, `travel/HostLeash`'s countdown).

**Is a feature a small declaration today?** In one place, yes: a record part.

```cpp
m_records.Register(RecordKind::kFactions,                    // actorstate/ActorStateService.cpp:40
    // a copy applies
    [this](uint32_t aId, const std::string& acBytes) { ApplyFactions(aId, acBytes); return {}; },
    // the owner reads
    [this](uint32_t aFormId) { return Wire::ToBytes(m_actorBridge.GetActorFactions(aFormId)); });
```

`core/CopyRecords` (246 lines) owns versions, late join, order, and "wait for the actor this part names". 8 kinds
use it. It does **not** own: when to read (each service polls or listens itself), the last value sent (each keeps
its own `m_sent`, beside the one the record holds), retry until the engine takes it (`m_due`, `m_unsettled`,
`m_waiting3D`, `m_dueRides`, `m_handsTried`), the connected check, the clear on disconnect. So even a record-based
feature is a service of 250 to 730 lines.

State that never got onto records is written out whole. `PerkService` (read, 74 lines + 43): its own message, its
own `m_sent`, its own `m_copies` map, listens to spawn and remove, polls every frame. Its essential content is three
facts: read `GetPlayerPerks`, apply `SetCopyPerks`, players only. That is about 8 lines of 117. Hand-rolled state
sync (counted by their own last-sent cache or message): perks, actor values and pools, death state, effect visuals,
looks and level, the clock, weather, time scale, the stealth eye, crime gold, party items and gold, waypoints.
Two more generic state mechanisms exist beside records: the world's rows (`world/`: `ObjectChange` kinds) and
`physics/BodyStream`. Three generic mechanisms, a dozen hand-written ones.

Actions have a generic host side, `HostRouter::Relay<Request, Notify>(FromOwner | ToOwner | FromAnyone, actor)`:
13 relays, one line each. The guest side has none: every handler converts the session id, finds the actor, asks
whose it is, logs when it is gone, and parks the message in its own map when the actor is not here yet.

So the answer to "a small declaration on a small shared core": the core half exists for one kind (state of actors)
and is half finished; the host half exists for another (relays); nothing exists for the receiving side or for
streams. Section 3 proposes finishing it.

## 2. What sync is today

**In numbers (counted).** 505 files, 41,900 lines, 22 folders; 63 test files (7,100 lines) beside the code.
41 services built in one constructor (`game/World.cpp`), 30 host parts, 15 guest parts. 1,499 functions; 33 of 60
lines or more, 10 of 100 or more. 281 `Listen<>` registrations: 114 for messages (88 kinds), 167 for events (80
kinds). 258 lookups through `World` getters and 145 through `ctx().at<>`. About 50 maps keyed by a bare `uint32_t`
(form id or session id) inside services; 660 parameters that are a bare `uint32_t` id. 29 port headers with about
540 pure virtuals, plus `HostGame`: 70 `std::function` fields.

**The root problems (five):**

1. **No shared core for the receiving side.** Every feature rewrites: session id to form id (114 calls), is it a
   copy (37 `IsActorCopy`, 118 component tests, 71 `Copy()`/`Own()` proofs), is it here yet (about 10 pending
   maps), did the engine take it (about 5 retry sets), are we connected (79 guards), forget on disconnect (25 handlers), forget on
   removal. This is the plumbing; the feature is what is left.
2. **Ids are untyped, and one class mixes them.** `ActorValueService.h:78-88` holds nine maps and sets keyed by
   `uint32_t`: comments say form id for three and session id for one; five do not say. The comments are the only type. An actor is known by entity, form id
   and session id, and code converts back and forth inside loops.
3. **Modes share a body.** A copy on its stream and a copy replaying actions (`AnimationSystem::Update`); an owner
   declaring and a copy applying and the party's store (`InventoryService`); join, party reload and reconnect
   (`JoinService`). State machines are bools and an atomic compared in a chain (`ReplayStep::Phase`,
   `GraphStreams::Copied`: `Held`, `Asked`, `PairPending`, `OwnBody`, `PointAfter`, `WrongGraph`).
4. **Wiring is implicit.** Services find each other at run time; the frame's order is the order 26 services
   happened to subscribe to `UpdateEvent`, which is the order of lines in `World::World`. Three kinds of port
   (virtual interfaces, `HostGame`'s function fields filled in a 196-line function and null-checked at use, and
   `Set...(std::function)` seams on services).
5. **A third of the code has no kind.** 164 files (12,000 lines) are not a service, host part, guest part, port,
   rule, event or component by name. Some are good pure rules (`animation/ReplayState.h`), some are state holders,
   some are a feature in disguise. `core/` is 96 files; `animation/` 24 of 36 "other"; `physics/` 22 of 33.

**Events are less of a problem than the count suggests (verified by the map in section 5).** 60 of 80 events are
posted only by an engine hook and heard by one or two services: a queued call from a hook's thread into the main
thread, which is what `World::Post` is for. Only about 15 are sync to sync. No chain longer than two hops was
found. The real cost is `UpdateEvent` (26 listeners, order implicit) and `DisconnectedEvent` (24).

**What the ownership patterns fix here, and what they do not.**

- They fixed the ports: a port method that acts on a copy takes `CopyActor` (84 parameters). That stops a wrong call.
- They did not give sync a shape. Of 71 proofs made in sync, 59 are made and used on the next line for one port
  call; only 12 sync functions take a proof. `MovementService::RunRemoteUpdates` iterates
  `view<RemoteComponent, ...>` (copies by construction) and proves "is a copy" three times in one loop body (and once more in `HoldCopy`), each
  with its own `"... is not a copy"` log line (39 such lines in sync). The rule "made where it is used, never kept"
  turned a compile-time idea into a run-time check with a log.
- "Copy logic in one place" does carry over, as: **resolve the actor once, at the boundary** (the message arriving,
  the loop's head), into a handle that is a copy or this game's own, and write the body against the handle.
  That is pattern B below. It does not help where the function *is* the change of side (spawn, give-back) or where
  a second actor may be either side (a pair's partner); section 4 shows both.

## 3. The patterns (five)

### A. A replicated value is a declaration; the core owns the rest

**Rule:** a state feature declares what the owner reads, what a copy applies and who has it; it holds no map, no
message handler and no timer.

Before (`actorstate/PerkService.cpp`, abridged; plus a 43-line header, its own request and notify):

```cpp
void PerkService::OnUpdate(const UpdateEvent&) noexcept {
    if (!m_transport.IsOnline()) return;
    if (const auto cSession = Utils::GetSessionIdByFormId(0x14)) {
        auto perks = m_bridge.GetPlayerPerks();
        if (!m_sent || *m_sent != perks) {
            ActorPerksRequest request; request.SessionId = *cSession; request.Content = perks;
            if (!m_transport.Send(request)) return;
            m_sent = std::move(perks);
        }
    }
    for (auto& [cSession, copy] : m_copies) {
        const uint32_t cForm = Utils::GetFormIdBySessionId(cSession);
        if (cForm == copy.AppliedTo) continue;
        if (const auto cCopy = m_bridge.Copy(cForm)) {
            m_bridge.SetCopyPerks(*cCopy, copy.Content); copy.AppliedTo = cForm;
        }
    }
}
void PerkService::OnPerks(const NotifyActorPerks& m) noexcept { m_copies[m.SessionId] = {m.Content}; }
void PerkService::OnSpawn(const NotifyCharacterSpawn& m) noexcept {
    if (m.IsPlayer) m_copies[m.SessionId] = {m.PerksContent};
}
void PerkService::OnRemove(const NotifyRemoveCharacter& m) noexcept { m_copies.erase(m.SessionId); }
void PerkService::OnDisconnected(const DisconnectedEvent&) noexcept { m_sent.reset(); m_copies.clear(); }
```

After (the whole feature):

```cpp
struct PerksState {                                        // actorstate/Perks.h
    using Value = Perks;
    static constexpr RecordKind kKind = RecordKind::kPerks;
    static constexpr Declares kWho = Declares::Players;    // which of this game's actors have it
    static constexpr Reads kWhen = Reads::EveryFrame;      // or Reads::On<SomeEvent>(&SomeEvent::ActorId)
    static Perks Read(const IActorState& e, OwnedActor) { return e.GetPlayerPerks(); }
    static Applied Apply(IActorState& e, CopyActor c, const Perks& p) {
        e.SetCopyPerks(c, p);
        return Applied::Done;
    }
};
```

The core (`CopyRecords` grown): reads on the trigger, compares with the part it already holds, declares; on a copy
applies, and on `Applied::Later` (no 3D, the engine refused) tries again on its own schedule; forgets on removal
and disconnect. `Apply` gets the `CopyActor`: the feature never asks.

- **Enforced by:** a concept `StateDeclaration` on `Register<T>()` (missing `Read` or a wrong token is a compile
  error). `IActorIdentity::Copy()` and `Own()` take a passkey only `core/` can make, so a feature cannot make a
  proof, only receive one (compiler). `check_layout.py`: only `core/` includes `Structs/RecordPart.h`'s messages.
- **Covers:** the 8 record kinds and the dozen hand-written state syncs. The world's rows and body rests are the
  same idea with another key; unify the key type later, not first.
- **Cost:** actorstate (4 services), magic/EffectVisuals, items, mounts' Ride, the looks half of characters, time
  (clock, weather, scale), crime's eye and gold: about 25 files rewritten smaller, 8 to 10 messages retired (new
  record kinds: the wire changes, golden bytes regenerate). `NotifyCharacterSpawn` loses the fields six services
  each pick out of it (perks, values, items, effects, AI); its six listeners become one.
- **Risk, said plainly:** `Reads::EveryFrame` on every actor is polling (the project's rule is events over
  polling). The declaration makes the trigger visible and one line to change; it does not remove the polls that
  exist today (`ActorStateService::OnUpdate` reads every local actor every frame, twice).

### B. An arriving message is resolved once; a handler takes the actor, not an id

**Rule:** a guest-side handler is registered with the side it acts on and receives a handle (entity, form id,
session id, proof); it never converts an id or asks whose the actor is.

Before (`ActorStateService::ApplyFactions`; the same shape, find, prove, decode, act, in most guest-side handlers):

```cpp
void ActorStateService::ApplyFactions(uint32_t aId, const std::string& acBytes) noexcept {
    const uint32_t cFormId = Utils::GetFormIdBySessionId(aId);
    Factions factions;
    const auto cCopy = m_actorBridge.Copy(cFormId);
    if (!cCopy || !Wire::FromBytes(acBytes, factions))
        return;
    m_actorBridge.SetActorFactions(*cCopy, factions);
}
```

After:

```cpp
// the table (one line a message), mirroring HostRouter::Relay:
On<NotifyFactions>    (&T::ActorId,  Side::Copy, Missing::WaitForActor, &ActorStateService::OnFactions);
On<NotifyInterruptCast>(&T::CasterId, Side::Copy, Missing::Drop,         &MagicService::OnInterruptCast);
On<NotifyAddTarget>   (&T::TargetId, Side::Own,  Missing::WaitForActor, &MagicService::OnAddTarget);

void ActorStateService::OnFactions(Copy aActor, const Factions& acFactions) noexcept {
    m_state.SetActorFactions(aActor.Proof, acFactions);
}
void MagicService::OnAddTarget(Own aTarget, const NotifyAddTarget& acMessage) noexcept { ... }
```

`Copy` and `Own` are the handle types (`struct Copy { entt::entity Entity; FormId Form; SessionId Id; CopyActor Proof; }`).
The table mirrors `HostRouter::Relay`: `FromOwner` there is `Side::Copy` here, `ToOwner` is `Side::Own`. `Missing`
replaces the pending maps (`m_pendingRides`, `m_pendingCommanders`, `m_pendingLooks`, `m_heldBlows`): the core
already has "wait for the actor this names" (`CopyRecords::WaitFor`); it becomes the one such queue.

The same rule inside a frame: a loop over copies takes `Copy` from its view once.

- **Enforced by:** the handler's signature (compiler). `lint.py` AST rule: `Utils::GetFormIdBySessionId`,
  `GetSessionIdByFormId`, `IsActorCopy` and `all_of<LocalComponent|RemoteComponent>` are called only in `core/`
  and `characters/` (with a list of files still allowed that only shrinks; I did not check that `lint.py` has one).
- **Covers:** 114 `Listen<Notify...>` registrations, the 114 conversions, most of the 71 proofs and 39 log lines.
- **Cost:** every guest-side handler's signature (about 30 service files). Mechanical once the table exists.

### C. Ids are types

**Rule:** `FormId`, `SessionId` and `ConnectionId_t` are distinct types; a bare `uint32_t` id is a lint error.

Before (`actorstate/ActorValueService.h:83-88`):

```cpp
std::set<uint32_t> m_reanimations; // form ids up by a Reanimate effect since the last update
std::unordered_map<uint32_t, CopyDeath> m_copyDeathStates;
std::unordered_map<uint32_t, uint64_t> m_replayedDeaths; // form id -> owner action tick
std::unordered_map<uint32_t, ActorValues> m_copyValues; // session id -> the owner's values
```

After: `std::set<FormId>`, `std::unordered_map<SessionId, ActorValues>`; `m_copyValues[cFormId]` does not compile.
`GameId` (a form across load orders) already exists and already caught this class of bug at the wire.

- **Enforced by:** the compiler (explicit constructors, no implicit conversion); `lint.py`: a parameter or member
  named `*FormId`/`*SessionId` of type `uint32_t`.
- **Cost:** the largest by files: 660 parameters, every port, so the bridges and fakes too. It conflicts with the
  hook conversion and the engine split. Do it last, as one scripted rename per id type.

### D. One body per mode; a state machine is an enum and one switch

**Rule:** a function that begins by asking which mode it is in becomes one function per mode, chosen once by the
caller; a phase is an `enum class` switched exhaustively (`-Werror=switch-enum` in `coop.strict`; I did not find it on today).

Before (`animation/AnimationSystem.cpp:174-216`, the staged step):

```cpp
uint8_t phase = step.Phase.load(std::memory_order_acquire);
if (phase == ReplayStep::kTaken || phase == ReplayStep::kRefused) {
    if (phase == ReplayStep::kTaken) {...} else ...;
    ...; return;
}
if (phase == ReplayStep::kClips) { ...; return; }
const auto cPlayNow = [&] { step.Phase.store(body.PlayReplayed(*cCopy, step) ? kTaken : kRefused, ...); };
if (phase != ReplayStep::kIdle) {
    if (++n <= cMax || phase == ReplayStep::kBusy) return;
    ...; cPlayNow(); return;
}
// kIdle falls through to 110 more lines
```

After:

```cpp
void CopyAnimation::Update(Copy aCopy, Replay& r, Tick aTick) {       // chosen once
    if (StartInOwnersState(aCopy, r) == Start::Waiting) return;
    Streams().OnStream(aCopy) ? FollowStream(aCopy, r, aTick) : ReplayActions(aCopy, r, aTick);
}
void CopyAnimation::ReplayActions(Copy aCopy, Replay& r, Tick aTick) {
    switch (r.Step.Phase()) {                                          // enum class, exhaustive
    case Phase::Taken:   return Finish(aCopy, r, Taken::Yes);
    case Phase::Refused: return Finish(aCopy, r, Taken::No);
    case Phase::Clips:   return WaitForClips(r);
    case Phase::Action: case Phase::Busy: return PlayIfGraphStalled(aCopy, r);
    case Phase::Idle:    return StageNext(aCopy, r, aTick);
    }
}
```

and the pair decision, written twice today (lines 122-149 and 268-318), is one pure function returning what to do:
`PairPlan Plan(Partner, KillMove, ClaimAnswer, PartnerState)` with `enum class Partner { Absent, OwnPlayer, OwnNpc,
Copy }` in place of the bools `cPartner`, `cPartnerCopy`, `cPartnerPlayer`. `ReplayState.h` already holds these
rules as pure functions over bools; the plan composes them once.

- **Enforced by:** the compiler for the switch. `lint.py` (clang-tidy `readability-function-size`, statement and
  branch thresholds) as a ratchet: no function may grow past today's worst, and the list of exceptions only shrinks.
- **Cost:** per function; section 7 lists the twenty. Animation alone can go now: it touches no port signature.

### E. Dependencies are constructor arguments; the frame's order is written down

**Rule:** a service names what it uses in its constructor; nothing outside `game/` calls `ctx().at<>` or a `World`
service getter; `World::Step` calls each service's update in a written order.

Before (`movement/MovementService.cpp:270`, `characters/CharacterServiceSpawn.cpp:78`, `World::Step`):

```cpp
m_world.ctx().at<BodyService>().EndRagdoll(m_world.get<RemoteComponent>(entity).Id, ...);
m_world.ctx().at<MountService>().LinkPendingRides(acMessage.SessionId);
m_dispatcher.trigger(UpdateEvent(aDeltaSeconds));    // 26 listeners, in the order World::World made them
```

After:

```cpp
MovementService(Actors&, TransportService&, IActorMovement&, BodyService&, MountRides&, CopyClock&);
void World::Step(...) {
    m_transport.Update(d); m_session.Update(d); m_characters.Update(d); m_movement.Update(d); ...
}
```

`characters` and `mounts` use each other (8 and 6 lookups): the constructor makes the cycle a compile error, and the
fix is the small thing each needs (`MountRides`, a state holder both are given), not the whole service.
`HostGame`'s 70 function fields become interfaces the services implement (`struct IHostCrimeGame { virtual bool
JudgeCrime(...) = 0; }`): a missing one fails to compile instead of being a null `std::function` checked at use
(`m_game.AdvanceTime && ...`, `time/HostClock.cpp`), and `HostService::MakeAuthority` (196 lines of lambdas) goes.

Events stay for what they are good at: a hook's report from another thread (60 events), and the session's
lifecycle. A sync-to-sync event with one listener becomes a call.

- **Enforced by:** `check_layout.py`: `ctx().at<`, `ctx().get<` and `World::Get()` only under `game/` and
  `core/World*`; a feature folder may include another feature only if listed in a small table in the script (the
  dependency graph, written down; a cycle fails). The compiler for the rest.
- **Cost:** `game/World.cpp`, 41 constructors, about 400 lookup sites. Sync only: it can start now.

**Not a sixth pattern, a naming rule that E's check enforces:** every file in a feature folder is one of
`<X>Service`, `Host<X>`, `Guest<X>`, `I<X>` (port), `<X>Rules` (pure, no `World`), `<X>State` (a holder, no
port), `<X>Event`, `<X>Component`, or a declaration (A). 164 files have no kind today; most are rules or state
and need only the suffix.

## 4. Ownership in sync: three real functions

**Helps (pattern B): `InventoryService::Refresh` (`items/InventoryService.cpp:331`).**

```cpp
void InventoryService::Refresh(uint32_t aFormId) noexcept {          // before
    if (!m_actorBridge.IsActorCopy(aFormId))
        return Touch(aFormId);                // Touch asks IsActorCopy again
    if (const auto cId = Utils::GetSessionIdByFormId(aFormId))
        m_records.ApplyAgain(*cId, RecordKind::kItems);
}
// after: two classes, chosen where the event lands
void OwnItems::Refresh(Own aActor)   { m_touched.insert(aActor.Form); }
void CopyItems::Refresh(Copy aActor) { m_records.ApplyAgain(aActor.Id, kItems); }
```

**Helps a lot: `MovementService::RunRemoteUpdates` (`movement/MovementService.cpp:193`).** The view is copies; the
body proves it at `:247`, `:255` and `:297`, and `HoldCopy` at `:187`. After:
`for (Copy c : m_actors.Copies<Interpolation>())` and the body is `Seat(c)`, `FinishDismount(c)`, `Place(c, sample)`.
Four log branches go.

**Does not help: `CharacterService::OnCharacterSpawn` (`characters/CharacterServiceSpawn.cpp:61`, 173 lines).** It
is the change of side. `SetActorCopy` is at `:142`; `SetupActorFaceGen` and `PaintFace` must run before it;
`RemoteComponent` is added at `:207` after 15 acting calls. A `Copy` handle cannot exist for most of the function.
What helps here is D (it is a pipeline: wait until loadable, find or make the engine actor, mark it, place it,
dress it, register it) and a builder that returns the `Copy` at the end; not the token.

**Half helps: the partner in `AnimationSystem::Update`.** The partner of a pair may be this game's player, this
game's NPC, a copy, or absent. A proof for one side cannot be the parameter. The right type is the sum,
`enum class Partner`, decided once; `YieldPair(copy, own)` already takes both tokens where the answer is known.

`docs/design/ownership-inventory-sync.md` lists every acting call and its guard; I did not redo it. Its finding 2
(a held copy has no session id) and 3 (an actor in no session) are the cases a handle type must name:
`Held` is a third handle, not a `Copy` with an empty id.

## 5. The maps

### Anatomy by folder (files/lines per kind; counted by file name)

```
folder      service    host      guest    seam   port    rules   event   comp   other
actorstate  8/1454     2/92      -        -      1/78    -       3/51    1/12   1/21
animation   2/147      2/55      -        -      2/95    2/215   1/20    3/40   24/2870
characters  7/2275     6/1019    2/59     1/34   1/135   -       13/159  4/53   5/248
combat      4/417      8/395     2/80     1/16   1/75    2/141   4/64    1/13   3/183
core        10/1017    9/611     -        -      1/60    -       14/162  4/49   48/2786
crime       2/283      4/185     2/48     1/22   1/40    2/192   1/10    -      -
death       2/406      2/311     -        -      -       -       -       -      1/19
dialogue    4/742      4/953     2/266    -      2/155   1/149   2/44    -      4/73
followers   2/120      2/153     -        1/18   -       -       -       -      3/184
game        -          6/1128    2/196    1/33   -       -       -       -      3/411
items       2/880      4/536     -        1/41   1/22    -       6/114   -      8/357
join        6/1548     4/493     4/229    1/35   2/190   1/29    5/31    -      11/655
magic       4/1035     2/76      -        1/14   1/60    1/91    6/120   -      3/124
mounts      2/612      2/257     -        -      -       -       3/38    -      -
movement    2/382      2/86      -        -      1/48    -       -       1/33   7/311
physics     2/513      2/714     2/447    1/44   2/123   -       -       -      22/1888
ports       -          -         -        -      6/573   -       -       -      -
scripts     4/203      6/387     2/88     1/13   -       4/677   6/268   -      10/1016
time        6/337      8/572     6/355    1/33   1/30    -       2/23    -      -
tools       4/186      2/114     -        1/18   2/56    -       -       -      4/538
travel      6/630      6/561     2/103    -      -       -       4/37    -      2/156
world       2/136      4/383     3/430    1/48   -       2/112   4/61    -      5/168
```

(`game/`'s "host" column includes `HostService` and `HostAuthority`. "seam" is the `Host<X>Game.h` function bag.)

- **One recognisable anatomy** (service + Host + Guest + seam + port + rules, nothing else): `crime`, `time`,
  `combat`, `followers`, `travel`, `world`. These are the request-kind features.
- **Service-heavy, no guest part, all modes in the service:** `actorstate`, `magic`, `mounts`, `items`,
  `characters`. These are the state-kind features: the owner's half and the copy's half live in one class because
  every game runs both.
- **Their own anatomy:** `animation` (24 unnamed files: a replay engine), `physics` (22: an authority scheme and a
  playback), `scripts` (a call router), `join` (a state machine and a save store). These are streams, hand-over
  and the session: the kinds with no shared core.
- **`core/` holds five things:** the frame and wiring (`World`, `RunnerService`, `TaskQueue`, `WorldGate`), the
  network (`TransportService`, `HostNetwork`, `HostRouter`, `HostPlayers`, `Delivery`), the actor index and ids
  (`ActorIndex`, `SessionIds`, `FormIds`, `CreatedIds`, `ItemIds`, the three components), the replication core
  (`CopyRecords`, `CopyRecordsService`, `CopyClock`), and **features in disguise**: `CharacterRecords` and
  `PlayerOwn` (a player's saved character: join's), `RecipeBook` (items'), `HostChat`, `JoinRefusal`, `JoinStatus`
  and `LoadOrder` (join's), `PlayerService` (difficulty and looks: characters'), `SystemQuestBlob` (scripts'),
  `ItemsParts` (items'), and 9 player and session events that belong to death, travel and join.
  `core/World.h` forward-declares `TravelService` and `CharacterService` and has getters for them: the bottom
  layer names two features.

### Events (80; poster to listeners; "E:" is an engine hook, "P:" the plugin's UI)

Heard by many:

```
UpdateEvent           World::Step             26 services (order = construction order)
DisconnectedEvent     TransportService        24 (each clears its own maps)
ConnectedEvent        TransportService        10
GameLoadedEvent       E:LoadGameEvents        7   (Crime, GuestWait, HostService, Join, Steam, Travel, Wait)
MenuEvent             E:MenuEvents            7
ReferenceLoadedEvent  E:ReferenceEvents       6  (ActorValue, AiState, Character, Death, EffectVisuals, Items)
ActorRemovedEvent     CharacterService        3
```

Two listeners (13): `ActionEvent`, `Copy3DEvent` (Character to AiState and EffectVisuals), `ActivateEvent`, `ActorDeathChangeEvent`, `ContainerChangeEvent`,
`DifficultyChangeEvent`, `EquipmentChangeEvent`, `GameLoadFailedEvent`, `HealthChangeEvent`,
`InventoryChangeEvent`, `NewGameEvent`, `PlayerArrivedEvent`, `SpellCastEvent`. In six of them the second listener
is `GuestRecord` (the guest's saved character) or `HostService` (the host's rules hearing the host's own game).

One poster kind, one listener (about 55): a function call in disguise. From an engine hook (about 45) that is the
intended thread hop. **Sync to sync with one listener, which should be calls** (10): `ActorAddedEvent`
(CharacterService to itself), `CopyAiStateEvent` (AiState to GuestScene), `CopyHeldEvent` (Character to
GuestCopies), `FinePaidEvent` (Crime to HostAggro), `GameSavingEvent` (Save to HostService),
`PlayerLooksChangeEvent`, `PlayerRenamedEvent`, `PlayerRevivedEvent`, `PlayerTravelQueuedEvent`,
`SessionNoticeEvent` (9 posters to the UI: fine as an event).

Posted from both layers (the rule "a hook reports, sync decides" bent): `AiStateChangeEvent` (2 hooks and 3
services post it), `DismountEvent`, `WornResetEvent`, `PlayerProgressEvent`, `GameLoadFailedEvent`.

Longest chain found: two hops (`E:ReferenceEvents` to `CharacterService` to `ActorRemovedEvent` to three
services). No longer chain.

### Messages

- Host side: about 66 hand-written rules (`HostRouter::On`) in 30 host parts, 13 relays in 5. `HostDialogue` has 9
  rules, `HostItems` and `HostObjects` 5 each. One table, one mechanism: this side is fine.
- Guest side: a message is triggered on the same dispatcher as events, so a handler is a `Listen<NotifyX>`.
  114 registrations for 88 kinds. Heard by several: `NotifyCharacterSpawn` (6: EffectVisuals, CopyRecords,
  Character, Perk, ActorValue, Death), `NotifyRemoveCharacter` (5), `NotifyPartyGold`, `NotifyWaitState`,
  `NotifyRoutedCall` (3 each), 11 more with 2. The order among them is construction order again.
  `TransportService::m_messageHandlers` is only the opcode-to-trigger table plus two special cases.

### Dependencies (who looks up whom at run time; counted)

```
characters -> mounts(8) travel(5) animation(GraphStreams 4, GraphStreamService 1) movement actorstate magic
mounts     -> characters(ClaimService 2, CopyRecords 4)            cycle: characters <-> mounts
movement   -> mounts(2) animation(3) physics(1) characters         cycle: characters <-> movement
animation  -> physics(BodyService 1)
combat     -> characters(2) travel(1) core.session(2)
death      -> travel(2) core.session
followers  -> dialogue(2)
join       -> itself through World (JoinService 5, SteamService 5, SaveService 2), Transport 35 times
game       -> every service (HostService and GuestService: 78 lookups; the wiring, as intended)
core       -> SessionService TravelService CharacterService HostService   (the bottom layer looking up)
everyone   -> World.ActorIndex (58), World.Transport (68), World.GraphStreams (18), CreatedIds (11)
```

By `#include` there are 26 mutual pairs between folders; 13 are a port in `ports/` including its feature's types
and back (`ports/IActorBridge.h` is the union of nine feature ports), the rest are `characters` with `animation`,
`movement`, `mounts`, `magic`, `items`, `physics`, `travel`, `actorstate`; `combat` with `magic`; `movement` with
`physics` and `travel`; `death` with `travel`.

If constructors were explicit, the honest lists are short for most (transport, the actor index, one port), and long
for four: `CharacterService` (11 things), `HostService`, `MovementService` (6), `ActorValueService`.

### State: where an actor's facts live

- **Components (15):** `FormIdComponent`, `LocalComponent`, `RemoteComponent`, `PlayerComponent`,
  `HeldCopyComponent`, `KeptCopyComponent`, `WaitingFor3D`, `InterpolationComponent`, `RemoteAnimationComponent`,
  `LocalAnimationComponent`, `SpawnGraphStateComponent`, `OwnerPlaceComponent`, `FaceGenComponent`,
  `ActorValuesComponent`, `CombatComponent`. `LocalComponent` also carries `CurrentAction` and `LastSentRound`
  (animation's and movement's data on the ownership marker); `RemoteComponent` a `CachedRefId` beside
  `FormIdComponent`.
- **Maps inside services (about 50, by bare `uint32_t`):** ActorValue 8, Mount 7, Character 4, BodyService 4,
  Inventory 3, ActorState 3, Magic 2, EffectVisuals 2, and one each in a dozen more. Per-actor state that is not a
  component, so it is cleared by hand on remove, on disconnect and on a change of side (three chances to miss one).
- **On the engine's actor, through a port:** the replay step and pair stops (`IAnimationBody::Step`, `PairStops`),
  the copy flag (`IsActorCopy`).
- **The same fact twice:** is it a copy (`RemoteComponent` and the engine's flag; several sites ask both, and
  `ownership-inventory-sync.md` finding 4 says the second catches a reused form id); the last value sent
  (`ActorStateService::m_sent`, `AiStateService::m_sent` beside `CopyRecords::m_records`, which
  `DeclareIfChanged` in the same file uses instead); the form id (`FormIdComponent::Id` and
  `RemoteComponent::CachedRefId`); a copy's values (`ActorValuesComponent` and `m_copyValues`); the join's state
  (`JoinService::Step` and `JoinStatus::State`); the graph stream's actor (`GraphStreams::m_owned/m_copied` by
  form id beside the registry).
- **Keys:** the wire and the host's rules use session ids (and `ConnectionId_t`); ports use form ids; views use
  entities. Conversions: 70 `GetFormIdBySessionId`, 44 `GetSessionIdByFormId`, 102 `ActorIndex::BySession`,
  35 `ByForm`, 113 `ToGame`/`ToSession` (those two are a different, legitimate conversion: load orders).

## 6. What is already good (where the patterns come from)

- **`core/CopyRecords` + `HostRecords`** (pattern A's seed): one `Register(kind, apply, read)`, versions, merge,
  late join, wait-for-named. The only place a feature is a declaration.
- **`HostRouter`** (pattern B's seed): one table, `Relay<Request, Notify>(Delivery, actor)` checks at compile time
  that the payloads match and at run time that the sender owns the actor. Nothing like it on the receiving side.
- **`time/` and `crime/`** (pattern E's seed): `HostClock` (81 lines) is given exactly what it uses
  (`HostRouter&, HostNetwork&, const HostPlayers&, const HostTimeGame&`), registers its two rules, has one `Update`
  the authority calls in a known order, no `World`, no lookup. `GuestEye` is 20 lines: one message, one port call,
  and its destructor releases what it held. `CrimeRules.h` and `DetectionRules.h` are pure and tested.
  What they do that the others do not: constructor-only dependencies, one mode per class, a pure rules header,
  nothing keyed by an untyped id except the connection.
- **`animation/ReplayState.h`, `combat/HitRules.h`, `movement/CopyStep.h`** (pattern D's seed): decisions as pure
  functions with tests. The decisions are right; it is their callers that are tangled.
- **`encoding/`'s message definition** (`MessageOf<Payload, Opcode>`, fields listed once): the model for "declared
  once, the rest derived".

## 7. The worst functions

Twenty, by length and branches (lines / branch points). "Read" unless marked skimmed (control skeleton only).

```
 1 animation AnimationSystem::Update           299/90  two modes in one body; pair decision twice; phase
                                                       in ifs; partner's side as bools; run by movement
 2 game HostService::MakeAuthority             196/29  70 lambdas filling HostGame by hand (E removes it)
 3 characters CharacterService::OnCharacterSpawn 173/30 a six-stage pipeline in one body; the copy is made
                                                       mid-way
 4 physics PhysicsBodies::Take                 153/61  skimmed: actor ragdolls and loose references in one
                                                       loop, told apart by `cActor` in 9 ifs
 5 physics HostBodies::OnStates                143/48  skimmed: an authority state machine (retired,
                                                       superseded, resumed, accepted) as nested ifs
 6 movement MovementService::RunRemoteUpdates  129/40  interpolation, seat, ragdoll ease, capsule, physics
                                                       layers in one loop; proves "copy" three times
 7 items HostPartyItems::Change                111/60  skimmed: gift, guest arrival, gold, drop, sale as
                                                       early returns; `m_game.X &&` null checks
 8 physics GuestBodies::Update                 111/47  not read
 9 characters CharacterService::BuildAnnouncement 104/20 not read
10 physics HostBodies::Read                    100/42  not read
11 magic MagicService::ApplyQueuedEffects      99/25   not read
12 join HostSession::OnAuthentication          96/24   skimmed: a refusal cascade (fine), then three flows
                                                       (choose, world, join) that should split
13 animation GraphReplayer::Run                94/34   point load and op replay in one body; the clip wait
                                                       written before each
14 join SteamService::OnUpdate                 86/35   not read
15 items InventoryService::ApplyWorn           83/27   not read beyond its contract
16 scripts CodeReach Read                      80/40   not read (a decoder; its branching may be inherent)
17 join HostSaveTransfer::Update               79/40   not read
18 scripts PartyRules RouteOf                  77/80   skimmed: a pure rule cascade over a facts struct.
                                                       Long but honest: no engine, tested. Leave it.
19 join JoinService::OnUpdate                  72/32   creation polling, save-list limit, step timeouts
20 actorstate ActorStateService::TryApply      61/31   not read
```

Also: `dialogue/DialogueService::OnUpdate` (59/39), `travel/HostLeash::Update` (62/29), `magic/MagicService::
OnAddTargetEvent` (71/17) and `OnNotifyAddTarget` (68/21).

### The shape each named file should have

**`AnimationSystem::Update`** (pattern D; sketch in section 3). Four pieces: `StartInOwnersState` (the spawn
graph state), `FollowStream` (bookkeeping: kill beside the graph, stand up, knock down, flags), `ReplayActions`
(the phase switch), and one pure `PairPlan`. `EndYieldedPair` (lines 48-62) is its own step. The class is called
by `MovementService`; it should be its own update. `AnimationSystem::Serialize` writes an owner's *movement*
snapshot (cell, position, rotation) and moves its actions: it belongs to movement's snapshot writer.
`TargetToNetwork/FromNetwork` are id conversions that pattern B's handle removes.

**`GraphStream.cpp`** (765 lines, three classes; `GraphRecorder` and `GraphReplayer` are sound). `GraphStreams`
has about 45 methods, all `(uint32_t aFormId, ...)`: each finds `Owned` or `Copied`, locks it, does three lines.
Shape: two handles, `OwnedStream& Owned(Own)` and `CopyStream& Copied(Copy)`, with the methods on them; the 45
lookups become two. `Copied`'s six flags are one state: `enum class { AwaitingPoint, OnStream, HeldOwnBody,
HeldForPair{after, played}, WrongProject }`, with `Load`, `HoldWhile`, `HoldUntilPoint`, `ShouldAsk` as its
transitions in one place (today each re-derives the state from the flags). `Run` splits into `LoadPoint` and
`ReplayOps` with one `ClipsHeld()`.

**`InventoryService.cpp`** (729 lines) is three programs: `OwnItems` (touch, read, declare: about 120 lines, a
pattern-A declaration with `Reads::On<...>` for its four events), `CopyItems` (apply the part, wear, retry: about
250, the declaration's `Apply` returning `Applied::Later`), and `PartyStore` (party items and gold: about 250, a
request-kind feature with its own guest part). `RunNakedNPCBugChecks` is a once-a-second poll of every actor,
inherited; it is a fourth thing. The two `std::function` seams for the host go with pattern E.

**`CharacterServiceSpawn.cpp`** (637 lines): `OnCharacterSpawn` as a pipeline of named stages,
`Loadable? -> FindOrMake -> MarkCopy -> ApplySnapshot -> Place -> Dress -> Register`, each a function, the last
returning the `Copy`. `m_pendingSpawns` is "wait until loadable"; `m_pendingCommanders` and
`MountService::LinkPendingRides` are "wait for the actor named", which the core owns under B. The fields six
services read out of `NotifyCharacterSpawn` become their own record parts under A, and the function shrinks to
existence and placement, which is all `characters` should own.

**`JoinService.cpp`** (683 lines) is the most readable of the five: it has a `Step` enum and a `To()`. Its problem
is 13 loose members that are each valid in some steps only (`m_choose`, `m_pickFirst`, `m_chosen`, `m_partyReload`,
`m_reached`, `m_tries`, `m_createdCharacter`, `m_joinedCharacter`, `m_brought`, `m_save`, ...), and three flows
through one machine (join, party reload, reconnect). Shape: `std::variant<Idle, Connecting, Choosing, Receiving,
Loading, Placing, Joining, Reconnecting>` with each step's data inside it and one `std::visit` for timeouts;
`Step` and `JoinStatus::State` become one enum (the status is derived). The transfer is already split out
(`SaveTransfer`, `GuestSaves`, `SaveStore`): good.

## 8. Dead and duplicated (counted; verify each before deleting)

- **Port methods with no caller in sync** (23). Only the harness calls: `IActorIdentity::GetActorFaceTints`,
  `IFormBridge::GetObjectLockLevel`, `IsLoadDoor`, `IsObjectBaseFormType`, `SetObjectLock` (test code widening a
  production interface, against the engineering rule). No caller found anywhere: `IFormBridge::GetGlobalValue`,
  `IPlayerBridge::GetGreetDistance`, `GetPlayerActorValue`, `BodyService.h`'s `Simulates`. Only tests:
  `IActorAnimation::LoadActorGraphState`. Called only from the engine side (a port sync does not use; the name may
  match another type's method): `GetCommandingActor`, `IsBleedingOut`, `GetCombatTargetFormId`, `IsWeaponDrawn`,
  `GetCastingSpellFormId`, `IsAnimationGraphReady`, `KeepMotion`, `SetReferences`, `GetLoadedMods`, `EquipShout`,
  `EquipSpell`, `GetCurrentWeatherId`, `GetRealFrameSeconds`.
- **An unused include:** `MovementService.cpp` includes `Copy3DEvent.h` and does not use the event.
- **Duplicated, feature by feature:** the last-sent cache (about 10 classes); retry-until-settled (about 5);
  pending-until-the-actor-exists (about 6 maps in 4 classes, beside `CopyRecords::WaitFor`); "is this a player" spelled three ways
  (`== GetPlayerFormId() || IsOtherPlayer()`, `PlayerComponent`, `0x14` literal: 54 uses of `0x14`);
  `ActorEquipShout` on two ports (the inventory doc's finding 7); two enums for the join's state; throttles by
  hand (`m_lastNakedCheck` and others).
- **Thin services** that are one handler: `CommandService` (27 lines), `SystemQuestService` (33),
  `TimeScaleService` (34), `MapService` (56). Under B they are table rows.
- I found no unused service, component or event type beyond the above. Every header is included somewhere.

## 9. Tests beside the code: what a move costs

63 files, 7,100 lines in `Code/sync` (animation 15, core 10, scripts 7, join 6, world 4, the rest 1 to 3).
`engine/`, `plugin/` and `harness/` have their own beside their code (same glob); I did not count them.

A move to `Code/tests/sync/<feature>/` touches:

- `Code/tests/client/xmake.lua:9`: the glob `../../sync/**_tests.cpp` becomes `../sync/**.cpp`.
- `Code/sync/xmake.lua` and `Code/plugin/xmake.lua:31`: the `|**_tests.cpp` exclusions can go (for sync).
- `scripts/lint.py:103` (`TESTS` regex): already matches `^Code/tests/`; nothing to do. `scripts/dead_code.py:22`
  already skips `Code/tests`. `scripts/test_lint.py:46` uses `Code/sync/a_tests.cpp` as a fixture string.
- `scripts/check_layout.py` does not mention tests: today a test in `Code/sync` is checked as a sync file (it
  cannot include the engine). After a move that check is gone unless a rule for `Code/tests/sync` is added.
- Docs: `CLAUDE.md` (the `UnitTests` bullet), `docs/design/testing.md:11`, `docs/architecture.md` (its crime
  listing shows `CrimeRules_test.cpp`, already the wrong name), a comment in two xmake files.
- Includes are `<feature/X.h>` everywhere, so no test source changes. `git mv` keeps history.

What it breaks: nothing in the build. What it loses: seeing at a glance that a rule has a test, and the layout check above. What it gains: a feature folder that is only
production code (animation drops from 51 files to 36). Chromium and Abseil keep tests beside the code; LLVM keeps
a mirrored tree. A middle form: `Code/sync/<feature>/tests/`, one line in each glob, the layout check unchanged.

## 10. How others structure this

- **Bevy replication crates** (bevy_replicon, lightyear, naia). A replicated component is registered once
  (`app.replicate::<T>()`; lightyear: `.replicate().predict()`), and role is a marker component systems filter on
  (`Replicated`, `Remote`, `Predicted`, `Interpolated`, `Controlled`). Client and server code are separate system
  sets under run conditions; a host adds both plugin groups. naia adds a `Delegated` state where the server grants
  and revokes a client's authority. This is patterns A and B: the per-feature send code becomes a registration
  table and "ours or a copy" becomes the query's filter.
  <https://docs.rs/bevy_replicon/latest/bevy_replicon/> ·
  <https://cbournhonesque.github.io/lightyear/book/print.html> · <https://github.com/naia-lib/naia>
- **Bevy on events and order.** Bevy 0.17 split `Event` (observed, order "arbitrary", make "no assumptions about
  execution order") from `Message` (buffered, read by systems that are ordered explicitly). Nystrom's Event Queue
  chapter is the standard critique of a central bus: handlers that post create loops, and state has moved on by
  handling time. That is pattern E: explicit order where order matters, events for real one-to-many.
  <https://bevy.org/news/bevy-0-17/> · <https://gameprogrammingpatterns.com/event-queue.html>
- **Tilted Online today.** 23 services built in one `World` constructor into the registry context, each
  connecting itself to the dispatcher in its constructor (about 27 connections in its `CharacterService`), actors
  split by `LocalComponent`/`RemoteComponent`, other services reached through `World` getters. The shape audited
  here is inherited unchanged; upstream offers no later structure to borrow.
  <https://github.com/tiltedphoques/TiltedEvolution/tree/master/Code/client/Services>
- **Source and Unreal.** Source declares each entity's networked fields as a send table (`SendProp...`) with a
  matching receive table; the engine diffs and sends, with no per-feature code (the Valve wiki page did not open;
  from search excerpts). Unreal: `UPROPERTY(Replicated)` registered once, `OnRep_X` as the copy's apply, and three
  roles (`Authority`, `AutonomousProxy`, `SimulatedProxy`) that map onto host-owned, own player, copy. Pattern A.
  <https://dev.epicgames.com/documentation/en-us/unreal-engine/replicate-actor-properties-in-unreal-engine> ·
  <https://dev.epicgames.com/documentation/en-us/unreal-engine/actor-role-and-remote-role-in-unreal-engine>
- **Fiedler.** In "Networked Physics in Virtual Reality" authority and ownership are two per-object sequence
  numbers sent with the state, arbitrated by the host: authority is data on the object, not a check scattered in
  code. `physics/BodyAuthority` already follows it; `HostBodies::OnStates` is where it reads worst.
  <https://gafferongames.com/post/networked_physics_in_virtual_reality/>
- **Factorio.** Only input actions enter game state; tests in tiers from mocked units to whole small maps run for
  ticks and compared, with the simplest failing case reported first. The project's four tiers already follow it.
  <https://factorio.com/blog/post/fff-60> · <https://factorio.com/blog/post/fff-76>
- **Typestate, capability tokens, parse-don't-validate.** A zero-sized type with a private constructor is proof a
  check was made; King's point is to do the check once at the boundary and keep the result as a type, because a
  validator throws away what it learned. Sync's 59 make-and-use proofs are validation; pattern B is the parse.
  <https://lexi-lambda.github.io/blog/2019/11/05/parse-don-t-validate/> ·
  <https://cliffle.com/blog/rust-typestate/>
- **Service locator.** Nystrom: dependencies vanish from signatures and construction order becomes hidden
  coupling; pass the object, keep a locator for ambient things like logging. Bevy's system parameters are the
  declared form. EnTT documents `ctx()` only as a typed bag. Pattern E.
  <https://gameprogrammingpatterns.com/service-locator.html>
- **Test placement.** Chromium: unit tests "in the same directory as the functionality they're testing"; LLVM: a
  separate `unittests/` tree by library. <https://chromium.googlesource.com/chromium/src/+/HEAD/styleguide/c++/c++.md>

## 11. The work, as few PRs as honesty allows

The hook conversion and the engine split are queued ahead and own `Code/engine` and the bridges. "Sync only" below
means no port signature changes, so it can run beside them.

1. **Wiring (E).** Constructor arguments, the written frame order, sync-to-sync events to calls, the dead list of
   section 8, `check_layout.py`'s lookup ban and feature table. Sync only. Large, mechanical, behaviour unchanged.
   Everything after reads better for it; do it first.
2. **Animation (D).** `AnimationSystem` into `CopyAnimation` (three bodies and a plan), `GraphStreams` handles and
   the copy stream's state enum. Sync only (the port stays). Independent of 1 except `World.cpp`; can run beside it.
3. **The state core (A).** `CopyRecords` grows the trigger, the compare and the retry; then features move onto it
   in the same PR or one follow-up each: actorstate, effect visuals, items (the three-way split), mounts' ride,
   looks. Needs 1. Changes messages (golden bytes), so not beside another wire change.
4. **The receiving table and handles (B).** `Copy`/`Own`/`Held` handles, `On<Notify>(actor, side, missing)`, the
   one wait queue; every guest-side handler. Needs 3 (it shares the wait queue) and the passkey on `Copy()`/`Own()`
   touches `IActorIdentity`, so after the engine split or coordinated with it.
5. **`HostGame` as interfaces (E, second half)** and `MakeAuthority` gone. Touches the fakes in `GameTests` and
   `HostAuthorityTests`. After 1; independent of 3 and 4.
6. **Typed ids (C).** One scripted change per id type across sync, ports, bridges and fakes. After the engine
   split. Last, because 3 and 4 remove half the sites it would touch.
7. **The remaining long functions (D)**: spawn pipeline, join's variant, movement's loop, physics' two. One PR per
   feature, each behind its GameTests flows. Physics only after someone reads it (section 13).

Parallel now, without conflicts with the engine work: 1, 2, and 3's core. Not parallel: 4 and 6.

## 12. Open questions, with a recommendation each

1. **Tests beside the code?** Recommend `Code/sync/<feature>/tests/`: the folder reads as production code, the
   test stays one click away, the layout check is unchanged. A full mirror under `Code/tests/sync` is the second
   choice and needs the new layout rule.
2. **Polling in a declaration (`Reads::EveryFrame`)?** Recommend allowing it, named, and listing every use in the
   doc for A; convert to `Reads::On<Event>` per feature as the hook exists. It is today's behaviour made visible.
3. **Are streams a fourth core, or three features?** Recommend leaving the three as they are for now and only
   sharing the buffer-and-playback-tick part (`CopyClock` plus one sample queue) if a fourth stream appears. They
   differ in what a sample is far more than state kinds do.
4. **Should `characters/` keep ownership hand-over (`ClaimService`, `HostClaims`, `Lease`, `GuestCopies`)?**
   Recommend a folder of its own (`ownership/`): `characters` is 3,982 lines and the hand-over is the part with
   its own protocol.
5. **`core/` split?** Recommend `core/` keeps the frame and ids; `net/` takes transport, router, players;
   `replication/` takes records, the clock and the new tables; the features in disguise go home. Only moves, in PR 1.
6. **One dispatcher for events and messages?** Recommend separating them with B: messages go through the table
   (which needs the actor), events stay on the dispatcher.
7. **Record kinds as an enum on the wire or the declaration's type?** Recommend keeping `RecordKind` explicit: it
   is the wire's, and an explicit number survives reordering.

## 13. What I did not read

- **Read in full:** `AnimationSystem.cpp`, `World.cpp`, `World.h`, `CopyRecords.h`, `HostRouter.h`,
  `ActorProof.h`, `ActorIndex.h`, `SessionIds.cpp`, `PerkService.cpp`, `ReplayStep.h`, `IAnimationBody.h`,
  `HostClock`, `GuestClock.cpp`, `HostEye.cpp`, `GuestEye.cpp`, the `Host*Game.h` seams read.
- **Read in large part:** `InventoryService` (header, and all but the party-item functions and `ApplyWorn`),
  `CharacterServiceSpawn.cpp` (`OnCharacterSpawn`), `JoinService` (header and `OnUpdate`), `GraphStream`
  (header's second half, `Run`, the copy-state methods), `MovementService::RunRemoteUpdates`,
  `ActorStateService.cpp`, `HostService::MakeAuthority` (first 50 lines).
- **Skimmed (control flow only):** `PhysicsBodies::Take`, `HostBodies::OnStates`, `HostPartyItems::Change`,
  `PartyRules RouteOf`, `HostSession::OnAuthentication`.
- **Not read:** all of `dialogue/`, `death/`, `followers/`, `travel/`, `tools/`, `world/` beyond one header;
  `physics/` beyond the skims (its 3,700 lines are the largest unread risk: the claims about it are from structure
  and names); `scripts/` beyond `RouteOf`; `magic/` and `combat/` services; `ActorValueService.cpp` beyond its
  function list and header; `ClaimService`, `HostCharacters`, `HostClaims`; `MountService.cpp`; every test file;
  the engine's bridges (how a port is implemented).
- **Counted, not verified by reading:** the event poster map (a regex over constructions; a poster through a
  variable of another name would be missed), the message kinds in section 1, the dead port methods in section 8
  (a same-named method on another type would hide or fake a caller), the file kinds (by file name).
- The measure "essential lines against plumbing" was made on one feature (`PerkService`) and estimated for
  `InventoryService`; it is not measured for the rest.
- `docs/design/ownership-inventory-sync.md` was taken as correct for the list of acting calls; I did not recheck it.
- Section 10 was gathered by a research sub-agent; it reported which pages it opened and which it could not (the
  Valve wiki, lightyear's authority transfer, Bernhardt's talk), and the paragraphs keep those limits.
