# One hold (2026-12-09)

Built on `agent/keep-corpse`. It follows `ownership.md` and reopens none of its decisions: a body's own protocol
(touch and number) stays, and hands still change only where a guest's game must answer at once (decision 10).

## One word

A game doing something to an actor it does not own **holds** it. There was one mechanism under three names (a claim
on the host and the wire, a lease in the feature's hand, a hold in the glossary); it is `Hold` everywhere now
(`Hold`, `HoldService`, `HostHolds`, `ActionHolds`, `HoldRequest`, `NotifyHold`). A body's exclusive grab, which used
the word, is `Grabbed` / `GrabSeq`.

## What a hold is

A lock, and nothing else: the host's word that nobody else holds the actors an action named. The guard knows nothing
of what is done under it. What a hold is used for belongs to whoever uses it, and whoever needs it longest keeps a
guard; the hold ends when its last guard is dropped.

```
Hold hold = holds.Ask(kind, my actor, tick, {members});     // begun at once, the host answers
hold.GetState()      pending (what began plays on), held, refused (undo what began), ended
hold.Share()         another guard over the same hold, for what needs it longer
dropping the last guard asks the host to end it
```

A feature keeps its hold and never cleans up: no word to send, no body to wait for. It asks once for what it keeps:
`Ask` always asks, and a second ask for held actors is refused (`kHeld`). The code is `Code/sync/copy/Holds/`.

## Four small parts

```
HoldService        the lock: Ask (HoldRequest), the host's answer (NotifyHold: held, or refused with a reason), its
                   end (NotifyHoldEnd), the last guard dropped -> HoldEndRequest.
                   A member asked with Take (a horse) changes games with its hold (Move), the same code on every
                   game, the host's included:
                     hold granted -> the holder's game simulates it
                     hold ended   -> the host's game does again
                     mine now: take it; was mine: give it up; a copy: follow its new owner's clock
                   The holder's game cannot take it: the hold is released.
                   Every game keeps who holds what, as the host answered (ActionHolds: the replays read it).

HostRouter         FromHolder: an actor's event its holder alone may say, passed on to its owner's game. The hold
                   knows none of them; one more is one Relay line in its feature (a kill: ActorKillRequest).

KillMoveService    a kill move's hold (both actors locked, each on its own game):
                     held:  the victim's copy may die by its own clip here (CopyDiesByItsClip)
                     it died here: ActorKillRequest (its death on every game),
                                   bodies.TakeRagdoll(victim, tick, hold.Share())
                     the attacker left its kill move: the hold is dropped
                   and the victim's own game: it dies by that word (NotifyActorKill; ReplayState::WordKills)

GuestBodies        TakeRagdoll(actor, tick, hold): the ragdoll is this game's physics'; the guard is kept until it
                   rests, then dropped. The host's game takes none (the guard is dropped at once).
```

## Who does what (a kill move)

```
holder's game                        host                          victim's own game
-------------                        ----                          -----------------
Ask: the pair starts at once    ---> HostHolds: grant or refuse
held <------------------------------ NotifyHold -----------------> knows the holder (ActionHolds)
the clip's blow: the copy dies
ActorKillRequest ------------------> from its holder only -------> dies by the word (WordKills)
TakeRagdoll(a share of the hold) --> plays the holder's frames --> plays them too
the kill move drops its guard
the ragdoll rests: physics drops
the last guard
HoldEndRequest --------------------> the whole hold over --------> NotifyHoldEnd (its id): every member back
```

- **One answer** (2026-12-09): `NotifyHold` with a reason is a refusal; `NotifyHoldRefused` is gone.
- **A hold ends as one** (`HoldEndRequest` / `NotifyHoldEnd`, both its id alone): every member back at once; each
  game knows them from the grant (`HoldService`'s taken members by hold id). The host ends a hold the same way when it
  must (its holder left, a member gone, a rider removed: `HostHolds::Release`).
- **No repeat** (2026-12-09): the hold knows nothing of an action tried again. A get-on the engine retries is the
  ride's own message (`MountRequest`, `mounts.md`); a second swing of a running kill move is skipped by
  `KillMoveService`. Gone: `HoldService`'s resend, `HostHolds`' "the same hold again", the rules' owner-change flag.
- **The host's rules** (`HostHolds`): one map of live holds, searched by member; `WhyNot` says why an ask is refused;
  a kind's own part is its feature's (`SetRule`: a ride's in `HostRides`, a kill move's in `HostCombat`).
- **No hand-back** (2026-12-09): the host's game takes a taken member the moment the hold ends, where its copy
  stands. A ride tells where its rider left the horse in its own message (`DismountRequest`), and the host's game
  puts it there and ends its leftover exit pair (`mounts.md`). Gone with it: the holder's wait for a graph update,
  the host's wait for its copy's replay, the state "on its way back", `HostTakeBacks`.
- **No pass-on** (2026-12-09): a hold never changes holder. A horse's first rider holds it; a passenger has no hold,
  and gets off with its driver.
- **The victim's own game** (`ReplayState::WordKills`): in its kill move, the word ends it; its half not played yet
  (crossed kill moves), the word waits and its own clip kills it; the hold over with it alive, the word kills it. So a
  copy dead on the holder's game never has a living owner, and nothing is revived.

## Open

- The holder's rest of a taken ragdoll was not heard as a rest by the host (2026-12-09, one run: the host called the
  authority silent after 2 s and took the body back, already at its rest place). In `GuestBodies` / `HostBodies`.
- The host as holder takes no ragdoll (it keeps no other game's bodies): its kill move on a guest's player gets the
  death half only.
- A victim stays held until its ragdoll rests, about 2 s longer than before. It is dead, so nothing else wants it.
- A held copy's death is read each frame (`IsActorDead`), not from the death event.
