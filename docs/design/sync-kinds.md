# Sync kinds

A feature declares what it syncs; shared code runs the protocol; a feature's own code is what it does in Skyrim plus
pure rules.

Only **kill moves** follow this shape so far. Rides and the remaining hold code are next; the other features still run
their own protocols until moved one at a time.

## Choosing a kind

```
What exists?                     existence   (spawning, who simulates what)
What is it like right now?       property    (a value that changes now and then)
                                 stream      (continuous motion)
What just happened?              event       (a fact, passed on)
                                 request     (a question for the host)
One player at a time with it?    a request plus a property: Busy
```

- **Existence** creates, removes and assigns actors and objects.
- **Property** replicates the latest value to every game and resends it to joiners.
- **Stream** buffers time-stamped samples and plays them at a copy's playback clock.
- **Event** passes a one-shot fact on to the games that need it.
- **Request** asks the host to judge an action against its rules.
- **Busy** combines a request and a property for exclusive interactions ("one player at a time with an actor"): "may I?"
  is a request (`BusyRequest`); "yes" is a property set on both actors that every game sees (`NotifyBusy`); "no" goes
  only to the asker (`NotifyBusyRefused`).

## Folders

Shared protocol pieces live by kind under `Code/sync/`:

- `properties/` — shared replicated properties (`BusyService`).
- `requests/` — shared host-side request protocols (`HostBusy`).
- `events/`, `streams/`, `existence/` — named for later and not created until a shared piece needs them.

A feature's own handlers and pure rules stay in its feature folder (or `Code/sync/copy/` when they decide about a copy).

## Worked example: kill moves

Kill moves use `Busy` (`Payloads::Busy::kKillMove`) with no guard object, no pending list and no per-move state:

1. **Protocol (shared):**
   - `requests/HostBusy` judges `BusyRequest`, checks ownership, busy/hold collisions and the kind's rule, sets both
     actors busy for every game (`NotifyBusy{Set=true}`), refuses the asker alone (`NotifyBusyRefused`), clears on
     `BusyEndRequest`, actor removal or player leave (`NotifyBusy{Set=false}`), and resends live entries to joiners.
   - `properties/BusyService` holds the per-actor, per-kind table on every game and emits `BusyChangedEvent`.
2. **Pure rules (feature):** `combat/KillMoveRules.h` judges whether both participants may pair (players always; NPCs
   via `CanPair`), registered on `HostBusy` by `HostCombat`.
3. **Skyrim handlers (copy):** `copy/KillMoves.cpp` is five stateless handlers:
   - `OnAction`: send `BusyRequest` when this game's actor starts a kill move pair on a copy.
   - `OnRefused`: yield the pair, and if `kCannotPair` on a living victim, try `ActorPerformPlainly` once.
   - `OnBusy`: set or clear `AllowKillMoveDeath` on the victim's copy.
   - `OnBlow`: on `CopyKilledByClipEvent`, send `ActorKillRequest` (host checks `HostBusy::PartnerOf`) and take the
     ragdoll (`HostBodies::MayClaim` checks `HostBusy::PartnerOf`).
   - `OnLeft`: send `BusyEndRequest`.
4. **Watching games:** `AnimationSystem::Update` plays a kill move pair when `Busy(kKillMove)` matches the action's
   tick; otherwise it skips and remembers that one action on the copy, playing it if `Busy` arrives for that tick.

## Not yet in this shape

- **Rides** still use `HoldService` / `HostHolds` (`Code/sync/copy/Holds/`, `docs/design/hold-parts.md`) because a
  ridden horse changes owner to its rider's game. While both exist, `HostBusy` also refuses an actor that is in a hold.
- All other features remain in their existing service/host shapes until migrated.
