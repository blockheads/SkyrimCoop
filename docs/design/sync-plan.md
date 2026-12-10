# The sync standard: plan and tracker

Started 2026-12-10. The standard itself is `sync-kinds.md`; the measurements behind it are `sync-audit.md`
(2026-12-08). This file tracks the work. Update the status lines as pieces land; keep the rest short.

## The goal

```
a feature declares what it syncs  ->  shared code runs the protocol  ->  the feature's own code is
                                                                         what it does in Skyrim + pure rules
```

Judged per step by one question: **did it delete more than it added?** A step that grows the code stops and says why.

## The kinds, and who is on them

```
kind        the question it answers             shared code                         on it today
existence   what exists, who simulates it       (none yet)                          -
property    a value that changes now and then   core/CopyRecords, hooks/Copy rows   the copy rows; BusyService
stream      continuous motion                   (three separate: movement,          -
                                                 graph stream, physics)
event       a fact, passed on                   HostRouter::Relay                   the relayed messages
request     a question for the host             HostRouter::On, requests/HostBusy   Busy (kill moves)
one at a time = a request + a property: Busy
```

What a declared feature looks like (the seeds that exist: a copy row, a relay):

```cpp
// a property: one line, the core sends, compares and resends (hooks/Copy/Perks.cpp)
const CopyRow s_perks = Follows<RecordKind::kPerks>(Players, EveryFrame, &ReadPerks, &ApplyPerks);
// an event: one line, no handler (magic/HostMagic.cpp)
aRouter.Relay<RemoveSpellRequest, NotifyRemoveSpell>(FromAnyone);
// one at a time: the kind's rule only (combat/HostCombat.cpp)
aBusy.Judge(Payloads::Busy::kKillMove, /* KillMoveRules::Judge on the two actors */);
```

Where each feature folder sits today (`sync-audit.md`, section 5):

- **Requests already in one shape:** `crime`, `time`, `combat`, `followers`, `travel`, `world`.
- **Properties, hand-written (owner's and copy's halves in one service):** `actorstate`, `magic`, `mounts`, `items`,
  `characters`.
- **Their own shape:** `animation` and `physics` (streams), `scripts` (a call router), `join` (the session).

## Tracker

Status: `done`, `running`, `next`, `later`, `dropped`. One line of evidence each.

### 1. One at a time (Busy)

- `done` 2026-12-09: kill moves on Busy; `KillMoveService` is five stateless handlers. Production +614 / -341.
- `running`: every kill move asks; Busy starts the pair; Busy is the one source of "in a kill move".
- `running`: rides onto Busy, then `Code/sync/copy/Holds/` (about 500 lines) deleted. Stop rule: rides stay on holds
  if they need a guard object or per-kind state.
- `later`: other one-at-a-time candidates (shared dialogue's speaker, a container, a crafting station): only when one
  shows a real conflict.

### 2. Animation (one mechanism: the stream)

- `done` 2026-12-10: action replay deleted; a copy is animated by its owner's stream alone. Production +184 / -529,
  tests +59 / -584. Measured first: replay played 57 locomotion actions in eleven scenarios, no death or knock-down.
- `running`: `AnimationSystem::Update` split into named steps.
- `later`: `GraphStreams` handles and the copy stream's state as one enum (audit work item 2).
- `later`, only if seen in play: a fresh copy waits a median 0.5 s for its first sync point; the fix is the point
  sent with the spawn.
- `dropped` for now: die / knock down / stand up as their own messages (they need timed delivery, which the action
  queue already is).

### 3. Properties (the bulk of the code)

- `next`, **the real test of the standard:** convert one ordinary hand-written property to a declared one and count
  the lines. Candidates in the audit's order: `actorstate`, effect visuals (`magic`), `items`, looks (`characters`).
  Pick one that does not touch animation, mounts or kill moves.
- `later`: `CopyRecords` grows what the hand-written ones each do themselves (the trigger, the compare, the retry),
  then the rest move one feature a PR (audit work item 3). Changes messages: not beside another wire change.

### 4. Requests and arriving messages

- `later`: an arriving message is resolved once and its handler takes the actor, not an id (audit rule B, work
  item 4): about 100 hand-written handlers.
- `later`: request features with real states as written state machines: `dialogue`, waiting, `crime`.

### 5. Events

- `later`: every host rule that only passes a message on becomes a `Relay` line; count what is left hand-written.

### 6. Streams and existence

- `later`: streams stay three features; share only the buffer and playback tick if a fourth appears (audit, open
  question 3).
- `later`: existence (the spawn pipeline, the hand-over) gets its own design; nothing shared yet.

### 7. Around the kinds (audit work items 1, 5, 6, 7)

- `later`: wiring by constructor arguments and a written frame order; `HostGame` as interfaces; typed ids; the
  remaining long functions (spawn, join, movement's loop, physics' two).

## Open decisions

1. Which feature is the first declared property (3, `next`).
2. Whether the audit's wiring pass goes before the property conversions (the audit says first; the conversion as a
   proof says one feature first).
3. Whether a busy actor of one kind blocks another kind (a ridden horse as a kill move victim).
4. Folders: `properties/` and `requests/` exist; `events/`, `streams/`, `existence/` only when a shared piece needs
   them.

## Known faults seen on the way (not this plan's; each needs a `docs/bugs.md` entry)

- `knockdown-front-and-back` fails about 3 runs in 8 (skeleton about 7 units off its owner), before and after the
  replay cleanup.
- `party-shares-a-horse`: the passenger's boarding jump (about 55 units), about 1 run in 5.
- A guest can crash in 42774 when the party reloads the host's save after a failed scenario.
- `World::Get()` read off the game's thread at `Code/hooks/ActorHooks/Item.cpp:218` when a copy's kill runs on a job
  thread.
