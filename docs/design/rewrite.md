# SkyrimCoop rewrite design

## One page to start

```text
                   Ben taps a cup Ana is holding
                                |
                   Ben's game reports the tap
                                |
                host orders it with everyone's input
                                |
                   is that cup still available?
                       /                   \
                     yes                    no
                      |                      |
             end Ana's grip once       refuse the take
             give Ben the cup
                      |
             all games clear the floor
                      |
             later arrivals see no cup
```

```text
host rule       May Ben take the cup?      Read the cup and Ben's life.
local rule      What must happen next?     Release this grip, then remove.
adapter         What did Skyrim do?        Read the handle and the object.
local rule      Is there work left?        Stop, wait or take the next step.
```

Skyrim runs the world on the host. Each player's game runs that character. Whoever moves a body supplies its motion. One host orders contested actions, including the host player's. Ana's last motion report cannot put the cup back.

**The handler pattern is mandatory.** A named pure function reads records, IDs and observations and returns an answer. The feature finds the records and applies the answer. This works for both host decisions and the order of local engine calls. A hook intercepts a call. An adapter performs the native work. The engine folder describes Skyrim itself.

**One cutover.** Replace all co-op logic in place, including decisions in hooks, bridges and engine helpers. Preserve useful native mechanics, hook installation, Wire, transport, harness behavior and test cases. Retire the old implementation even if the tree temporarily breaks.

| Read in this order | What to look for |
|---|---|
| [Architecture](#architecture) | §1 folders and enforcement, §2 [one cup](#one-cup-from-input-to-skyrim), §3 execution and lifetime |
| [Worked examples](#worked-examples) | §4 [mounts](#4-mounts-and-passengers) and §5 [kill moves](#5-the-same-pattern-for-a-kill-move) follow one pattern |
| [Shared gameplay](#shared-gameplay) | §§6–9 items, scripts, party, arrival and cooperation |
| [Implementation](#implementation) | §§10–11 harness, build order, ownership and evidence |

Use the [requirements](../requirements/README.md) for R and E references. This is the target design. The [architecture guide](../architecture.md) covers the working code and the current cutover. C++ sketches omit includes, codecs and unrelated fields. Source references to the previous implementation refer to `dc4d621a2` unless stated otherwise.

## Architecture

### 1. A feature owns its decisions

```text
                native adapter      fake adapter
                        \             /
                       observed facts
                             |
                 feature reads its records
                             |
                     named pure handler
                             |
                 feature applies the answer
                             |
               native work? report what happened
```

```text
host       DecideBoard      -> permission or refusal
rider      ResolveSeat      -> wait or report result
host       ResolveBoarding  -> publish or release
```

#### Files and dependencies

```text
Code/
  engine/                       Skyrim types, addresses and native calls
  hooks/Intercepts/Mounts.cpp   installation and interception
  adapters/Mounts/              native observations and operations
  sync/
    game/                       construct features and connect entry points
    core/                       inbox, identities, time and delivery
    party/                      shared player and reward rules
    copy/                       presentation of another game's actors
    mounts/
      MountTypes.h              values a handler can read or return
      MountPort.h               the few operations real and fake games supply
      Mounts.h                  feature entry points and owned records
      Mounts.cpp                collect records, call handlers, apply answers
      rules/
        Boarding.cpp            DecideBoard, ResolveBoarding
        Passenger.cpp           ResolveSeat, DecidePassengerSeat
        Dismount.cpp            DecideRideEnd, DecideRefusedRide
  encoding/{Values,Messages}/   shared wire values and directional messages
  network/                      transport
  harness/                      test commands and observations
  plugin/                       construction, lifetime, UI and save entry
  tests/
    unit/mounts/                handler and sequencing cases
    host_authority/             multiple senders, one host
    games/                      whole-game smoke flows
    fake/                       fake implementations of feature ports
```

A small feature can fit in `travel/Leash.h`, `travel/Leash.cpp` and `travel/rules/Leash.cpp`. Add a port only for an external operation. Group related intercepts. No required base class, registry or file count. Tests live under `Code/tests/`.

`plugin/` supplies real adapters. Tests supply fakes. In both builds `sync/game/` connects features. Dependencies run from game to features, then down to party helpers, core and encoding values.

| Location | Allowed work | Boundary |
|---|---|---|
| `engine/` | Native layout, typed entry points, offsets, engine-only invariants | No co-op types, network or gameplay policy |
| `hooks/` | Detour, original call lifetime, forward a question, report an event or apply the answer | No roster reads, winner selection or gameplay state |
| `adapters/` | Resolve handles, read native facts, run approved mechanics on the right thread, translate results | Engine and narrow value, callback and port headers. No feature stores or authority decisions |
| `sync/<feature>/rules/` | Named pure handlers decide timing, eligibility, attribution, refusal and cleanup | Values, pure core helpers and party rules only |
| `sync/<feature>/` | Own records, index by ID, drive handlers, apply typed results, publish changes | Public core and party APIs, own types and port. No Skyrim headers or another feature's private state |
| `sync/game/` | Construct features, connect typed calls and schedule the update | No gameplay choices. No feature imports game |
| `sync/core/` | Authenticate, route by role, queue work and supply common mechanics | No imports from features or game |
| `encoding/` | Define portable values, messages and codecs | No dependency on sync, hooks or engine |
| `tests/` | Exercise public inputs, pure functions and fake operations | Production never includes tests |

**Who runs it.** Host entries receive authenticated requests and decide world changes. Guests report local actions and restore the host's state. Every game handles local input, native questions and presentation. Only the host gets shared write access. Its player takes the same input path.

**Where a decision belongs.** `OnTake` receives the message, `DecideTake` decides, `ReleaseGrip` operates on Skyrim. Reserve `On…` and `Handle…` for dispatch. A feature can switch on a returned operation. A branch on the horse's occupant belongs in `rules/`. A missing record is also a fact for the handler.

#### What enforces this

```text
          compiler sees narrow include paths
                          |
            layout check covers dependencies
                          |
          lint catches misplaced gameplay logic

for each production file reject forbidden imports and misplaced tests
for each hook allow interception, forwarding and application of the answer
```

1. In Xmake, isolate engine, hooks, adapters, pure handlers and feature code. Compile all handler sources with one small configuration. Keep hook initializers linked. Remove broad forced headers and the catch-all `Code/` search path. The present `SyncPch.h` and shared hook/plugin build defeat this isolation.
2. Give handlers const records or read-only spans and typed return values. Use distinct ID types, exhaustive switches and `[[nodiscard]]`. Keep mutable stores, clocks, service locators, ports, native pointers and network connections out of handler inputs. Pass the observed time as a value.
3. Retain the `core` and `game` checks in `scripts/check_layout.py --strict`. Add rules for adapters, private imports, test placement and relative includes. Allow explicit public value headers. Use existing lint for direct service lookups, mutable statics and gameplay branches in forwarding hooks. Retain `check_copy_flag.py` for presentation boundaries.
4. Keep one positive and one negative example per important boundary in existing checker tests. Reuse compiler diagnostics. Avoid a custom dispatch framework, compile-failure suite or second whole-tree analysis. Measure incremental compilation and lint before adding costly checks.

A compiler cannot tell if a fact was deliberately omitted. Review each example from native observation to final handler. Reject names like `sameGrant` when computing that answer is the decision under review.

### 2. What the shared core actually does

```text
          host input       guest input
                  \         /
                one host inbox
                      |
             read current state
                      |
           install edit or pending action
                /                  \
        deliver change        native operation
                                      |
                               observe and decide

for each input in receipt order
    validate sender, world and payload
    let the feature judge rights and current state
    install the result before observers or Skyrim run
```

#### Vocabulary and header sketch

| Word | Meaning |
|---|---|
| Player | One live session participant. A fresh join gets a fresh identity. |
| Character | The durable person selected in the join picker. One account can have several. |
| World | One running load. `WorldId` changes on every load. The durable identity used by the character picker is separate (§8). |
| Subject | A particular actor, object or other thing in that world. A reused form number alone is insufficient. |
| Life | One incarnation of an actor, through death. Raising the same actor starts another. |
| Action | One attempt or ongoing activity, such as a ride, pair, press or trip. End it by its ID. |
| Claim | Who controls a contested resource for an action, until its release. |
| State | What is true now. Includes absence and actions still in progress. |
| Event | A particular occurrence to show or apply once. A later arrival skips past events. |
| Sample | A dated replaceable reading such as a pose. |
| Step | The current choice or phase within an action. |
| Handle | A short-lived local Skyrim reference. Resolve again after native changes. |

Use `encoding/Values/` for IDs and values shared with Wire. Pure handlers consume these plain values. Keep local-only records in the feature. The authenticated sender comes from the connection or the host player's local input.

```cpp
enum class PlayerId : std::uint32_t {};
enum class CharacterId : std::uint64_t {};
enum class WorldId : std::uint64_t {};
enum class SubjectId : std::uint64_t {};
enum class LifeId : std::uint32_t {};
enum class ActionId : std::uint64_t {};

struct ActorLife
{
    SubjectId actor;
    LifeId life;

    bool operator==(const ActorLife&) const = default;
};

struct Claim
{
    SubjectId subject;
    PlayerId writer;
    ActionId action;
};
```

The session stamps the world on requests, results and motion. The host assigns shared action IDs. Before acceptance, correlate a press with the sender and its local number. Map placed objects by plugin and form, generated subjects by creation and exterior cells by worldspace and coordinates. Retire mappings on removal. Keep native handles out of messages and saves.

**One writer.** A serial gameplay update (§3) owns the records. For a synchronous choice read once and apply once. For work spanning calls remember just the identifying facts. Install pending work before entering Skyrim. Read fresh records when a callback or return arrives. A nested detach may already have ended the action.

#### One cup from input to Skyrim

```text
             Ben taps a cup Ana holds
                        |
             host calls DecideTake
                        |
              record one transfer
                  /          \
          other games      Ben's game
          end grip         run native pickup
          remove cup       read back his bag

on activation distinguish tap from hold before native pickup
on each game reconcile local Skyrim with the accepted values
on arrival install those same values quietly
```

**Calls a feature makes.** Use the existing `encoding/Wire/Message.h` directions. Declare named messages in `encoding/Messages/` using `MessageOf` and build them with `MessageFrom`. A rule receives the plain payload. Session services in `sync/core/Session.h` copy or encode before returning and never invoke observers inline.

```cpp
struct Input
{
    void Send(const RequestMessage& request);
};

struct HostOutput
{
    ActionId NewAction();
    void Publish(const NotifyMessage& change);
    void Broadcast(const NotifyMessage& event, PlayerId except = {});
    void SendTo(PlayerId player, const NotifyMessage& answer);
};

struct Snapshot
{
    PlayerId recipient;
    void Add(const NotifyMessage& current);
};
```

`Send` queues even the host player's request. `Publish` sends durable changes to current players and retains them for arrivals after capture. `Broadcast` reaches current players only, including local presentation unless excluded. `SendTo` is private. Only host entries get `HostOutput`. Use `NewAction` for work that outlives the turn. Expose separate typed motion calls for replaceable poses, `SendPose(const RequestPose&)` and `RelayPose(const NotifyPose&)`, with writer validation between them.

Features own state. `WriteSnapshot` adds current rows for one recipient at §8's save boundary. Each message has its natural key, such as a hold for bounty, a quest for stage, or no key for the single clock. Live edits can use those same messages or combine related changes. Only current recipients get one-off events. There is no parallel state database.

**One ordinary, stackable cup.** The [pickup intercept](../../Code/hooks/Intercepts/Pickup.cpp) receives Skyrim’s
own attempted pickup. A held Activate already ran Skyrim’s grab logic. The hook forwards the result so a
failed hold cannot turn into a tap on release. The [game loop](../../Code/sync/game/Game.cpp) samples the
actual hand between frames. The fake drives these same inputs.

The [host](../../Code/sync/inventory/HostPickup.cpp) identifies Ben from the connection and checks his
eligibility and the previous decision before asking Skyrim for the stack. The
[rule](../../Code/sync/inventory/rules/Pickup.cpp) compares that stack with the one Ben saw and checks how
many he already holds. It names the winner or returns the refusal, including the host’s stack on a mismatch.

```cpp
std::variant<Taken, Unavailable> DecideTake(PlayerId aSender, const Taker* apPlayer, const LooseItem* apItem,
                                            const Take& aTap, int32_t aHeld)
{
    if (const auto reason = RefuseTap(apPlayer, apItem, aTap))
        return Unavailable{aTap.object, *reason};
    if (!apItem || !apItem->item.WellFormed() || apItem->count <= 0)
        return Unavailable{aTap.object, Reason::Gone};

    Quantity stack{apItem->item, apItem->count};
    if (aTap.seen != stack)
        return Unavailable{.object = aTap.object,
                           .reason = Reason::DifferentStack,
                           .roll = RollCorrection{aTap.actor, aTap.seen.item.base, std::move(stack)}};
    if (aHeld > INT32_MAX - stack.count)
        return Unavailable{aTap.object, Reason::Overflow};
    return Taken{apItem->object, apItem->grip, aSender, std::move(stack), aTap.theft};
}
```

For an ordinary cup the host ends the grip, retires the reference, credits the whole stack and publishes
one `NotifyTaken`. A quest-bound item waits for its native transfer to succeed. An absent reference accepts
no further motion. A late arrival receives the current state. A mismatch can trigger a fresh request only
if a leveled base explains the difference.

**Local operation.** [Objects.cpp](../../Code/sync/inventory/Objects.cpp) keeps the pending operation, grip
claim and pose work together for each reference. To clear a hand, the handler takes the hand observed now
and the specific press that was refused. An accepted pickup ends any grip on that cup.

```cpp
ClearStep DecideClear(SubjectId aId, const LocalObject& aSeen, std::optional<NativeGrip> aHand,
                      std::optional<NativeGrip> aRefused)
{
    // A refused press cannot clear a later one. A taken item must leave every hand.
    if (aRefused && aHand != aRefused)
        return ClearStep::Done;
    if (aSeen.held == aId)
        return aHand && aHand->object == aId ? ClearStep::Release : ClearStep::WatchGrip;
    if (aRefused)
        return ClearStep::Done;
    if (!aSeen.inWorld)
        return ClearStep::Wait;
    return *aSeen.inWorld ? ClearStep::Remove : ClearStep::Done;
}
```

A missing reference waits for appearance. If Ana now holds a plate, leave it alone. When the cup is free,
the [winner](../../Code/sync/inventory/Pickup.cpp) calls the [original pickup](../../Code/adapters/Inventory/PlacedItems.cpp)
once after rechecking the reference, count and extras. The other games remove it. Ben’s game compares
all stacks of the same base before and after the pickup, then reports any script or equip changes.
Retry a blocked read separately. Calling 40533 twice can add an already deleted item again.

For a carry, [Hand.cpp](../../Code/sync/inventory/Hand.cpp) sends the held body’s transform and a reliable
release. A grip reply can arrive after the player has already let go. Send the release with its assigned
action before claiming a different object. The receiving game restores the original motion type before
removal and on disconnect. See the [transport cases](../../Code/tests/games/transport_flows.cpp).

**When Skyrim decides the result.** An aliased quest item needs an actual transfer (items E4).

```text
      complete cup record                 aliased item in a chest
               |                                    |
        accept and publish                   mark move pending
               |                                    |
       match local Skyrim                  move real list to target
                                                    |
                                          read both holders again
                                                    |
                                         decide and publish result
```

```text
on request    remember action, source, target and observed item
on competing take   keep that item in host order, leave chest usable
on native result    compare action, holders and actual transfer
on confirmed move   record the move once, then release dependent events
on refusal          refresh the source and continue with the next request
```

Follow `sync/items/HostItems.cpp` and `hooks/Bridges/HostEngine.cpp`. Moving the Golden Claw's actual list to the player advances the quest to stage 40. Deleting and recreating can leave it at 30. Read partial or uncertain results back before deciding what remains. Never retry a mutation blindly. Keep pending state specific to that move.

**Acceptance.** Keep both refused grabs in `tests/games/physics_flows.cpp`. Their descriptions mention activation but the assertions cover grabs and grip ownership. Exercise an actual tap separately and require success (physics R2). Try two taps, a blocked hold, changed grip, old motion and late arrival with both host roles. Expect one credit, no loose cup and no release of the plate. Check sender and old life in `tests/host_authority/item_tests.cpp`. Model refusal, reentry and the alias event in `container_transfer_flows.cpp`.

#### Five rules built once

| Requirement | Shared mechanism | Example |
|---|---|---|
| Same on every game R1–5 | Current state and its writer. Host publishes the selected world roll. | Merchant stock and NPC actions |
| Arriving later R1–6 | Install a snapshot quietly, then consume the changes that followed it. | Join a moving ride at its present pose |
| Once R1–4 | Compare against the current action, life or step. Apply the consequences together. | Two presses cannot spend one dialogue step |
| Own game first R1–5 | Start permitted local actions immediately. Order shared results on the host. | Local swing, host decides the pair |
| Close enough R1–6 | Dated motion, common playback time, discontinuities and final rest. | Horse, riders and ragdolls |

**Delivery.** Use the existing reliable ordered path for requests, results, births, removals, state, events, changes of writer and final rests. Preserve order through all queues. Use unreliable delivery for replaceable motion. Drop poses from a previous writer or an ended claim. See `network/EnetLink.cpp` and `hooks/Bridges/SteamBridge.cpp`. No extra packet acknowledgements, per-recipient order or global duplicate-request table.

**Animation inputs are ordered work.** Carry graph operations and their update numbers reliably. Apply events at the owner's update tick, even when the following update is in the next batch. A gap invalidates dependent operations. Resume from a fresh graph sync point and its following inputs. Keep graph updates separate from interpolation of replaceable positions. See `sync/animation/{HostGraph,GraphStream}.cpp` and `copy_playback_flows.cpp`. §4 uses this clock for the saddle.

**Once per action.** Two callbacks can report one blow. A predicted swing can return as a confirmed swing. Match them at the owning action. Retain effects for temporarily unavailable targets until the matching subject returns or is retired. A dropped connection ends membership immediately.

**Scale.** Start with plain roster loops for decisions in typical parties of two to eight. Keep Steam's lobby capacity (`encoding/PartySize.h`, session R6). Avoid network waits and engine calls under shared locks. Use direct lookups for a known subject. Measure expensive repeated callbacks before adding spatial indexes, special queues or relevance limits.

**Checks.** `tests/host_authority/router_tests.cpp`, Wire round trips and `tests/games/` flows for stale releases, two distinct callbacks, a lost motion sample before rest and a load with work outstanding. Validate before observers. Today's `HostRouter::Dispatch` can run watchers before a rule rejects the input.

### 3. Hooks, native operations and copies

```text
               hook forwards the callback
                           |
                adapter captures live facts
                      /              \
           question now          observation only
                  |                    |
           apply pure answer      post to update

on detach
    capture both identities, invoke the protected original once
    observe the remaining horse slot and report the facts
```

Keep the original callable only within the interception. Never capture it in a queued job. On a worker thread, answer immediate questions from a published read-only view. No host round trip. An invalid pointer stops a native operation locally. The feature decides what a missing actor means. Offline, forward Skyrim's ordinary behavior.

**Moving decisions out of hooks.** Split mixed bridge files by responsibility. Keep a branch that chooses a gameplay outcome in the owning feature's pure rules.

| Kind of decision | Facts to preserve | New owner |
|---|---|---|
| Permission and substitution | Gesture, target, activation text and current wait | Physics and time handlers decide grab, pickup and wait. Remove those choices from `ReferenceHooks/World.cpp` and `WaitBridge.cpp`. |
| Attribution and audience | Native receiver, arguments, calling stack and instigator | Scripts and party handlers resolve the player. Join chooses the character before the adapter applies it. |
| Simulation and playback | Actor handle, engine process, graph and collision observations | Copy handlers choose suppression and presentation. Physics chooses the writer. Remove co-op state from `engine/GuestNpcs.h`. |
| Decisions spanning calls | Hit history, witness evidence, menu open and close | Combat counts hits, crime retains the witness, dialogue chooses whether to resume. Remove these branches from the three bridges. |
| Duplicate routing and filtering | Source, subject and event | Validate once at entry. The feature interprets it. Remove parallel item, hit, summon and time filters. |

#### Where code runs

```text
         callback pins one view and posts values
                           |
             serial update drains and decides
                     /             \
           safe inline        main loop between frames
                     \             /
                     post result

callback    answer synchronous questions with published facts
update      install choices and request native work
main loop   check lifetime, resolve handles, act and report
```

| Context | Rule |
|---|---|
| Skyrim callback, possibly a worker | Use its live arguments and one immutable view. Run the protected original if directed. Never wait for a host decision or take a gameplay lock. |
| Serial gameplay update | Sole writer of gameplay records and sender of messages. Both the player and harness sessions run this from the main-loop callback at 36564. Skip frozen drains. The 53926 VM hook handles window activity and profiling. |
| Main loop between frames | Drain native tasks at 36564 before the next update job. Save, load, exterior cell loads, quest alias writes and rebuilding a representation belong here. A save inside the VM job can wait on itself. Keep the scheduling constraint of `sync/core/MainLoopTasks.h`. |

Each native operation has a required context. Queue values and a lifetime token. Recheck world and identity before touching Skyrim. Post completion, refusal or cancellation to the serial update. A retired recipient can drop the result.

#### A worker reports a moving cup

```text
              worker observes a moving form
                           |
                post world, object and grip
                           |
             serial update compares live claim
                      /             \
                 expired           current
                    |                 |
                 discard         read pose

callback    pin one view, never retain native pointers
update      compare current facts before accepting the observation
```

```cpp
// adapters/Physics.cpp, akin to BodyReads::OnFormChange
void OnBodyMoved(FormKey local)
{
    auto view = published.load(std::memory_order_acquire);
    if (!view)
        return;
    if (auto body = view->Lookup(local))
        moved.Post(Moved{view->world, body->id, body->action});
}

// sync/physics/rules/Motion.cpp
[[nodiscard]] bool ShouldReadPose(const Body& body, const Moved& note,
                                  PlayerId here)
{
    return body.present && body.id == note.id &&
           body.motion && body.motion->action == note.action &&
           body.motion->writer == here;
}
```

`FormKey` identifies the current native registration. Ambiguity requires a fresh observation. An unclaimed body enters the touch rule. Otherwise discard mismatched worlds, then call `ShouldReadPose`. If accepted, resolve afresh and `SendPose` with subject, action and tick. After §2's take `present` is false. Recheck the claim on the host too.

**Publication.** Use an atomic shared pointer to a small immutable snapshot per subsystem. Publish with release ordering on change and before native reentry. Readers pin one version. No pointers into mutable stores. Measure cost before optimizing.

**Posting.** Follow `hooks/Bridges/BodyReads.cpp`. Append values, swap out a batch and release the queue lock before processing. Coalesce movement hints for the same world, subject and action. Keep distinct detaches, blows and payments. A synchronous question with missing facts uses its explicit unknown rule.

**Every wait has an exit.** Name the missing fact, the event that can change it, what invalidates the work and how failure surfaces. Report even a skipped operation. A timeout can trigger an inspection or a fault. It cannot establish success. Avoid polling or a generic scheduler.

#### Two different lifetimes

```text
           actor leaves while a clip is loading
                              |
              retire this actor's gameplay work
                              |
                  keep callback and lock alive
                              |
           let the file job call back and unlock
                              |
               discard stale result, release storage
```

```text
before queueing   install the holder, allow immediate completion
on replacement    remember the newest waiting request
on completion     retire the finished request, recheck the next one
on unload         stop ingress, drain native readers, then release storage
```

An ID check prevents applying a stale result. It cannot protect memory Skyrim touches before that check. Animation E16 says 63997 takes a raw requester lock before calling back. Cancellation can race the unlock. Keep the callback and holder alive until the job is past both, even across actor removal. `animation/ClipQueue` keeps the newest request for a busy slot. `adapters/Animation/ClipFiles.cpp` owns the callback, lock and held files until the loader finishes. An interrupted stream holds its last pose as movement continues. It asks for a fresh point at most once every two seconds and resumes on an applied graph job.

Issue clip requests between frames, outside the graph update lock. Keep one load per instant-set slot. Complete displaced waiting requests as superseded. Never replace the in-flight callback. Register before queueing because completion can be synchronous. On unload clear publication and drain in-flight readers before freeing queues or code. Use the same lifetime rule for saddle graphs (§4) and menu lists (§6).

**Checks.** In `tests/games/engine_scheduling_flows.cpp` retain the between-frame and disconnect cases. Pin a view during pickup, replace the world and reuse a form. Simulate a file job already holding a requester pointer when the actor disappears, a synchronous callback, replacement and reentry. Verify no stale motion or access and no lost distinct events.

#### Every game presents the same outcome

```text
                   owner state and samples
                              |
                   resolve local actor again
                              |
                  which game simulates it?
                      /             \
                   here           elsewhere
                    |                 |
             ordinary play     follow owner playback
                                      |
                             restore on 3D rebuild
```

```text
on a subject appearing or changing
    resolve its owner and current local representation
    install retained state before draining dependent events
    join active motion at the displayed time
```

`sync/copy/` owns the distinction between a simulated actor and a copy. Gameplay handlers see actors, writers and actions. They never ask if an actor is a copy. Copy presentation invokes the same local seating or pairing decisions where applicable. Only privileged copy operations receive a freshly checked local actor handle. Preserve the short-lived access idea of `core/ActorProof.h`. Discard an old handle even if the form number reappears.

Restore identity and appearance, then inventory, hands and actor state before process-dependent operations. Suppress independent AI, damage, scripts and awards from playback. Keep related graphs, riders and bodies on one playback time. Track actor life separately from 3D replacement. Restore ongoing effects quietly. Skip old starts, sounds and chat.

**Authority.** The host owns NPCs, quests, rolls, containers and merchants. A player owns their character and personal progress. The driver supplies horse motion. A free object's last valid mover supplies motion until rest. A grab excludes competing grabs and pushes. A tap can still take the object. The accepted killer supplies the victim's fall until rest or a later drag. Preserve the useful `BodyAuthority` separation of touch, grab and spread. Use one motion claim for the moving group.

**Checks.** Actors E1–8, E11–18, animation and movement, head tracking E1–7, physics E1–14. Keep `copy_flows.cpp` and `copy_playback_flows.cpp`. Cover a race change, missing process, rebuilt graph, handoff during motion, an actor joining mid-loop and accurate third-person gaze from first-person aim.

## Worked examples

### One rule shared by rides and kill moves

```text
             read both actors and current roles
                             |
                grant both uses or neither
                             |
                 release by life and action

new pair or driver      require two distinct available actors
passenger permission    preserve driver and horse, hold only the rider
new free ride           allow replacing that rider's unstarted offer
```

A ridden horse cannot also be a kill-move victim. `sync/party/Activities.h` indexes host roles by `ActorLife`. Mounts and kill moves keep their own details. Motion claims separately determine whose poses to accept.

```cpp
enum class Role { Driving, Ridden, Boarding, Passenger, Attacker, Victim };

struct Activity
{
    Role role;
    ActionId action;
};

struct ActorFacts
{
    ActorLife body;
    bool alive;
    std::optional<Activity> use;    // empty means available
};

[[nodiscard]] bool CanStartTogether(const ActorFacts& a, const ActorFacts& b)
{
    return a.body.actor != b.body.actor && a.alive && b.alive &&
           !a.use && !b.use;
}
```

Install roles and feature records in one host turn before publication. Driver and horse share the ride ID. Both halves of a kill move share the pair ID. Each passenger has a boarding ID. Release by life and action, including on failure or leave. Keep the conflict cases from `tests/host_authority/lock_tests.cpp`.

### 4. Mounts and passengers

```text
                  Ben presses Ride
                         |
            same horse and ride he saw?
                    /          \
                  no           yes
                  |             |
               refuse      empty or driven?
                             /           \
                       drive            ask for seat

free horse    start now, tell host if Skyrim started or linked
passenger     await permission, try seat and report outcome
host          publish confirmed rider or release the attempt
```

#### A. What was on offer?

`MountTypes.h` gives each empty period and each ride a distinct ID. Change it on driver or NPC replacement and failed starts. Leave it alone for passenger changes. A press against an empty horse can never turn into a passenger request.

```cpp
struct Free {};
struct Starting { PlayerId driver; };
struct Passenger { ActionId boarding; std::uint64_t seatTick; };
struct Driven
{
    PlayerId driver;
    std::map<PlayerId, Passenger> passengers;
};
struct NpcRide { ActorLife rider; };

struct Horse
{
    ActorLife body;
    ActionId ride;
    std::variant<Free, Starting, Driven, NpcRide> state;
};

struct RidePress
{
    ActorLife horse;
    ActorLife rider;
    ActionId rideSeen;
    std::uint64_t number;
};

struct Boarding
{
    ActionId id;
    ActionId ride;
    ActorLife horse;
    ActorLife rider;
    PlayerId player;
    std::uint64_t press;
};
```

Resolve the rider from the sender and the horse from the press. A missing actor refuses the press. Use increasing press numbers within each membership. Apply ordinary rider restrictions in `rules/Boarding.cpp`. Theft is a separate consequence. Summoned horses use the same rules.

```cpp
enum class Board { Refuse, Drive, ReplaceOfferAndDrive, Join };

[[nodiscard]] bool CanReplaceOffer(const ActorFacts& rider, PlayerId sender,
                                   const RidePress& press, const Boarding* offer)
{
    if (!offer || !rider.use || rider.use->role != Role::Boarding)
        return false;
    return rider.use->action == offer->id && offer->player == sender &&
           offer->rider == rider.body && offer->press < press.number;
}

[[nodiscard]] Board DecideBoard(const Horse& horse, const ActorFacts& mount,
                                const ActorFacts& rider, PlayerId sender,
                                const RidePress& press, const Boarding* offer)
{
    if (press.horse != horse.body || press.rideSeen != horse.ride ||
        mount.body != horse.body || rider.body != press.rider)
        return Board::Refuse;

    if (std::holds_alternative<Free>(horse.state))
    {
        auto candidate = rider;
        const bool replace = CanReplaceOffer(rider, sender, press, offer);
        if (replace)
            candidate.use.reset();
        if (!CanStartTogether(mount, candidate))
            return Board::Refuse;
        return replace ? Board::ReplaceOfferAndDrive : Board::Drive;
    }

    const auto* ride = std::get_if<Driven>(&horse.state);
    if (!ride || !mount.alive || !rider.alive || rider.use ||
        ride->driver == sender || ride->passengers.contains(sender))
        return Board::Refuse;
    return Board::Join;
}
```

```text
Refuse                  answer only this press with a reason
Drive                   install Starting, hold driver and horse
ReplaceOfferAndDrive    retire exactly that offer, then apply Drive
Join                    hold rider as Boarding, send permission to that rider
```

**Free horse.** `hooks/Intercepts/Mounts.cpp` and `adapters/Mounts/` preserve the native path from `hooks/ActorHooks/Mount.cpp` at `dc4d621a2`. Start immediately. 37905 can return false after a low-process attachment. Report a start or surviving link with its press number. Continue the same get-on after grant. Change `Starting` to `Driven` when established. A rider already detached gives the grant back.

**Lost race.** `DecideRefusedRide` compares press, interaction and horse. Stop steering and hold back the winner's presentation. Follow `EndRefusedRide`. Request the matching pair end once if needed, then wait for the transition to clear before stopping a rider still mounted on that horse. Forcing exit too early can leave a crouched rider.

**Late offer.** Ben asks to join Ana with press 7, then starts a free horse with press 8 before permission arrives. Retire 7 locally on start. A late grant for 7 gets a refusal without calling `PutOnMount`, even if 8 loses. The host can accept 8 while 7 is outstanding. The late refusal for 7 cannot touch 8. An actual link blocks a new local start until detach. Confirmed `Passenger` is never replaceable.

#### B. Who can judge the seat?

```text
           grant for the pending press
                       |
              rider tries quick seat
                       |
                   ResolveSeat
                /             \
            pending       seated or refused
               |                  |
          wait for fact    host checks offer

before entry    compare press, rider life, free rider and active ride
on entry        register boarding, invalidate on nested detach
after return    inspect the link and controller again
```

`rules/Passenger.cpp` keeps native facts on the rider's game. `pending` means the native operation is queued or running. Send only a terminal result.

```cpp
// Before PutOnMount can unseat the rider from another horse
[[nodiscard]] bool CanUseOffer(const Boarding& offer, const RidePress* waiting,
                               const ActorFacts& rider, const Horse& horse,
                               std::optional<ActorLife> linkedHorse, bool mounted)
{
    if (!waiting || waiting->number != offer.press || mounted || linkedHorse)
        return false;
    return rider.alive && rider.body == offer.rider && waiting->rider == rider.body &&
           waiting->horse == horse.body && horse.body == offer.horse &&
           waiting->rideSeen == offer.ride && horse.ride == offer.ride &&
           std::holds_alternative<Driven>(horse.state);
}

struct SeatObservation
{
    std::optional<ActionId> linkedBy;
    std::optional<ActorLife> linkedHorse;
    bool pending;
    bool nativeStarted;
    bool controllerInstalled;
    int sitState;
};

enum class SeatOutcome { Seated, Refused };

[[nodiscard]] std::optional<SeatOutcome>
ResolveSeat(const Boarding& attempt, const SeatObservation& seen)
{
    if (seen.pending)
        return std::nullopt;
    if (seen.linkedBy != attempt.id || seen.linkedHorse != attempt.horse ||
        !seen.nativeStarted || !seen.controllerInstalled || seen.sitState != 3)
        return SeatOutcome::Refused;
    return SeatOutcome::Seated;
}

struct BoardingResult
{
    ActionId id;
    ActorLife rider;
    SeatOutcome outcome;
    std::uint64_t seatTick;    // owner's graph tick on success
};

enum class Resolution { Ignore, Cancel, Confirm };

[[nodiscard]] Resolution ResolveBoarding(PlayerId sender, const Boarding& offer,
                                        const Horse& horse, const ActorFacts& rider,
                                        const BoardingResult& result)
{
    if (sender != offer.player || result.id != offer.id ||
        result.rider != offer.rider || !rider.use ||
        rider.use->action != offer.id || rider.use->role != Role::Boarding)
        return Resolution::Ignore;

    if (rider.body != offer.rider || !rider.alive || horse.body != offer.horse ||
        horse.ride != offer.ride || !std::holds_alternative<Driven>(horse.state) ||
        result.outcome != SeatOutcome::Seated)
        return Resolution::Cancel;
    return Resolution::Confirm;
}
```

The host finds the offer by ID. Ignore missing offers. Removing a rider or horse retires its offers. Cancel releases only that boarding and requests cleanup. Confirm consumes the offer, changes `Boarding` to `Passenger` and publishes the seat with the owner's graph tick.

A missing 3D can wait for a queued rebuild. Detach, revocation or a different life invalidates the attempt. Always clean surviving links. Discard any delayed success for a retired attempt.

#### C. Skyrim can refuse after linking

```text
          create and attach interaction
                        |
            enter seat or await playback
                        |
             install controller once

on the rider       quick-seat the matching offer, then ResolveSeat
on other games     link after the driver, seat at the rider's graph tick
on 3D replacement  discard the old installation and observe again
```

Preserve `engine/Actor.cpp::SitOnMountQuick`. `PutOnMount` constructs (40345) and attaches (41532) before `PutActorOnMountQuick` (38699). A refusal can leave a live link. Associate it with the attempt as soon as it exists.

On watching games link early to avoid shoving the horse. Match its collision group and suppress capsule collisions while boarding. Wait for the seated animation before `SeatOnMount`. Without the controller the rider can remain far behind. Only the driver steers. Mounts E1–5, E8.

```cpp
enum class SeatStep { Wait, Link, Seat, Detach, Done };

struct SeatView
{
    std::optional<ActionId> linkedBy;
    std::optional<PlayerId> slot;
    std::optional<ActionId> installedBy;
    std::optional<std::uint64_t> playbackTick;
    bool seatedPose;
    bool exitPlaying;
};

[[nodiscard]] SeatStep DecidePassengerSeat(const Driven* ride, const Passenger* seat,
                                           ActionId boarding, const SeatView& view)
{
    if (!ride || !seat || seat->boarding != boarding)
    {
        if (view.linkedBy != boarding)
            return SeatStep::Done;
        return view.exitPlaying ? SeatStep::Wait : SeatStep::Detach;
    }

    if (view.slot != ride->driver)
        return SeatStep::Wait;
    if (!view.linkedBy)
        return SeatStep::Link;
    if (view.linkedBy != boarding)
        return SeatStep::Wait;
    if (view.installedBy == boarding)
        return SeatStep::Done;
    if (!view.playbackTick || *view.playbackTick < seat->seatTick || !view.seatedPose)
        return SeatStep::Wait;
    return SeatStep::Seat;
}
```

Pass the current `Driven` record and its passenger row for this player, either possibly absent. Read the live slot and current graph pose. A joiner installs the graph sync point first. Slot, graph, detach and rebuild events wake the rule. Clear `installedBy` on 3D replacement. Retire old native readers independently.

```cpp
// adapters/Mounts/Actions.cpp, scoped to freshly resolved live handles
SeatObservation ApplySeat(Actor& rider, Actor& horse, ActionId boarding)
{
    if (InteractionId(rider) == boarding && rider.GetRiddenMount() == &horse)
        rider.SeatOnMount(&horse);
    return ObserveSeat(boarding);   // resolve again, even on a skipped call
}
```

The guard is a native precondition. `ObserveSeat` reports the link, 40358 and controller facts for this installation. A skipped or failed step wakes the local rule once. If nothing changed, wait for the missing fact or report the stall.

#### D. Ending a ride safely

```text
                 detach or removal
                         |
             release controller and graph
                         |
               retire link, repair slot

on 41539 record both handles before Skyrim invalidates them
if passenger left clear only that boarding
if slot empty and same driver still linked restore that driver
if driver left clear passengers and return horse motion to host
```

A get-off press can fail. End the ride at actual detach, including jail, death, forced travel and leave. `EndRideNow` can finish a stuck exit, with a fresh identity check. Avoid replacing a newer driver. A horse crossing a cell retains one writer. On fast travel carry each distinct last-ridden horse once. R3 permits putting all passengers off with the driver. Nobody takes over. Mounts R1–5, E1–9.

**Highest native risk.** Skyrim's one slot does not cover passenger lifetime. 41535 follows one interaction. Unbinding (40354) needs the horse handle and both graph managers. A passenger graph can keep reading a raw horse pointer through 63358 and 42767. In `GarbageCollector::Add` the interaction check can skip cleanup entirely when the slot is empty. A cleared handle or successful detach alone is insufficient.

**Port the existing path.** Retain controller and graph attachment, the timing in `MountService::ApplyRide` and driver slot repair in `KeepDriverOn`. Before destroying a horse, enumerate every registered rider link. Unbind while both managers resolve and account for outstanding readers. Controller 20318 may still follow a retained saddle node. A recursive lock alone proves nothing about reader lifetime. Controller-only seating remains an experiment outside the rewrite.

**Evidence and tests.** See `docs/re/systems/{player-mount,mounts}.md` and `Code/hooks/Intercepts/Mounts.cpp`. Cover comparisons in `tests/unit/mounts/`. Retain `tests/games/mount_flows.cpp`'s late grant after taking a free horse, refusal and missing horse-half cases. Exercise two drivers, two passengers, partial attachment, driver leaving first, queued reseating and stale detach after remount. Final checks cover gait, collision, camera, long rides, removal and 3D replacement.

### 5. The same pattern for a kill move

```text
             Ana and Ben swing at the same guard
                              |
                  host checks both actors
                  /                     \
             Ana wins              Ben keeps one swing
                 |
        did Skyrim start the pair?
             /              \
           no               yes
           |                 |
     release both      play both halves
                             |
                 one death, Ana owns fall

on selection    retain the candidate, allow ordinary wind-up
on grant        compare attack and both lives before starting
on start        inspect instance and participants
on pair end     retain outstanding kill work
on blow         check origin, end life once and hand off fall
```

**Selection.** [`PairCallbacks::Select`](../../Code/sync/kill_moves/PairCallbacks.cpp) defers a fresh
selection at 32803. Player controls retry the ordinary attack on the input frame. The serial handler
asks for both actors together. Replay and granted starts bypass deferral. R1–2, E1–3.

**Grant.** Authenticate the attacker's owner, compare lives, apply `CanStartTogether` and check eligibility. Install both roles or neither. Protect the victim while held. Only a timely grant for the pending swing can interrupt it. An ordinary hit closes the window. On refusal, failed start or late answer, release unused roles and keep one plain swing.

**Native operation.** [`adapters/Pairs/Actions.cpp`](../../Code/adapters/Pairs/Actions.cpp) resolves
both actors, action and idle afresh. `PrepareAction` preserves the low two action bits, the flag in
bit 2, both event names and the local instance token. `KillMoves::Start` restores the selected
graph random if supplied. The adapter builds `TESActionData` for the synchronous 38953 call.
Keep pointers out of stored selections. The original
entry and construction are in `dc4d621a2:Code/hooks/AnimationHooks.cpp` and
`dc4d621a2:Code/hooks/Copy/KillMoves.cpp`. Query mode at 38949 (E2) remains separate.

`ResolvePairStart` compares pre-call and post-call instances, both actors and the selected action. 32803 can return true for an existing pair. A blocked sweep on the victim's game can fail after the starter succeeded. Restrict any replay layout override to this approved pair's sweep. Restore saved actor state on failure. A player victim needs an actual instance and both kill flags for restrictions. Observers follow the accepted timing and placement. A clip alone cannot lock controls. E4–5, E8.

#### Who can report the final blow?

```text
             capture pair before credit filtering
                              |
              follow the actual native kill task
                              |
               did this task deliver a death?
                      /               \
                     no               yes
                     |                 |
               no report       host checks starter
                                       |
                              end this life once

on start       match instance and both lives, report start first
on queue       retain origin and original killer
on delivery    match the operation even after PairEnd
on acceptance  feed the death handler and start the fall together
```

**Keep three facts separate.** The accepted pair names the attacker. The local credit argument can be null to suppress rewards. The connection identifies the reporting game.

At `dc4d621a2`, `KillByClip` could post zero after filtering credit while `OnBlow` required a
resolvable killer. The [native queue adapter](../../Code/adapters/Pairs/Tasks.cpp) now records the
attacker separately. The [native scenario](testing.md#guest-kill-move-on-steam-17104) checks the
guest's null native credit and the host's attribution to the guest actor.

```cpp
// sync/kill_moves/rules/Death.cpp
enum class Origin { Contact, PairEnd, ClipKill, EndKill };
enum class PairPhase { Starting, Playing, Finishing, Retired };

struct Pair
{
    ActionId id;
    ActorLife attacker;
    ActorLife victim;
    PlayerId starter;
    PairPhase phase;
};

struct QueuedKill
{
    TaskId task;               // local identity of this native operation
    InstanceId instance;
    ActionId pair;
    ActorLife killer;          // before local credit filtering
    ActorLife victim;
    Origin origin;
};

struct Delivery
{
    TaskId task;
    ActorLife victim;
    bool aliveBefore;
    bool aliveAfter;
};

struct Blow { ActionId pair; ActorLife attacker; ActorLife victim; };

[[nodiscard]] std::optional<Blow>
ResolveBlow(const Pair& pair, InstanceId instance, const QueuedKill& queued,
            const Delivery& observed)
{
    if (observed.task != queued.task || observed.victim != queued.victim ||
        !observed.aliveBefore || observed.aliveAfter)
        return {};
    if (queued.pair != pair.id || queued.instance != instance ||
        queued.victim != pair.victim || queued.killer != pair.attacker)
        return {};
    if (queued.origin != Origin::ClipKill && queued.origin != Origin::EndKill)
        return {};
    return Blow{pair.id, pair.attacker, pair.victim};
}

[[nodiscard]] bool AcceptBlow(PlayerId sender, const Pair& pair,
                              const ActorFacts& attacker, const ActorFacts& victim,
                              const Blow& blow)
{
    if (pair.phase != PairPhase::Playing && pair.phase != PairPhase::Finishing)
        return false;
    return sender == pair.starter && blow.pair == pair.id && victim.alive &&
           attacker.body == pair.attacker && blow.attacker == pair.attacker &&
           victim.body == pair.victim && blow.victim == pair.victim;
}
```

**Local rule.** Compare the pair's handles and the old and new trigger bits at 63092. Suppress only a synchronized victim's new wall-contact trigger before it generates 42838. When 42838 or 38614 calls 37316, associate the evidence with the specific queued work until completion or cancellation. Compare the task with the instance recorded at start, even if the graph has since exited. A scripted hold may only increment a count. 38618 can later credit the local player. A count or later death alone proves nothing about the source. E6–7, E9.

**Host rule.** Ignore missing records. Only the starter can supply the finishing blow, as in `HostValues::OnActorKill`. A victim owner's early native report waits as confirmation. It cannot award a second kill or close this life first. Process start before a nested blow. On acceptance `death/` marks the life dead once, then notifies combat, rewards and physics. Between players R3 suppresses crime and rewards. The starter supplies the fall until rest or drag (kill moves R3).

**Recovery.** Free controls and camera at pair end. Keep the finishing record through the end of the native update and until queued work completes or is cancelled. A later callback in that same update can still queue the blow. `DecidePairExit` checks the instance before stopping a half. 32797 can affect both. Re-read both after 32809. Avoid 38614 as a general reset because it can queue a kill. Release roles by action. On starter loss reconcile the victim through ordinary death state and let the host take abandoned motion. Never fabricate a blow.

| Decision | Passenger | Kill move |
|---|---|---|
| What must still match? | Ride, rider life, boarding | Pair and both lives |
| Why inspect the native state? | Refusal can leave a link | Success can mean an old instance |
| What outlives the visible action? | Controller and graph readers | Queued kill |
| What ends authority? | Detach or removal | Fall rests or a drag wins |

`TaskId` and `InstanceId` are local to this adapter. The adapter must be able to correlate enqueue and execution directly. Timing or a lookup of the victim's latest pair cannot substitute for that evidence.

**Checks.** See [native evidence](../re/systems/rewrite-pairs.md), `kill_move_flows.cpp`,
`pair_graph_flows.cpp`, `pair_recovery_flows.cpp` and `blow_flows.cpp`. Model the original killer and nullable native credit separately. Exercise zero local credit, owner confirmation first, a held kill, wall contact, both callback orders, two starters, blocked replay, duplicate delivery, a new life and drag before rest. Prove the operation can be followed across the native queue at the final gate.

## Shared gameplay

### 6. Items, gold and hand-ins

```text
                   what caused the charge?
                    /                   \
           world script or fine    personal script or menu
                  |                         |
            split charge           one character pays
                  \                         /
                       apply amounts once

on a dialogue gold check return the combined balance
on a counted quest removal split the requested item count
on a sale credit only the seller
```

#### One host edit

`sync/inventory/` owns accepted holdings. Seed from the character on arrival. Follow today's `AddCopyGold` usage in `HostPartyItems.cpp` and `HostService.cpp`. During play report amounts already applied locally. The host orders them beside its own changes. Send each owner only unapplied amounts or corrections. A host change never returns as new income.

**Crossing changes.** Clamp ordinary debits at the host. Return only the difference to the originator. The owner's signed running total uses checked wide arithmetic. Expose `max(0, total)` to Skyrim. Reserve absolute balances for arrival or resync.

With ten gold, a local effect takes eight while the host charges seven first. The host accepts three of the reported eight and returns +5. The owner keeps 10 − 8 − 7 = −5 internally, shows zero, then reaches zero with the correction. Clamping twice would invent five gold.

**Purchases.** Check goods, price, stock and funds together before transferring. Ten gold buys just one of two seven-gold items. Clamping the second debit would give both. Refresh a stale offer.

#### One split function

```text
             choose the amount to collect
                         |
             divide over remaining payers
                         |
            cap each share, repeat on shortfall

Split(request, holdings, kind)
    if holdings is empty return no debits
    total = sum(holdings)
    target = min(request, total)
    if gold and total >= request
        target = (request div playerCount) * playerCount
    while target > 0
        active = players with holdings left, picker first
        share = target div size(active)
        if share == 0
            for each i in the first target active players
                debit[i] += 1
            return debit
        for each player i in active
            take = min(holdings[i], share)
            debit[i] += take
            holdings[i] -= take
            target -= take
    return debit
```

`sync/party/rules/Payment.cpp` uses nonnegative holdings, a scratch copy and wide totals. Count every playing character, including dead ones. Use join order with the picker first if present. Round gold once. Pay equal whole shares until too little remains for a full round. Assign the remainder once, skipping empty purses. Otherwise the same player can pay extra twice when another payer runs out. Read host records directly.

| Case | Outcome |
|---|---|
| 11 gold from 1, 5, 5 | Pay 1, 4, 4. Two gold vanish from the price. |
| 8 gold from 0, 2, 5, 5 | Pay 0, 2, 3, 3. The two players with gold left each cover one more. |
| 5 items from 1, 5, 5 with the third player picking | Pay 1, 2, 2. The picker gets first priority for an odd item. |
| 1 gold, three players with funds | All pay zero. |
| Skyrim checks 3,000 against 2,700 | The ordinary affordability check fails. |
| Kolbjorn checks 2,500, later asks for 3,000 against 2,700 | Check passes. Charge all 2,700 and let the script continue. |
| Twelve pelts, script asks for ten | Take ten, leave two. Odd items come from the picker first. |
| Twelve pelts, FFI03 asks for the whole stack | Take twelve even though the journal says ten. |

**Who pays.** Classify at the debit. A world script or fine uses party gold, including delayed fares, an unsolicited charge and a personal amulet bought through dialogue. A personal menu, training or a personal script uses its player's purse. A physical transfer stays an item move. A balance change alone cannot identify a price.

Supply the combined balance for world and dialogue checks including `GetGold`, `GetGoldAmount` and `GetItemCount(Gold001)`. Speech still reads the candidate. Skyrim's condition controls the offer. Honor the actual request even if the check was wrong. No compiled script analysis, predicted prices or journal caps. Party payment R3–5.

**Fines.** Debit once even if native `PayFine` (40659) also attempts it. Move stolen property to evidence as required. Clear one bounty and start one trip. Preserve individual jail skill costs.

#### The same item can be a sale or a hand-in

```text
                Ana has 12 Nirnroot, Ben has 8
                              |
               which action is asking for a count?
                        /              \
           tracked objective         Ana sells hers
                   |                         |
               count 20                   count 12
                   |                         |
            remove 12 and 8            remove Ana's 12
                   |                         |
              story grant             pay Ana alone
```

```text
QuantitySource(operation, quest, item, playerAliasFilters)
    a specific held object       -> follow that object's identity
    menu or personal script      -> that character
    active world quest with a matching filter on its own player alias
                                 -> count party holdings for that objective
    otherwise                    -> that character
```

Use the same rule in `sync/party/rules/Quantity.cpp` for conditions, counts and removals. Match the calling quest's own player alias and a filtered form or form-list member. Rebuild filter facts on load. Forward changes from all players to interested quest aliases (items E5).

- `FFR04PlayerScript` registers a Nirnroot filter. `FFR04QuestScript` counts toward 20 and `QF_FreeformRiften04_00053308` removes 20 and gives story gold. `FFI03PlayerScript` registers a pelt list. `FFI03QuestScript.EndSwap` asks for a whole matching stack.
- `FavorJobsGatherWheatScript.SellNirnroot` and `DLC2RRFavor05QuestScript.SellPendant` count one seller's goods. Pay the seller for a merchant sale or a personal goods removal followed by gold in the same script invocation. Keep the seller on that operation only. Independent story gifts enter §8.

**Proposed fallback.** Prefer personal quantities on ambiguity to avoid spending another player's items. These vanilla sources suggest a filter can distinguish the examples. Verify it exists before the first count and after load. A custom quest without a filter can undercount. A script watching goods it buys can be misclassified. Keep names out of production logic. World-script gold charges always split.

#### Native item lifetime

```text
             wait for readers to finish
                         |
          release affected menu references
                         |
            resolve and perform one mutation
                         |
            rebuild lists and selection

after each edit discard borrowed pointers, resolve the next target
if the target vanished report the remaining difference and refresh
```

Preserve the reader protections in `engine/Interface/ItemMenuWatch.cpp`. Stock release 16136 reads the original reference. Unlink menu aliases for external changes while the reference is live, including vendor chests. Preserve Skyrim's purchase traversal. Cover hover readers 82082 and 82083 and full refresh 51031. A pending selection still needs a full rebuild.

Today `ItemMenuGate` can log and proceed after five milliseconds. Defer our write until readers finish and resolve the item afresh. If the menu closes, recheck the transfer. Never queue borrowed lists or bulk unequip. Preserve worn hands, ownership, poison, temper, counts and custom data. Items E4–17.

**Checks.** Unit tests cover arithmetic and both Nirnroot contexts. Host tests cover competing spends and stale stock. GameTests covers the pelt counts, pendant sale, one fine, a delayed fare, unsolicited charge, personal effect, sale versus reward and a disconnect during exchange. Hold a hover reader beyond the timeout, invalidate pointers on mutation and require fresh resolution. Cross an owner gain and a host debit both ways including zero funds.

### 7. One party model, including scripts

```text
                 Who is asking about the player?
                               |
             +-----------------+-------------------+
             |                 |                   |
         own body       particular deed       world watching
             |                 |                   |
           owner            doer             ask each question
                                                   |
                                        must act on one person?
                                                   |
                                          choose once at action
```

```text
on a player deed attach its cause to the resulting work
on a personal effect use its owner
on a world poll answer each spatial question for the eligible party
on a directed act retain its cause or choose once with the common ladder
on output classify recipient and ownership separately
```

| One implementation under `sync/party/rules/` | What features supply |
|---|---|
| `ChoosePlayer` · which-player R1–4 | Eligible candidates, relevant deed, feature claim, existing choice and origin. Prefer the relevant doer, then a valid claim, then nearest comparable living player. Without a place prefer the living host, then stable roster order. Preserve a valid tied choice. Return none if empty. |
| `ResolvePlayer` · who-the-player-is R1–7 | Scope, concrete target, cause and kind of read or act. See below. |
| `ClassifyGrant` · the-partys and each-players-own | Cause, operation, subject and source. One story, bounty, map, friendship, quest object and world. Personal body, equipment, loot, training, sales, personal quests and screens. Apply §8 for missed gifts. |
| `BetweenPlayers` · R1–7 | Participants, shared ride, pair and arrival overlap. Give combat, prompts, detection and collision the same answer. |
| `Split` · party-payment R1–5 | Holdings and actual debit from §6. No feature divides a charge itself. |

Which-player R5 keeps story boxes, host destinations and party-wide questions outside the ladder. A thief answers for the theft. A guard's later target follows combat's claim. A story grant goes to everyone. A shared quest object is visibly marked on every game. A dropped item held briefly by a return quest remains personal.

**Where scripts run.** `sync/scripts/` runs the world, quests, shared dialogue, triggers, story manager and scene decisions once on the host. Owners run personal effects, transformations, personal menus and local startup. Forward relevant owner deeds to the host, including crafting, sleep, level changes and arrivals. Suppress duplicate story events from playback. A personal script can advance the common story. World E1–8 and who-the-player-is E1–6.

**While playing.** Attach actor life, action and scope to the VM event or continuation. Preserve them through native dispatch (104651), nested calls, waits, queued casts, timer replacement, stages and scenes. A later invocation on the same script object inherits nothing by default. Capture evaluated arguments before a removal becomes a queued functor (56218). The cause selects the person addressed. §6 separately selects the payer.

**After a load.** Discard transient cause records. Use any explicit target the loaded game still supplies. A personal effect still knows its owner. Unresolved world work uses party questions and the ordinary target selection rule. A statue may now target the nearest eligible player instead of its original trigger. Do not serialize VM continuation ancestry. A guest joining a running world leaves the host's live causes intact.

`adapters/Scripts.cpp` resolves native handles and aliases, translates arguments and manages queue lifetime. Resolve direct player reads, saved PlayerRef, aliases, comparisons and implicit reads in context. Avoid a process-wide player swap. Typed operations route personal screens, casts and damage to the right owner. For a story box present everywhere, resume the waiting stack once from the host player's answer, even when dead. Put controls, camera, fades and music under the activity that took them. Release only its own contribution.

| Vanilla case | Decision that belongs in the handler |
|---|---|
| `WordWallTriggerScript` | Ana enters. Ben can provide sight and Ana distance. Reevaluate both from the current party. |
| `dunSoljundsBossSCRIPT` | A delayed statue cast still targets the trigger's doer even after Ben moves closer. |
| `DLC2DetectAshSourceScript` | An effect on Ben reads Ben's location and casts from Ben. |
| No cause, one directed act | Choose once at the act. Earlier questions never silently selected its victim. |

Prefer explicit targets. Filter dead, departed, uninvolved and, where required, undetected players before choosing. Never blame an unrelated player for a departed culprit's deed. For an ambiguous repeating world update use party spatial reads and preserve the triggering actor for a directed act. A timer attached to a personal effect keeps its owner. This practical rule cannot recover arbitrary author intent. Avoid script names, timer lengths and lists of approved mods as routing inputs.

#### A guest alone can start a scene

```text
                 Skyrim reaches a condition item
                                |
                    explicit player context?
                     /                     \
                    yes                     no
                     |                       |
              read that player      party spatial reading
                                             |
                             known value or still waiting?
                                /                    \
                            known                 waiting
                              |                      |
                      compare once          defer dependent work
```

```text
distance = minimum over eligible players in comparable places
sight = yes if any yes, no if all answered no, otherwise unknown
compare the aggregate before applying negation
run unrelated conditions, alternative groups and rolls in Skyrim's order
```

Full who-the-player-is R3 applies to spontaneous packages, scenes and quests. R4 keeps a particular speaker, caster or deed. Inspect subject, target, swapped roles, reference, alias, parameter and implicit reads around `hooks/Misc/JudgedFor.cpp`, item 29924 and list 29888. Preserve native short circuiting. Never rerun the whole list per player. At distances 100 and 900, “over 500” fails. A guest can independently satisfy the next sight item.

**Use the viewer's own answer.** World E7 and `sync/scripts/HostSight.h` describe camera view and rays at 40520. A guest can aim past a wall while the camera is obstructed. Streamed aim alone cannot settle sight. Reuse guest observations and prefetch when the target becomes relevant. Key camera observations by viewer, target and current world and life. Keep confirmed sight through a delayed report. Publish last loss only after actual loss or ineligibility. Late answers from a departed player are stale. A missing first answer is unknown in both directions. A one-shot Papyrus read may wait. Gather sight before a one-shot native decision where possible. Otherwise defer at the dependent caller and resume without rerolling earlier items. Returning false can make a negated check succeed or run an alternative prematurely.

**Checks.** `tests/games/question_flows.cpp`, `ai_scene_flows.cpp` and conditions cases. Host says no, guest delayed, guest yes, then guest no. Only the last answer permits a nobody-sees-it scene. Repeat across leave, a skipped alternative and identical aim with different camera visibility. Compare a live timer, a replaced timer and one resumed by a load. Implement spontaneous native conditions last. Ability to defer every caller remains uncertain.

### 8. Arrival, load, rewards and leave

```text
                 Steam invite or host load
                            |
                  resolve character once
                            |
               stage world and current records
                            |
             install identities before references
                            |
              apply missed rewards and changes
                            |
               restore active work, show world
```

```text
on voluntary join use the same character result for preview and entry
on host load use the saved character if present, else keep the current one
on arrival install current state quietly, then follow the live stream
on leave invalidate this player's work and release everything it held
```

**Entry.** [JoinPanel](../../Code/sync/join/rules/JoinPanel.cpp) checks the player's role.
[SteamRoom](../../Code/sync/join/SteamRoom.cpp) limits lobby size. [HostConnections](../../Code/sync/game/HostConnections.cpp)
checks the account and calls [CompareGames](../../Code/sync/join/rules/Compatibility.cpp) for the build,
runtime, SKSE and mods. Explain refusals. If saving is temporarily unavailable, wait with a reason and deadline.
During a wipe admit the friend to chat and the wipe screen immediately. Enter alive on the host's load.
Session R1–6 and respawn R4.

**Character.** [Choices](../../Code/sync/join/rules/Picker.cpp) builds the picker rows from the host's offer,
local characters and the current character when available. Offer creation from both the menu and a running
game. A new character skips the intro and gets starting clothes and racial spells. Cancellation
restores the previous screen and game. Timed effects advance only while playing.

On voluntary return, the picker and the host's [ResolveCharacter](../../Code/sync/join/rules/Arrival.cpp)
compare `Character::lastWorld` with the destination's `StoryId`. Use the local record if the character last
played elsewhere or is missing from the host save. Otherwise use this world's retained character. `StoryId`
survives loads. `WorldId` changes on each load. Refresh a changed offer before accepting it. Show the actual
name and level. Apply missed rewards after selection.

#### When a join snapshot begins

```text
                 save requested
                       |
         check readiness between frames
                       |
      capture matching records, retain later edits
                       |
            write or reuse the image
                   /              \
                failed          succeeded
                   |                |
             discard batch     image then changes

before capture    finish or account for pending native edits
at capture        pair one immutable view with the native save
after capture     retain subsequent reliable changes in order
on completion     use only the matching save, records and changes
```

Between frames, [`Game::CaptureSave`](../../Code/sync/game/Save.cpp) defers capture until native edits
are accounted for. At capture, `Session::Retain` starts keeping later edits for each arriving guest,
including changes before file pickup. After a host load, the game can reuse the image if the
[worker verifies the current files](../re/systems/save-boundary.md#sending-an-ordinary-save-during-play),
the records match and the loaded drops remain intact.

Record the journal revision and active screen effects when the host first resumes that image.
A quest can advance and a fade can end before the guest's character is ready. Compare against the
earlier image so the guest receives the missing entry quietly and removes the expired fade.
If reuse falls through to a fresh save, take both observations again at that new save.

For a fresh image, [`Storage::Save`](../../Code/plugin/Play/Storage.cpp) pins the records and
[OnSave](../../Code/plugin/Play/CoSave.cpp) writes them to the SKSE co-save. Keep gameplay updates outside
the save. Never wait inside the frozen VM. [`Visits::PickUp`](../../Code/sync/join/Visits.cpp) checks the
save key and records before staging the files. Discard staged data on failure or world replacement.

Install identities before references, then relationships, equipment, actor state, actions and UI.
Apply intervening changes quietly and acquire current motion and graph sync points. Join a ride, line,
scene or wait in progress. Skip finished events. Reuse installation for newly visible subjects and rebuilt 3D.

#### Catch-up needs one number per character

```text
              host save holds rewards A B C D
                            |
                  Ana received through B
                            |
                   apply C, then apply D
                            |
             save Ana and receivedThrough = 4
```

```text
when entering this world
    if character is recorded in this save use its saved count
    else if already playing and carried through host load
        set receivedThrough = loadedRewards.size()
    else start this character at zero

when the story grants something append its actual effect once
for each present or arriving character
    while receivedThrough < rewards.size()
        apply rewards[receivedThrough] to that character's record
        advance receivedThrough with the resulting character state
    present that state without firing the original story again
```

[`Game::Host::Party`](../../Code/sync/game/Save.cpp) copies the ordered rewards and each character's applied
count from [PartyRecords](../../Code/sync/join/Visits.h) into the host save. Restore them together.
Never import a count from another world. A new character starts at zero even when another character
on the account has played here. This includes a friend awaiting first entry at the wipe screen.
Keep offline characters out of live payments.

**Rewind example.** Ben already received A, B and C. The host loads an earlier save containing A and B but no Ben. Keep Ben's current character and set its count to two before catch-up. Save that count with Ben. A and B never replay. If the next award is D, Ben gets D once. On an unrelated save this rule can skip old awards Ben never saw. A retained character is treated as current through the loaded history.

Record the host's rolled reward and any later revocation. Preserve the inputs needed to compute character-specific XP. Include gold, gifts, missing keys, skill levels, perks, words, powers and souls. Spending a soul is personal. Install today's shared quest item once from current state. A sale, trade or looted coin never enters the reward list. The party's R1–5.

**Limit of the guarantee.** In a coherent host save, advancing the count and storing the resulting character are one change. Across divergent local saves and crashes a newer imported character can already contain a reward or have lost it. Accept that discrepancy. Keep a recent complete local character save, atomically replacing it while retaining the previous valid copy. Leave the original solo saves alone. A guest can immediately use the last local character elsewhere even if the host never returns. Do not replay an unfinished trade. No per-award receipts or branch history.

#### Loading can replace the whole game

```text
            host chooses any save, pause shared edits
                                |
                   does Skyrim start replacing it?
                    /                       \
               refused                      yes
                  |                          |
          clear fade, resume       await actual loaded world
                                             |
                                  fresh world, same roster
```

```text
on pre-load refusal keep the old world and listener
on confirmed load discard old handles, jobs, messages and samples
on guest restore failure retry that guest or let it leave
```

On [Steam 1.7.104](../re/systems/save-game.md#observe-a-requested-load-steam-17104),
[Loading.cpp](../../Code/hooks/Intercepts/Loading.cpp) observes entry and return at 442580 and preparation
at 35779. This leaves SKSE's patched call to 35600 intact. Quickload and Continue can bypass 35728.
Submission through 35728 cannot prove success, and even 442580 can return true after a refusal.

[Storage](../../Code/plugin/Play/Storage.cpp) collects the events. [LoadProof](../../Code/sync/join/rules/LoadProof.cpp)
requires preparation, a successful return, a world event and a usable player. A transfer also needs the
expected file name and SKSE record. On refusal before preparation, clear the Journal fade and resume.
Once preparation starts, the old world may be unusable. A slow native call can outlast the join deadline.
On an unrecoverable partial load stop shared edits and report the failure. Never silently load another save.
[Session E2–3, E6–10](../requirements/features/session.md#engine-facts).

Keep the listener. After the host loads, [`Game::ResumeHost`](../../Code/sync/game/Restore.cpp) rebuilds
the roster. Restore saved characters at their saved positions when possible. A guest missing from the
save keeps their current character and arrives on the host player's spot. A wipe brings everyone back
alive. Block guest save and load UI, explain denied actions and suppress repeated autosave warnings.

**Leave.** A lost connection is an immediate leave. Remove the character and its remaining summons, including raised servants and summoned mounts. Dismount riders safely first. Do not restore summons on return. Ordinary death while connected follows magic R2. Release claims, finish outstanding choices safely, retarget followers and discard stale callbacks. Restore local settings and explain departure. Host departure ends the session.

**Checks.** Start with the [arrival](../../Code/tests/games/arrival_flows.cpp),
[restore](../../Code/tests/games/restore_flows.cpp), [admission](../../Code/tests/games/admission_flows.cpp),
[play session](../../Code/tests/games/play_session_flows.cpp) and [Steam visit](../../Code/tests/games/steam_visit_flows.cpp)
flows. Compare with `join_flows.cpp`, `save_flows.cpp`, `host_load_flows.cpp`, `session_exit_flows.cpp`
and `steam_flows.cpp` at `dc4d621a2`.

Change a door before capture, give a reward after capture but before file pickup, and change the door during
transfer. Verify the initial image, both later edits and exactly one gift. Refuse a save and replace an in-flight
world. Cover refusal before revert, delayed completion, two loads, picker refresh, rewind, second characters
and disconnect during a trade. The last complete local save must play independently.

### 9. How features cooperate

```text
                     guard forces dialogue
                               |
                 host ends incomplete offers
                    completed trades stand
                               |
              publish the current conversation
                      /                 \
               Ana's game             Ben's game
               closes shop           closes journal
                      |                    |
              shows choices         joins current step
                      \                   /
                    first valid choice wins
```

```text
on forced start pick the target and retire interrupted offers
on each game block old input and close active windows locally
on local close show the latest step if the conversation is still active
on pick compare participant, conversation, displayed list and step
```

`sync/dialogue/rules/` owns this sequence. Order the interruption with trades. A committed transfer stands even if its notification arrives during closure. Reject later submissions from the old menu. Each game closes its own windows without waiting for anyone else. A slow game can miss a choice. Retry local recovery on a safe UI transition and report persistent failure. A late callback cannot reopen a finished conversation or interrupted trade. A new menu opened by the choice belongs to its picker. Dialogue R8, E1–5.

**Ordinary conversation.** Keep one speaker and a set of participants. Joining that conversation resumes its current step. Show the union of lines with eligible names. Keep one keyboard and wheel highlight, private mouse hover and a first-row fallback. A click carries the exact list and row identity. On change reject the stale click even if the row index still exists. Evaluate §7 per speaker candidate. The host chooses the response and runs one fragment. Preserve auto-advance, shared skip, picker chat, subtitles at distance, local audibility and current lip motion. Resume from a personal menu only if still participating. End on last departure, speaker loss, combat or death. R1–7, E11.

#### What crosses feature boundaries

```text
                   attacker reports a blow
                              |
                 combat selects the right report
                              |
                     death changes one life
                       /          |          \
                   physics     scripts     spectating
                      |           |             |
                  body claim   one deed     watch a survivor
```

```text
read another feature's published facts by value
send a named request to the owner of a change
publish the accepted fact after that owner's records change
never let two observers award the same consequence
```

One feature owns each decision, including its native sequence. Use a direct call or an ordinary typed message. The game connects them. A hit observer cannot kill the actor independently. A scripted death enters the same life handler with its own cause.

| Feature folders under `sync/` | Decisions and first smoke evidence under `tests/games/` |
|---|---|
| `combat/`, `magic/` | Same horse excludes hits first. Otherwise the attacker's game judges player attacks, including block and armour. The struck player's game judges NPC and hazard hits. The host judges the remaining NPC interactions. Combat prefers greatest recent harm and resists switching on each hit. Apply caster perks and target resistance once. Player against player causes no crime, XP, kill credit or NPC retaliation. Helpful spells still earn credit. Preserve personal summon limits, shared sky and clock changes. `combat_flows.cpp`, `friendly_fire_flows.cpp`, `trap_flows.cpp`. |
| `stealth/`, `crime/` | Use each NPC's detection of the actual doer. Never count another player as a witness. Retain witness evidence through reporting. Keep one warning count and bounty per applicable jurisdiction. `stealth_flows.cpp`, `crime_flows.cpp`, `party_aggro_flows.cpp`. |
| `death/`, `spectating/`, `respawn/` | A dead player keeps gear and leaves a draggable body, with no loot prompt or ash pile. Allow spectator switching, chat and Journal. Retain story camera priority. Travel dead. Count ten seconds of playing time from death or end of living combat, whichever is later. Return at a living player. Everyone dead enters §8. `death_flows.cpp`, `resurrection_flows.cpp`. |
| `actors/`, `movement/`, `animation/`, `head_tracking/` | Publish appearance, process changes, active loops, interruptions, placement and gaze. Resolve incompatible actions from known state before starting where possible. Choose recovery in a handler. Preserve native head, eye and first-person aim behavior. Distant NPC detail can be coarse. `actor_state_flows.cpp`, `animation_replay_flows.cpp`, `copy_playback_flows.cpp`. |
| `physics/`, `mounts/`, `kill_moves/` | Use §3 motion ownership and §§4–5 for coupled actors. A handoff publishes the last accepted pose and new writer together. Old samples cannot move a dropped, dragged or taken body. `physics_flows.cpp`, `mount_flows.cpp`, `pair_hold_flows.cpp`. |
| `world/`, `scripts/` | Publish host-selected rolls, locks, activation, placements, map discoveries, one marker, stages and shared scene effects. Forward personal interactions to the owner. Restore state without replaying activations. `story_flows.cpp`, `world_write_flows.cpp`, `cutscene_flows.cpp`. |
| `followers/`, `dialogue/`, `inventory/` | Follow the latest recruiter or follow order. A temporary substitute changes no contract. Anyone may trade, command or dismiss. Use shared container handling and §6. `follower_flows.cpp`, `dialogue_races.cpp`, `container_transfer_flows.cpp`. |
| `travel/` | A real destination change brings everyone. Local scripted displacement can stay personal. Check living players' fast travel and carriage restrictions and name the blocker. Bring active followers and eligible horses once. Land at the leader's exact spot and facing. Exempt overlapping arrivals from collision only until separation. Keep the ten-second leash around the host even when dead. `travel_flows.cpp`. |
| `time/` | One party wait or sleep with no veto. Advance time once and grant each player's own rest benefits. Personal menus keep time moving. Apply the slowest active scale and release each source independently. `wait_flows.cpp`, `clock_weather_flows.cpp`. |
| `tools/`, `session/` | Separate typed chat from system notices. Show costs, shared finds, deaths, roster, health and moving markers. Mirror host difficulty and restore personal settings. Route debug commands through ordinary entry points. `party_marker_flows.cpp`, `dev_command_flows.cpp`, `session_settings_flows.cpp`. |

## Implementation

### 10. Keep the harness usable through the rewrite

```text
          harness commands       player input       plugin callbacks
                  |                    |                    |
                  +---------- typed game entries -----------+
                                       |
                          same handlers in every build
                                       |
                   observations, snapshots and diagnostics
                                       |
                    status files, UI and smoke assertions
```

```text
create the game with real or fake feature ports
give each caller only its command or observation interface
stop ingress, unregister callbacks and drain work before destruction
```

**Replace the current global access.** Sixteen files under `Code/harness/` and eight under `Code/plugin/` include `core/World.h`. Only two of the eight are UI. Keep the external command names, responses, status fields, traces and timing observations used by the scenario runner. Make these dependencies explicit in the same cutover.

| Current callers | Replacement |
|---|---|
| `TestHarness/Commands*.cpp`, `ControlFiles.cpp`, `Session.cpp` | Inject the same typed input, world and session entry points used by play. Keep raw diagnostic engine reads separate. |
| `Status.cpp`, watches, animation and dialogue traces, terrain and stream checks | Read immutable snapshots and subscribe to observed events. Preserve ordering and correlate the observation to its action. |
| `Ui/UiInput.cpp` and `Ui/UiService.cpp` | Send named inputs and draw the current menu, chat and roster values. No lookup of mutable game state. |
| `Plugin.cpp`, `SkyrimEngine.cpp`, `CoSave.cpp` | Construct the game and supply ports. Route frame, load and save callbacks into session entry points. |
| `Diagnostics/{EngineReads,Profile,Snapshot}.cpp`, `HotReload/PluginUnload.cpp` | Separate native observations from game snapshots. Stop tasks and release subscriptions while code and handles still exist. Fence late callbacks by world and instance lifetime. |

**Keep the assertions.** Retain `tests/games/Party.cpp`, fixtures, memory transport and flow vocabulary where practical. Replace `HostSeams.cpp`, `GuestSeams.cpp` and `StillBridges.h` dependencies with the same feature entries. Move fake operations under `tests/fake/` by feature. Let `FakeInventory` invalidate references, `FakeAnimation` report reentry and partial starts, and `FakeJoin` delay or refuse work. A fake emits facts. It cannot call a second implementation of the rules to decide what should happen.

`tests/host_authority/session.h` should inject several authenticated senders into one host. Keep existing router, item, dialogue, physics, save and joiner cases. A host-only test checks the chosen result. A GameTests flow must also see the result on the other games. Include a command-to-status case and teardown during an outstanding observation before relying on the harness for final validation.

### 11. Build order for the full rewrite

```text
                    shared core and fake engine
                                |
                        cup and inventory
                                |
                       copies and playback
                                |
                      movement and animation
                                |
                       arrival and restore
                                |
                       mounts, then kill moves
                                |
                    review the working pattern
                                |
                   parallel work by requirement
                                |
                 spontaneous engine conditions last
                                |
                   complete offline smoke gate
                                |
                    final Steam 1.7.104 duo
```

```text
for each slice
    replace its decisions across hooks, sync and native helpers
    exercise the handler and real feature through the fake
    compare every changed expectation with its named requirement
    close each native slice with a short live check and record remaining gaps
```

**Loaded actors.** The host announces the NPCs in both its high and middle-high process lists. A move between those lists preserves the actor's identity. Without a first graph sample a copy continues Skyrim's own graph update. When the host has no actor in either list, an NPC in cells loaded only by a guest stays hidden, even on the far side of the party. The travel boundary keeps players near one another. A summon, bought horse or placed follower must acquire one host identity before its local representation can appear. Its feature must account for the creator's local reference when applying that announcement.

On admission the host writes the actor snapshot before the guest's first life on the ordered channel. A later life change requires a role created by that admission. The guest registers existing placed references before hiding anything unannounced. A load creates a fresh set of records and registrations in `Game::Replace`, including a new `Copies` that waits for the initial life.

**One author establishes the pattern.** Rewrite in place. A partly broken plugin is acceptable. Bring up the smoke target early without keeping a second implementation. Each row below must run through GameTests before depending on it in the next one.

| Order | Work and exit condition |
|---|---|
| 1. Core and fake | Two games, authenticated inputs, serial update and between-frame queue. Establish include boundaries and a working command and status read. |
| 2. Cup and inventory | Prove §2's tap, blocked hold, private credit, refusal, reentry and alias transfer. Agree on the Wire calls here. Cover split arithmetic and conflicting spends. |
| 3. Copies and playback | Create and retire a representation. Suppress duplicate simulation. Rebuild appearance, hands and state. Reject stale callbacks after 3D replacement. |
| 4. Movement and animation | Share playback time. Lose a pose, interrupt graph inputs and resume from a sync point. Simulate a queued clip outliving its requester. Exercise teleport, handoff and reliable rest. |
| 5. Arrival and restore | Interleave mutations with save request, capture, file pickup and transfer. Join with the cup gone, a current loop and correct private state. Load with a missing character. |
| 6. Mounts | Exercise immediate start, refused race, late seat grant after a free start, partial link, two passengers, detach, rebuild and driver loss. |
| 7. Kill moves | Use the same activity rules. Reject a ridden victim. Cover wind-up, grant, late answer, replay, victim restrictions, suppressed local credit, both callback orders, fall and recovery. |

Review §§1–3 against the working code. Use the implemented mount as the reference. Start parallel work only once the sequence passes and a reader can trace every decision. Reject an adapter or fake that computes an answer a rule should derive from observations. Split mixed hook files once and assign each intercept to one owner.

| Owner after the reference features | Files and responsibilities |
|---|---|
| Integrator | Shared headers, build lists, game construction, shared hook entry files, harness, plugin, common fixtures and layout checks |
| Session | Session, save, join, leave, character selection and restore |
| Party and items | Party rules, rewards, items, payment and inventory UI mechanics |
| Presentation | Copy, actors, movement, animation and head tracking |
| Motion | Physics and mounts, including every passenger adapter |
| Combat | Combat, all kill moves, death, spectating and respawn |
| Magic and detection | Magic, stealth and crime |
| Story | World, scripts and conditions |
| Conversations | Dialogue and followers |
| Travel and time | Travel, time and tools |

Each feature owner edits its own folder, hooks, adapter, messages, fake and cases. Agree on public inputs with the consumer. Only the integrator changes common files. Prove explicit script contexts before tackling spontaneous conditions. Assign one owner to the whole final condition path.

#### Evidence for acceptance

```text
                   requirement or inherited rule
                                |
                    named case and assertion
                                |
                   fast run through real handlers
                                |
                 native uncertainty still present?
                                |
                         final game check
```

```text
map every R and inherited bullet to an assertion
preserve case names or record an explicit replacement
track missing, skipped, changed and engine-only coverage separately
```

**Offline gate.** Require GameTests for each slice and the integrated rewrite. Keep UnitTests, HostAuthorityTests, wire coverage and applicable TPTests. Use tags such as `[req:party/party-payment:R5]` and `[req:features/kill-moves:R2]`. Pair inherited bullets with their general or party rule. Cross-check discovered cases against each “Checked by” list. Review stale assertions against the selected behavior, including pooled sale income, excess pelts, guest-only scenes and leaving summons. Record why an expectation changed. A broken harness needs its own repair. A green smoke run alone cannot establish native safety.

**Game checks.** Finish each native slice with a [short live check](testing.md#native-slice-checks) after the offline gate. The [placed pickup check](testing.md#local-pickup-path) verified startup and item transfer. For copies and movement, include [a keyboard carry observed by the other game](testing.md#copies-and-movement). Keep broader runs for final integration. Skip baselines and routine reruns between changes. Keep the existing optional 1.6.1170 configuration. Normal work targets Steam 1.7.104. At the final gate first check the narrow native assumptions below in isolation, then run the relevant integrated scenarios. Separate harness faults from gameplay failures with captured observations. Add a fast reproduction before fixing confirmed defects. Avoid repeated runs to chase intermittent failures without new evidence.

| Final check | Required evidence |
|---|---|
| Animation and mounts | Clip callback survives replacement. Verify gait, controller and rider links with deletion, rebuild and multiple passengers. No raw reader outlives its storage. |
| Pair recovery | Trace instance, contact source and actual queued task through delivery, including null local credit. Verify one death, restored controls and the fall. |
| Inventory | Observe reader completion, safe aliases, the Golden Claw stage change, one fine and no stale lists after mutation. |
| Scripts | A guest alone starts a scene. Negative sight waits for actual loss. An unrelated roll runs once. Compare live and loaded causes, both Nirnroot uses, pelts, pendant sale and delayed fares. |
| Load and harness | Match save, co-save and intervening changes. Distinguish refused, pending and completed loads. Verify character retention, reward count, status and teardown. Delay one menu close through a forced choice. |

**Evidence limits.** Numeric references concern 1.7.104 unless the cited note says otherwise. Treat additional disassembly observations as leads. During implementation record the build, function, call order, observed result and remaining doubt in `docs/re/` and the project journal. Keep measured behavior separate from proposals.

**Open questions.** No gameplay choice blocks implementation. Verify native reader lifetimes, attribution across queued work, quest filter availability and which spontaneous callers can defer missing sight. Precompute eligibility where practical. Measure handler cost, incremental builds and lint before adding machinery.
