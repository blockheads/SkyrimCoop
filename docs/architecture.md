# Architecture

The host runs the world. Each player's game runs its character. The host orders actions that can change
shared state, including its own player's inputs. [Requirements](requirements/README.md) define the results.
The [rewrite design](design/rewrite.md) explains the engine constraints and gives worked examples.

## The order of one frame

Start in [Game.cpp](../Code/sync/game/Game.cpp). Two functions show when each feature runs.

- `UpdateAt` puts local input in the same queue as remote requests. The host drains one batch,
  settles it and publishes the frame. A reload can replace the world during that loop.
  [Session](../Code/sync/core/Session.cpp) keeps subsequent packets for the next drain.
- `BetweenFrames` applies changes that need Skyrim. For example, a forced greeting gets a chance
  to close a shop before a queued purchase goes through. Riders and paired actors are identified
  before a copy can be retired. Scripts run after the world changes and before save capture.

Follow [the host's request order](../Code/sync/game/Requests.cpp) when connecting features.
Physics gets the first chance to consume movement for a body it controls. A paired death can finish
a request before the actor record changes. [Actor follow-up](../Code/sync/game/Actors.cpp) reads
the role after the update. Inventory receives the remaining requests last.

## Follow a pickup

Ana holds a cup. Ben taps it while another player reaches for the same cup. Follow one input from Skyrim
to the host and back.

1. The [intercept](../Code/hooks/Intercepts/Pickup.cpp) forwards pickup 40533 to
   [ItemInput](../Code/plugin/Play/ItemInput.cpp). For a tracked pickup, the callback checks
   `CanControl()` and posts a subject ID to the current world's queue. Skyrim's original pickup
   waits for the grant. No engine pointer enters the queue.
2. [GameInput](../Code/sync/game/GameInput.cpp) drains the queue. [Inventory](../Code/sync/inventory/Pickup.cpp)
   reads the stack the player saw. [Session](../Code/sync/core/Session.cpp) orders the host's own input with
   guest requests from the corresponding ENet connections.
3. [HostInventory](../Code/sync/inventory/HostPickup.cpp) looks up the player, any previous decision and
   the host's native stack. [DecideTake](../Code/sync/inventory/rules/Pickup.cpp) compares the life, reference,
   stack and count. It returns a grant naming the sender or a refusal with any needed roll correction.
   The host ends the grip, records the whole quantity and marks the cup absent on the first valid take.
   Later taps lose even while another game's model is still visible.
4. Between frames, [Hand](../Code/sync/inventory/Hand.cpp) and [Objects](../Code/sync/inventory/Objects.cpp)
   handle release and cleanup. [Hand rules](../Code/sync/inventory/rules/Hand.cpp) match a grip to its
   owner and action. A refused hold can release only that press. A taken cup must leave every hand.
   If Ana is already holding a plate, the adapter leaves it alone.
5. The winner calls [Skyrim's original pickup](../Code/adapters/Inventory/PlacedItems.cpp) once. The adapter
   rechecks the placed reference, stack, menu readers and held object immediately before the call.
   Everyone else removes their physical reference without collecting it. The winner compares all stacks of
   that base before and after the call. A script may consume the item or change ownership. Report the
   difference to the host. If the read must wait, repeat only the read.

The [object record](../Code/sync/inventory/ObjectTypes.h) keeps one pending operation per reference. The grip
claim is separate within that record because a tap can arrive while the claim is in flight. A reply for
the old press cannot clear a newer press. A late reference wakes its own work. A cup already taken in a
different cell can wait for that cell to load while the guest enters the world.
[Object rules](../Code/sync/inventory/rules/Objects.cpp) decide which updates to ignore, when a grant
needs an immediate release and which operations block a save. A pending tap or leveled roll has no credit
to save. Once a grant arrives, the winner must reconcile the bag even if the original refused the pickup.
The final step can only remove a remaining reference. It cannot trigger another pickup.

[PlacedItems](../Code/adapters/Inventory/PlacedItems.cpp) resolves placed references and
[registered drops](../Code/adapters/Inventory/Drops.cpp). For the old guest gate, alias tracking and
inventory notifications, see `dc4d621a2:Code/hooks/PlayerCharacterHooks.cpp`.

The adapter reads pose from a single rigid body. A stationary hand refreshes its pose every 250 ms
to recover from packet loss.
On the other games a keyframed body stays in place between samples. Release, pickup
and disconnect restore the body's own motion type. Only the between-frame call may do that work. A
newly loaded world discards old body identities.

[Bag](../Code/sync/inventory/Bag.cpp) rereads the affected item type after equip and container events.
When a host adjustment is pending, compare to the count before that adjustment. If the player has
already spent eight of ten gold and another seven are due, the resulting balance is zero after the host
correction. The [crossed debits test](../Code/tests/games/commerce_flows.cpp) checks both copies.

Skyrim can roll two different books for one placed reference. A mismatch leaves the item available. Only
a leveled reference with matching count and extras can use the host's base. After the native operation the
guest reads the reference again and submits a fresh request. The host can award the book to another player
in the meantime.

A handler is a named pure function. Give it records and IDs and let it make the comparison. The feature
owns the records, invokes the handler and acts on the result. An adapter reads native facts and performs
approved operations. A feature that needs no engine work needs no port.

Trace [the original cup flows](../Code/tests/games/pickup_flows.cpp), [stack and script cases](../Code/tests/games/stack_pickup_flows.cpp)
and [the same path over ENet](../Code/tests/games/transport_flows.cpp). The tests use the production game,
messages and decisions with a [fake inventory](../Code/tests/fake/FakeInventory.cpp). Pin the published
view with `game.Items().Status()` in a callback. Only the host has `game.HostItems()`, and that access closes
when the world is being replaced.

### When Skyrim can refuse

A quest may care about the exact item in a chest. The host records the requested transfer before calling
the port. [HostAliases](../Code/sync/inventory/HostAliases.cpp) keeps competing requests in order for
that one stack. [ResolveAlias](../Code/sync/inventory/rules/Alias.cpp) compares the pending move with
the observation of both holders. An uncertain result schedules a read. Repeating the move could fire
the quest twice. The [smoke case](../Code/tests/games/alias_flows.cpp) checks both the native call count
and the result that reaches the guest.

### When two transactions overlap

[Barter](../Code/sync/holders/rules/Barter.cpp) checks the selected stacks, list revision, till and
customer's funds. The customer's Skyrim supplies the unit price after Speech modifiers.
[HostBarter](../Code/sync/holders/HostBarter.cpp) reads the merchant and vendor chest again,
applies the list changes and credits the customer only after both sides have moved. An interrupted
write queues the matching returns. A forced conversation retires open menus and pending presses
while preserving earned Speech, completed transfers and outstanding returns.
[Talk](../Code/sync/game/Dialogue.cpp) observes the current speaker before
[DecideVote](../Code/sync/dialogue/rules/Conversation.cpp) judges the greeting. A second call
from the same NPC can start a new conversation in the frame Skyrim ends the previous one.
A menu opening already on its way to the host gets its matching close in the same ordered stream.

For an amount already spent locally [Amounts](../Code/sync/inventory/rules/Amounts.cpp) computes
the correction the host returns and any payment due to a trainer. [Party payment](../Code/sync/party/rules/Payment.cpp)
chooses whose holdings count and splits the charge. [HostCommerce](../Code/sync/inventory/HostCommerce.cpp)
applies the returned amounts to the players' bags.

Use `CountItem` to ask how many of a form a player has. Use `CountStack` for a particular owner,
enchantment or equipment state. `StackKey{item}` explicitly selects the plain stack. A counted hand-in
spends plain items first, then other spendable stacks in deterministic order. Worn items, quest
bindings and stacks marked as unwearable are excluded from ordinary charges. A story key held in
any variant counts as received, including while joining. The [arrival cases](../Code/tests/games/arrival_flows.cpp)
cover grants during transfer and failed equipment readback.

[Installation](../Code/sync/join/Installation.cpp) checks equipment and bindings before ordinary count
adjustments. It waits for a busy reader and fails arrival if the inventory stays unreadable.
[Storage](../Code/plugin/Play/Storage.cpp) implements [SavePort](../Code/sync/join/SavePort.h) with
[native equipment operations](../Code/adapters/Saves/Equipment.cpp). Offline games use
[FakeSave](../Code/tests/fake/FakeSave.cpp).

### What an ordinary save pins

The host reuses the party record while character sheets, bags and floor objects stay the same.
[Samples](../Code/sync/game/Save.cpp) captures each guest's position, resource damage, elapsed effect
time and the pose of a carried drop outside the host's loaded cells. [ApplyGuestSamples](../Code/sync/join/rules/Restore.cpp)
matches the character, account and life at write time. Each resource keeps its saved value until the
owner reports a compatible permanent maximum. A held object must still be present and unplaced.
The [guest pool](../Code/tests/games/guest_pool_flows.cpp) and [drop](../Code/tests/games/drop_flows.cpp)
cases check that later reports leave an earlier save intact.

[ItemForSave](../Code/sync/inventory/rules/Drops.cpp) distinguishes an ordinary party record, a new
transfer and a projection onto a previously loaded file. Reuse that file only while its saved floor
references and bound items agree with the current world. The [catalogue check](re/systems/save-boundary.md#choosing-a-solo-catalogue-entry)
runs before both hosting and backing up the guest's solo world.

The host [reads the current pair](../Code/plugin/Play/Storage.cpp) while Skyrim loads.
A guest that already holds the same world and other mods' data receives only its new private
record. [RememberStory](../Code/sync/game/Save.cpp) marks the quest journal and screen effects
as soon as the host resumes a reused file, even if the guest needs to wait. The
[reload cases](../Code/tests/games/restore_flows.cpp) exercise a quest advancing, a fade
expiring and a same-size edit to another mod's record.

### Which finds appear in chat

For a key, [HostInventory::OnTake](../Code/sync/inventory/HostPickup.cpp) returns the winner and
the item name. [Game::Host::OnTake](../Code/sync/game/Transfers.cpp) announces the find before
passing the pickup to crime.
A bound quest object waits for Skyrim to confirm the change.
[Complete](../Code/sync/inventory/HostAliases.cpp) returns all bindings committed that
frame. [Game](../Code/sync/game/Game.cpp) sends those facts to party chat before
processing later requests. Inventory supplies the display name. A key copied to other
bags or a reward delivered to a late arrival has already been announced.

For a chest, [RecordTransfer](../Code/sync/game/Transfers.cpp) accounts for the quantity Skyrim
actually moved. [CreditHolderTake](../Code/sync/holders/rules/Transfer.cpp) distinguishes the first
part of a take from the rest. A quest key bound to a particular reference stays unique. An ordinary
key goes to each player missing it. Transfers between players do not trigger a discovery message.

### When a player chooses a gift

Skyrim asks the host for a number when a script opens a gift menu.
[Scripts](../Code/sync/scripts/Gifts.cpp) keeps the waiting script on the host and offers the
choice to the player who picked the line. Both players need an active offer. The host uses
the NPC's own inventory. A guest taking supplies first reads that inventory through
[the normal container list](../Code/sync/holders/Holders.cpp).
[Gift rules](../Code/sync/holders/rules/Gifts.cpp) decide when to show the menu.

Selections and dismissal use the same ordered queue. [HostHolders](../Code/sync/holders/HostHolders.cpp)
checks the participants and values only the items that moved. A refusal adds nothing. Closing the
menu returns the total once. When interruption resumes a script, Skyrim can still have a final
selection queued. The picker keeps the old ticket through that input and holds any new invitation
until the old window is gone. [The game cases](../Code/tests/games/script_dispatch_flows.cpp)
cover this overlap, a slow stock read, the NPC dying mid-transfer and a save during the write.

### When an actor's 3D changes

[Copies](../Code/sync/copy/Copies.cpp) uses a world, actor life, local registration, model and graph to
identify the object a callback saw. [Representation](../Code/sync/copy/rules/Representation.cpp) decides
what to rebuild. A changed race can replace the model. A new health or aim sample can keep the installed
actor visible. A retired life cannot start a new action. If Skyrim accepts an equip but finishes it
later, the next frame checks the actor again without issuing the command twice. A replacement model or
a new report can start a fresh attempt.

[ActorCopies](../Code/adapters/Actors/ActorCopies.cpp) reads the local character and resolves each
other player's temporary actor by handle, identity and form number. The game publishes the copy's
registration separately from the model and graph. A head can acquire its material later. A lost handle
clears the registration so the next actor can take its place. Appearance changes install a fresh private
NPC base because a background head build can still read the old one. The wire carries typed face fields
and visible equipment. Inventory accounting uses the separate stack records. A resolved
[reference](../Code/adapters/Actors/Reference.h) keeps the actor alive during a native call. The
[hook callbacks](../Code/plugin/Play/Runtime.cpp) use the same activity rule as the serial view,
including while a new copy is still being built.

### When an actor moves and animates

[Motion](../Code/sync/movement/Motion.cpp) sends a reliable start, teleport or rest and keeps the
latest intermediate sample per actor. [Motion rules](../Code/sync/movement/rules/Motion.cpp) reject a
previous driver's sample after a handoff. The receiver keeps the writer's original ticks for ordering.
[PlaybackClock](../Code/sync/core/PlaybackClock.cpp) maps movement, graph updates and paired starts
onto the local playback timeline for each actor and writer. A handoff preserves the pose. The new
writer supplies its own timestamps. After loading a save, a restored pose has no running clock.

The [movement adapter](../Code/adapters/Actors/Movement.cpp) places a copy after a cell change or
large jump. A registered actor can return to a loaded cell before its model exists. For nearby grounded
movement the adapter publishes every active goal together. A controller omitted from this frame stops
following its previous goal. The job reads one immutable snapshot and steps the controller even at rest. A gap under half a
game unit aside and four of height becomes a zero step so nearby clutter can sleep. The [keyboard carry run](design/testing.md#copies-and-movement) records what
the other game's model and physics body did.

[Population](../Code/sync/copy/rules/Population.cpp) compares the host's high-process references
to its last observation. A known handle with a missing model stays in the roster. A replacement
takes a new life. A guest adopts an existing placed reference or creates a temporary actor for a
host spawn. Only the latter is deleted when it leaves. The guest holds its other residents out of
AI and model loading. [The native registry](../Code/adapters/Actors/Population.cpp) takes a handle
before either completion callback releases its job, then checks the current owner between frames.

Movement and [animation](../Code/adapters/Animation/ActorAnimation.cpp) consume the same list of
sources. Each actor job reads the copy and its remote driver from [one immutable snapshot](../Code/adapters/Actors/Movement.cpp).
[`DecideActorStep`](../Code/sync/copy/rules/Population.cpp) gives a local rider control even while the
previous driver's pose is still visible. A horse following a remote rider skips both AI jobs.
For an ordinary copy, the update maintains the actor's body and the package check keeps it idle.

Graph jobs look up the graph address,
then verify the actor, form and manager lifetime. A point carries props and a full set of variables.
Subsequent events and steps can carry exact word edits relative to the previous owner input.
The [live carry](design/testing.md#native-player-animation) measures actual foot movement.

[Replay](../Code/sync/animation/rules/Replay.cpp) checks the next operation and update. Events wait for
their update's playback time. A gap requests current state from the owner. If the graph is temporarily
unavailable, the owner keeps the request until it can capture the state. Other games install that state
without replaying the missing events. [ClipQueue](../Code/sync/animation/ClipQueue.cpp) serializes loads per slot. The
[native reader](../Code/adapters/Animation/ClipFiles.cpp) retains the callback and lock through the final unlock. The [lifetime cases](../Code/tests/games/clip_lifetime_flows.cpp)
include a worker holding the lock and a callback that runs before the queue operation returns.

The [graph playback tests](../Code/tests/games/graph_playback_flows.cpp) check timing with differing
game uptimes. The [ENet flow](../Code/tests/games/transport_flows.cpp) runs the guest two minutes ahead.
The [seating rules](../Code/sync/mounts/rules/) compare graph progress in the writer's original ticks.

`NotifyGraphRefresh` carries the minimum generation, operation, update and timestamp that the host
will accept. A stale capture leaves the request pending. Both local and Steam sessions check
[`kProtocol`](../Code/encoding/Values/GameVersions.h) during [admission](../Code/sync/game/AdmissionWire.h).
[HostConnections](../Code/sync/game/HostConnections.cpp) compares the installations before offering a character.

### When another player enters combat

A rest request takes the current players, their lives and combat observations.
[Rest](../Code/sync/time/rules/Rest.cpp) checks again while the menus open.
A stale combat report belongs to the previous life. The feature returns a refusal
to [Game](../Code/sync/game/Requests.cpp), which tells the starter.
[Fast travel](../Code/sync/travel/HostTravel.cpp) checks combat at departure and
on each valid reply. A clear final reply still waits until the rest of that input
batch has been read. This lets a combat report later in the same batch stop the trip.

### When a player joins mid-action

[HostOutput](../Code/sync/core/Session.h) gives the caller a choice. Use `Publish` for durable edits that
must catch up with the image in transit. Use `Broadcast` for live events. For example, a new player needs
to see that the party has the claw. They should never hear the pickup sound for an earlier transfer.
[This host test](../Code/tests/host_authority/pickup_tests.cpp) checks which packets reach the new player.

[Visits](../Code/sync/join/Visits.cpp) matches the save files to the capture and transfers the image.
[WorldLoad](../Code/sync/join/WorldLoad.cpp) assembles the incoming save, tracks the native load and
acknowledges installation. [ResolveCharacter](../Code/sync/join/rules/Arrival.cpp) chooses the character
and its first missing reward.

After Skyrim loads the host's save, [`Game::ResumeHost`](../Code/sync/game/Restore.cpp) calls
[FollowHost](../Code/sync/join/rules/Restore.cpp) to rebuild the roster before guests load.
[Installation](../Code/sync/join/Installation.cpp) tries the saved position for a living guest when available.
A guest missing from the save keeps their current character and starts on the host player's
[exact spot](requirements/features/travel.md), as on a voluntary join.

### When a second player wants to ride

Walk through [the passenger cases](../Code/tests/games/passenger_flows.cpp) alongside this path.

1. [`RideInputs::Begin`](../Code/sync/mounts/RideInputs.cpp) records a local start on a free horse.
   For an occupied horse, `RideInputs::Board` posts the rider, horse, ride and press number and waits
   for a seat offer.
2. [`DecideBoard`](../Code/sync/mounts/rules/Boarding.cpp) compares those identities with the current
   players and roles. [`HostMounts`](../Code/sync/mounts/HostMounts.cpp) holds the rider's place until
   it receives a result for this offer or the ride ends.
3. [`BoardingNodes`](../Code/sync/mounts/rules/Passenger.cpp) checks the actual driver slot. A passenger
   filling an empty slot could steal the controls. [`TryInstallSeat`](../Code/sync/mounts/Seating.cpp)
   calls the port and reads the link, controller and graph again in the same frame. [`ResolveSeat`](../Code/sync/mounts/rules/Passenger.cpp)
   tells `TryOffer` when to report and when to clear [the attempt](design/rewrite.md#b-who-can-judge-the-seat).
4. On other games, `DecidePassengerSeat` links early and seats at the right animation tick. If only half
   the seat installed, [`Track`](../Code/sync/mounts/Links.cpp) releases that half. A rebuilt model gives
   the same rider a fresh attempt. [`DecideCleanup`](../Code/sync/mounts/rules/Dismount.cpp) checks
   that a late detach belongs to the original interaction.

### When Skyrim selects a kill move

[Skyrim's action selection](../Code/adapters/Pairs/Actions.cpp) calls
[`PairCallbacks::Select`](../Code/sync/kill_moves/PairCallbacks.cpp) with both registrations. It reads
the current world's immutable view and posts a candidate. Refusing the targeted start lets player
controls retry immediately as an ordinary swing. On the next update
[`KillMoves`](../Code/sync/kill_moves/KillMoves.cpp) admits that same wind-up once.
[`HostPairs`](../Code/sync/kill_moves/HostPairs.cpp) checks the owner, NPC eligibility and the
[same roles as mounts](../Code/sync/party/Activities.cpp) before claiming both actors. HitFrame,
interruption or a one-second deadline closes the swing. A late grant releases the roles.

On a grant, [`Start`](../Code/sync/kill_moves/Perform.cpp) observes both actors before and after the call.
The rule checks for a new matching instance. A failed call can leave one half running. Read both actors
again after stopping the first half, since that call may also stop the second. Read the partner again
after restoring the lead. A [new interaction](../Code/tests/games/pair_recovery_flows.cpp) can already
own the partner's camera and controls.

The [death rules](../Code/sync/kill_moves/rules/Death.cpp) match the queued job to that instance even
after the animation ends. The starter reports the blow. The host checks the current life and names the
writer of the fall. [Motion](../Code/sync/movement/Motion.cpp) keeps the latest sample for a drag
or disconnect. Each receiving game corrects the ragdoll once on entry and once at rest. A loaded save
restores the body's position and ends the old writer's claim.

[These tests](../Code/tests/games/blow_flows.cpp) put two pairs in progress at once, deliver their
blows in reverse order and unload a victim before credit arrives. The [native notes](re/systems/rewrite-pairs.md)
trace the instance, queue, statistics callback and shutdown order.

## The layers

| Under `Code/` | Owns | Keep out |
|---|---|---|
| `sync/<feature>/rules/` | Pure decisions on values, including refusal and cleanup | Native handles, mutable stores, services, I/O |
| `sync/<feature>/` | Entries, owned records, applying answers, ports | Skyrim headers and other features' private state |
| `sync/party/` | Shared player selection, ownership and payment rules | Per-feature copies of the same rule |
| `sync/core/` | Identities, order, scheduling and delivery | Feature dependencies |
| `sync/game/` | Constructing and connecting features | Gameplay choices |
| `sync/copy/` | Local representation of another game's actors | Independent simulation and rewards |
| `encoding/` and `network/` | Wire values, codecs and transport | Gameplay and Skyrim |
| `hooks/` | Intercepting, forwarding and calling the protected original | Decisions and feature records |
| `adapters/` | Reading native facts and executing approved operations in the right context | Choosing winners, timing policy and authority |
| `engine/` | Typed Skyrim layouts and entry points | Co-op concepts |
| `plugin/` and `harness/` | Lifetime, UI, commands and observations | Special versions of production logic |
| `tests/` | Unit and host cases, in-process games and fake operations | Dependencies from production code |

[`scripts/check.sh`](design/testing.md#handler-rewrite) includes the strict [layout check](../scripts/check_layout.py).
Rules can include values and pure helpers from their feature, core and party. Expose values through
`*Types.h` and `*Values.h`. Ports, callbacks and worker exchanges share values and narrow interfaces.
Each sync port needs an include under `tests/fake/`. The compiler checks overrides and the tests
exercise the implementation.

The filename tells you who runs a feature's code. For example, the host decides a pickup in
[`HostPickup.cpp`](../Code/sync/inventory/HostPickup.cpp) and every game applies it in
[`Pickup.cpp`](../Code/sync/inventory/Pickup.cpp). [Clang checks](design/lint.md#ast-rules) that methods of
`Host` classes stay in `Host*.cpp` and the other feature classes stay in separate files.

Hooks can import engine, adapter, hook support, common and base headers. A hook calls its adapter through
[`Inputs.h`](../Code/plugin/Play/Inputs.h). The plugin connects the hook files that still have a callback table.
Adapters can use engine types, other adapters, the narrow interfaces, values and a few common helpers.
`plugin/Play/` cannot include the harness. Production never includes tests. The
[observer guards](design/testing.md#harness-observers) are checked separately.

Features expose inputs and read-only observations. Reserve delivery, publication, presentation and
teardown for the game loop. Only `Game` can create a [GameLoop key](../Code/sync/core/GameLoop.h).
Pass it first, as in `void OnNotice(GameLoop, const NotifyMessage&)`. The layout check accepts a feature's
named friend classes and their member functions only when the same feature defines the
class. It rejects friendship with `Game` and with test helpers. Forward declarations alone
grant no exception. The check recognizes ordinary declarations. It cannot see through a
macro or resolve type aliases.

Construct host-only writers on the host. A guest cannot ask a port for a shared edit. Deliver accepted results to
local presentation on the host as well. Only one serial update per game writes gameplay state. A synchronous
callback reads published values. A main-loop task performs work such as a save between frames. A queued operation
can still fail. See [execution and lifetime](design/rewrite.md#3-hooks-native-operations-and-copies).

## Find a native implementation

Start with the port for the operation you want to trace. The middle column shows where
the game can enter that feature. Follow the callback through [plugin wiring](../Code/plugin/Play/)
to see who receives it. [Runtime::Ports](../Code/plugin/Play/Runtime.cpp) connects the
gameplay interfaces to the objects on the right. For example, a passenger action enters
through Mounts and goes through [RideInput](../Code/plugin/Play/RideInput.cpp). The
[ride rules](../Code/sync/mounts/rules/) decide what happens next. Riding carries out
the approved engine work.

| Sync interface | Main entry points | Implementation |
|---|---|---|
| [PlayPort](../Code/sync/game/PlayPort.h) | [Frames](../Code/hooks/Intercepts/Frames.cpp) | [PlaySession](../Code/plugin/Play/PlaySession.h) |
| [SteamPort](../Code/sync/join/SteamPort.h) | [Steam callbacks](../Code/plugin/Play/Online.cpp) | [Steam](../Code/adapters/Steam/Steam.h) |
| [CharacterMenuPort](../Code/sync/join/CharacterMenuPort.h) | [Ui](../Code/hooks/Intercepts/Ui.cpp) | [CharacterMenu](../Code/plugin/Play/CharacterMenu.h) |
| [CreationPort](../Code/sync/join/CreationPort.h) | [Creation](../Code/hooks/Intercepts/Creation.cpp) | [Creation](../Code/adapters/Saves/Creation.h) |
| [SavePort](../Code/sync/join/SavePort.h) | [SaveRequests](../Code/hooks/Intercepts/SaveRequests.cpp), [Loading](../Code/hooks/Intercepts/Loading.cpp), [SaveList](../Code/hooks/Intercepts/SaveList.cpp) | [Storage](../Code/plugin/Play/Storage.h) |
| [CharacterPort](../Code/sync/join/CharacterPort.h), [ProgressPort](../Code/sync/join/ProgressPort.h) | [FormIds](../Code/hooks/Intercepts/FormIds.cpp), [DragonSouls](../Code/hooks/Intercepts/DragonSouls.cpp) | [PlayerState](../Code/plugin/Play/Character.h), [Travelers](../Code/plugin/Play/Travelers.h) |
| [InventoryPort](../Code/sync/inventory/InventoryPort.h) | [Pickup](../Code/hooks/Intercepts/Pickup.cpp), [Drops](../Code/hooks/Intercepts/Drops.cpp) | [PlacedItems](../Code/adapters/Inventory/PlacedItems.h) |
| [HolderPort](../Code/sync/holders/HolderPort.h) | [Holders](../Code/hooks/Intercepts/Holders.cpp) | [Containers](../Code/adapters/Holders/Containers.h) |
| [CopyPort](../Code/sync/copy/CopyPort.h), [MovementPort](../Code/sync/movement/MovementPort.h), [PlacementPort](../Code/sync/core/PlacementPort.h), [CellPort](../Code/sync/core/CellPort.h) | [Actors](../Code/hooks/Intercepts/Actors.cpp), [ActorBase](../Code/hooks/Intercepts/ActorBase.cpp) | [ActorCopies](../Code/adapters/Actors/ActorCopies.h) |
| [AnimationPort](../Code/sync/animation/AnimationPort.h) | [Graphs](../Code/hooks/Intercepts/Graphs.cpp) | [ActorAnimation](../Code/adapters/Animation/ActorAnimation.h) |
| [TrackingPort](../Code/sync/head_tracking/TrackingPort.h) | [HeadTracking](../Code/hooks/Intercepts/HeadTracking.cpp) | [Heads](../Code/adapters/HeadTracking/Heads.h) |
| [BodyPort](../Code/sync/physics/BodyPort.h) | [Physics](../Code/hooks/Intercepts/Physics.cpp), [FrameGuards](../Code/hooks/Intercepts/FrameGuards.cpp) | [Simulation](../Code/adapters/Physics/Simulation.h) |
| [MountPort](../Code/sync/mounts/MountPort.h) | [Mounts](../Code/hooks/Intercepts/Mounts.cpp) | [Riding](../Code/adapters/Mounts/Riding.h) |
| [KillMovePort](../Code/sync/kill_moves/KillMovePort.h) | [Pairs](../Code/hooks/Intercepts/Pairs.cpp) | [Pairs](../Code/adapters/Pairs/Pairs.h) |
| [CombatPort](../Code/sync/combat/CombatPort.h) | [Combat](../Code/hooks/Intercepts/Combat.cpp) | [Fighting](../Code/adapters/Combat/Fighting.h) |
| [DeathPort](../Code/sync/death/DeathPort.h) | [Death](../Code/hooks/Intercepts/Death.cpp) | [PlayerDeath](../Code/adapters/Death/PlayerDeath.h) |
| [MagicPort](../Code/sync/magic/MagicPort.h) | [Magic](../Code/hooks/Intercepts/Magic.cpp) | [Spells](../Code/adapters/Magic/Spells.h) |
| [CrimePort](../Code/sync/crime/CrimePort.h) | [Crime](../Code/hooks/Intercepts/Crime.cpp) | [Justice](../Code/adapters/Crime/Justice.h) |
| [StealthPort](../Code/sync/stealth/StealthPort.h) | [Stealth](../Code/hooks/Intercepts/Stealth.cpp) | [Senses](../Code/adapters/Stealth/Senses.h) |
| [DialoguePort](../Code/sync/dialogue/DialoguePort.h) | [Dialogue](../Code/hooks/Intercepts/Dialogue.cpp) | [Conversations](../Code/adapters/Dialogue/Conversations.h) |
| [FollowerPort](../Code/sync/followers/FollowerPort.h) | [Followers](../Code/hooks/Intercepts/Followers.cpp) | [Companions](../Code/adapters/Followers/Companions.h) |
| [QuestPort](../Code/sync/quests/QuestPort.h) | [Quests](../Code/hooks/Intercepts/Quests.cpp) | [Journal](../Code/adapters/Quests/Journal.h) |
| [ScenePort](../Code/sync/scenes/ScenePort.h) | [Screen](../Code/hooks/Intercepts/Screen.cpp) | [PlayerScreen](../Code/adapters/Scenes/PlayerScreen.h) |
| [ScriptPort](../Code/sync/scripts/ScriptPort.h), [RewardPort](../Code/sync/party/RewardPort.h) | [Scripts](../Code/hooks/Intercepts/Scripts.cpp), [Spatial](../Code/hooks/Intercepts/Spatial.cpp) | [Dispatch](../Code/adapters/Scripts/Dispatch.h) |
| [WorldPort](../Code/sync/world/WorldPort.h) | [Objects](../Code/hooks/Intercepts/Objects.cpp), [Variables](../Code/hooks/Intercepts/Variables.cpp), [WorldVisuals](../Code/hooks/Intercepts/WorldVisuals.cpp) | [WorldRefs](../Code/adapters/World/WorldRefs.h) |
| [TravelPort](../Code/sync/travel/TravelPort.h) | [Travel](../Code/hooks/Intercepts/Travel.cpp) | [PlayerTravel](../Code/adapters/Travel/PlayerTravel.h) |
| [MapPort](../Code/sync/maps/MapPort.h) | [Maps](../Code/hooks/Intercepts/Maps.cpp) | [Map](../Code/adapters/Maps/Map.h) |
| [TimePort](../Code/sync/time/TimePort.h) | [Time](../Code/hooks/Intercepts/Time.cpp), [LiveMenus](../Code/hooks/Intercepts/LiveMenus.cpp) | [Time](../Code/adapters/Time/Time.h) |
| [DeveloperPort](../Code/sync/tools/DeveloperPort.h) | [Developer](../Code/hooks/Intercepts/Developer.cpp), [Difficulty](../Code/hooks/Intercepts/Difficulty.cpp) | [Developer](../Code/adapters/Tools/Developer.h) |

[PlacedItems](../Code/adapters/Inventory/PlacedItems.h) also implements the grip, drop
and alias interfaces in the same header as InventoryPort. PlayerTravel also handles
travelling companions. Steam uses platform callbacks. Hosting and joining from the test
harness enter through [LocalPlay](../Code/harness/TestHarness/Play/LocalPlay.cpp).

## How the plugin starts a game

The [Windows plugin](../Code/plugin/xmake.lua) links all hook and adapter sources. Keep one intercept
per address and retire its old callbacks with it. The [sync build](../Code/sync/xmake.lua) picks up new
sources by folder. Put decisions in `sync/<feature>/rules/` to compile them in `SkyrimCoopRules`.
A rule an adapter needs is declared in the feature's `*Types.h` and defined in `rules/`; the adapter calls it.
The save codec has its own library. The other sync sources compile together. The
[Windows build check](design/lint.md#dead-code) catches a forgotten source and a rule compiled
outside its library. Put `*_tests.cpp` and `*_flows.cpp` under `Code/tests/`.

[Online play](../Code/plugin/Play/Online.cpp) drives Steam admission.
[SteamRoom](../Code/sync/join/SteamRoom.cpp) creates a [private lobby](re/systems/character-start.md#who-can-join-a-running-game).
The [join rule](../Code/sync/join/rules/JoinPanel.cpp) keeps the first invitation while Steam
opens a lobby. A second invite command reports that Steam is busy. While choosing a character,
accepting another invitation leaves the picker intact. A chat line asks the player to pick a
character or cancel the current join. A retryable backup refusal ends with the offer so it
cannot hide a later disconnect.

Once the host assigns a seat, a second invitation asks the guest to leave first. The seat
persists through the initial transfer and host reloads. A host with guests must end the session
first. When a solo host accepts, [PlaySession](../Code/sync/game/PlaySession.cpp) keeps the
destination until cleanup ends. A newer invitation accepted during cleanup replaces it.

Only the harness builds
[local admission](../Code/harness/TestHarness/Play/LocalPlay.cpp), which supplies loopback identities
and drives the same [NetworkGame](../Code/sync/game/NetworkGame.cpp) and
[PlaySession](../Code/sync/game/PlaySession.cpp) path. Both use the production character and
world transfer decisions. A local join cannot establish Steam invite or relay behavior.

Use [offline games](design/testing.md#in-process-game-flows) to exercise the production decisions with
fake observations, including reentry, refusal and late results. Preserve the situations and assertions
from `dc4d621a2` when porting cases. See the [implementation plan](design/rewrite.md#11-build-order-for-the-full-rewrite)
and [native evidence and outstanding checks](design/testing.md#native-slice-checks).
