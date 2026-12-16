# Sync kinds

A feature declares what it syncs; shared code runs the protocol; a feature's own code is what it does in Skyrim plus
pure rules.

**Kill moves** and **rides** follow this shape so far; the old hold code (`HoldService`, `HostHolds`) is gone. The
other features still run their own protocols until moved one at a time.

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
  is a request (`LockRequest`); "yes" is a property set on both actors that every game sees (`NotifyLock`); "no" goes
  only to the asker (`NotifyLockRefused`).

## Folders

Shared protocol pieces live by kind under `Code/sync/`:

- `properties/` — shared replicated properties (`LockService`).
- `requests/` — shared host-side request protocols (`HostLocks`).
- `events/`, `streams/`, `existence/` — named for later and not created until a shared piece needs them.

A feature's own handlers and pure rules stay in its feature folder (or `Code/sync/copy/` when they decide about a copy).

## Worked examples: kill moves and rides

Both use `Busy` (`Payloads::Lock::kKillMove`, `Payloads::Lock::kRide`) with no guard object, no pending list and no
per-kind state in Busy. An actor is busy in at most one kind at a time (a ridden horse cannot be a kill-move victim).
Features do not clean up: the host clears Busy on `LockEndRequest`, actor removal, or player leave.

1. **Protocol (shared):**
   - `requests/HostLocks` judges `LockRequest`, checks ownership, busy collisions across kinds and the kind's `Judge`
     rule, sets both actors busy for every game (`NotifyLock{Set=true}`, carrying `Action` for kill moves), refuses the
     asker alone (`NotifyLockRefused`), clears on `LockEndRequest`, actor removal or player leave
     (`NotifyLock{Set=false}`), runs optional `OnSet`/`OnClear` hooks, and resends live entries to joiners.
   - `properties/LockService` holds the per-actor, per-kind table on every game and emits `LockChangedEvent` (including
     when entries drop on remove or disconnect).
2. **Kill moves (`kKillMove`):**
   - **Pure rules:** `combat/KillMoveRules.h` judges whether both participants may pair (players always; NPCs via
     `CanPair`), registered on `HostLocks` by `HostCombat`.
   - **Skyrim handlers (`copy/KillMoves.cpp`):**
     - `OnAction`: send `LockRequest` (with the `ActionEvent`) for every kill move this game's own actor starts,
       whoever owns the victim.
     - `OnRefused`: yield the pair on both actors, and if `kCannotPair` on a living victim, try `ActorPerformPlainly`
       once.
     - `OnLock`: set or clear `AllowKillMoveDeath` on a copy victim.
     - `OnBlow`: on `CopyKilledByClipEvent`, send `ActorKillRequest` (host checks `HostLocks::PartnerOf`) and take the
       ragdoll (`HostBodies::MayClaim` checks `HostLocks::PartnerOf`).
     - `OnLeft`: send `LockEndRequest`.
   - **Watching games:** `CopyAnimation::Update` starts a local-partner kill move directly from `Busy(kKillMove)` at
     its tick on the copy's playback clock (`ActionEvent` in the queue applies state flags only). `ActorStateService`
     reads `Busy(kKillMove)` as the sole source for a watching copy's `InKillMove` flag and killer.
3. **Rides (`kRide`):**
   - **Host (`mounts/HostRides`):** registers `Judge`, `OnSet` (hands the horse to the rider's game via `SetOwner` and
     sends `NotifyMount`), and `OnClear` (returns the horse to the host via `SetOwner` and ends the ride).
   - **Every game (`mounts/MountService`):** sends `LockRequest{kRide}` on mount and `LockEndRequest{kRide}` on
     dismount; on `LockChangedEvent{kRide}`, `MoveMount` takes or gives up ownership of the horse. Standing decisions:
     no hand-back (the host takes the horse back the moment Busy clears, placing it at `DismountRequest::Whereabouts`)
     and no pass-on (passengers get off when the driver dismounts or leaves).

## Not yet in this shape

- All other features remain in their existing service/host shapes until migrated.
