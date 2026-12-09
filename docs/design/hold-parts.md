# One hold (2026-12-09)

Built on `agent/keep-corpse`. It follows `ownership.md` and reopens none of its decisions: a body's own protocol
(touch and number) stays, and hands still change only where a guest's game must answer at once (decision 10).

## One word

A game doing something to an actor it does not own **holds** it. There was one mechanism under three names (a claim
on the host and the wire, a lease in the feature's hand, a hold in the glossary); it is `Hold` everywhere now
(`Hold`, `HoldService`, `HostHolds`, `ActionHolds`, `HoldRequest`, `NotifyHold`). A body's exclusive grab, which used
the word, is `Grabbed` / `GrabSeq`.

## What a hold is

```
Hold hold = holds.Borrow(kind, my actor, tick, {members});     // begun at once, the host answers

while held, for each member that is a copy on this game:
    nobody else holds it
    a kill of it here is its death on every game
    if it dies here, its ragdoll is this game's physics' until it rests
a member asked with Take: its AI and movement are this game's too (a horse)

letting the Hold go gives everything back, once a ragdoll it took rests
```

A feature asks for a hold and keeps it. It never cleans up: no flag to clear, no word to send, no body to wait for.

```cpp
// KillMoveService, whole
OnAction:  hold = holds.Borrow(kKillMove, attacker, tick, {{attacker}, {victim}});
Run:       kPending -> the pair plays on
           kRefused -> end the pair (a victim that cannot pair: a plain swing)
           kHeld    -> done once the attacker left its kill move
```

## Who does what

```
holder's game                        host                          victim's own game
-------------                        ----                          -----------------
Borrow: the pair starts at once ---> HostHolds: grant or refuse
held <------------------------------ NotifyHold -----------------> knows the holder (ActionHolds)
[hold] its copy may die by its
       clip (CopyDiesByItsClip)
the clip's blow: the copy dies
[hold] HoldKillRequest ------------> from its holder only -------> dies by the word (WordKills)
[hold] BodyService::TakeRagdoll ---> plays the holder's frames --> plays them too
the feature lets the Hold go
[hold] waits: RagdollSettled
[hold] HoldEndRequest ------------> the whole hold over ------> NotifyHoldEnd: every member back
```

`[hold]` is `HoldService` (`OnOurs`, `RunDeaths`, `LetGo`, `TryEnd`), not the feature.

- **A hold ends as one** (`HoldEndRequest` / `NotifyHoldEnd`, 2026-12-09): every member back at once, with where
  its holder left the ones it simulated (`Left`: a horse, after its next graph update). Before, each member went back
  by its own message, and every game kept each actor's hold and pending give-back beside the hold itself. The host
  ends a hold the same way when it must (its holder left, a member gone, a rider removed).
- **A hold's state** is its record: its members (taken here, killed here), its state for its feature (pending, held,
  refused, ended) and who has it (its feature, nobody yet, let go, ending). `HoldService::End` is the one way out.

- **The victim's own game** (`ReplayState::WordKills`): in its kill move, the word ends it; its half not played yet
  (crossed kill moves), the word waits and its own clip kills it; the hold over with it alive, the word kills it. So a
  copy dead on the holder's game never has a living owner, and nothing is revived.
- **The fall** (`BodyService::TakeRagdoll`, `RagdollSettled`): a question, not an object. Settled is at rest, another
  game's, or never simulated here (2 s).

## Open

- The holder's rest of a taken ragdoll was not heard as a rest by the host (2026-12-09, one run: the host called the
  authority silent after 2 s and took the body back, already at its rest place). In `GuestBodies` / `HostBodies`.
- The host as holder takes no ragdoll (it keeps no other game's bodies): its kill move on a guest's player gets the
  death half only.
- A victim stays held until its ragdoll rests, about 2 s longer than before. It is dead, so nothing else wants it.
