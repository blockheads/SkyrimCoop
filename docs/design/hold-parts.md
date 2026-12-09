# One hold, by parts (proposal, 2026-12-09)

Status: proposed, nothing built. It follows `ownership.md` and reopens none of its decisions: the two protocols
(a lease's message, a body's numbers) stay as they are (decision 9), and hands still change only where a guest's
game must answer at once (decision 10).

## The problem

A kill move's holder needs three things of its victim, and each has its own machinery and its own cleanup:

```
what the holder needs      who gives it today                      who cleans up today
-------------------------  --------------------------------------  ---------------------------------
nobody else pairs with it  Lease (ClaimService, HostClaims)        the lease, when let go
its death, at the blow     nothing: "the owner's game decides",    KillMoves.cpp: flag the copy, send
                           held by the copy's deferred kill        the kill word, revive if it lived
its fall                   BodyAuthority (GuestBodies, HostBodies) KillMoves.cpp: take the ragdoll,
                                                                   wait for it to settle
```

`KillMoves.cpp` joins the three by hand. Each fault of 2026-12-09 was at one of those joins:

- the victim froze 0.36 s at the blow (its death waited for its owner's);
- its ragdoll rewound (its bodies followed its owner's, which fell up to 0.9 s later);
- crossed kill moves: the loser died before its half played (the kill word outran the pair).

## The idea

A hold names the **parts** of an actor it needs. The hold gives them, and gives them back. A feature keeps the
`Lease` and does nothing else.

```
part     while held, on the holder's game             given back
-------  -------------------------------------------  ------------------------------------------
kLock    nobody else may claim it                     the lease is let go
kActor   the whole actor is this game's (a horse)     the lease is let go (as today's Take)
kDeath   its kill here is its death, on every game    with the lease, or at its death
kBody    its ragdoll is this game's physics'          when it rests: the hold waits, not the feature
```

```
guest's game                       host                          every other game
------------                       ----                          ----------------
Borrow(victim: lock+death+body)
  pair starts at once        --->  HostClaims: grant or refuse
  held  <---------------------------  NotifyClaim  ------------>  knows the holder
  [hold] copy's kill hold lifted
  clip's blow: copy dies here
  [hold] tells the host      --->  the victim's game kills it --> dies with its owner
  [hold] takes its ragdoll   --->  plays the holder's frames  --> plays them too
feature lets the lease go
  [hold] waits for the rest  --->  the rest is the host's again
  [hold] gives the lock back --->  claim ended
```

Lines marked `[hold]` are `ClaimService` and `GuestBodies`, not the feature.

## What a feature writes

```cpp
// KillMoveService::OnAction
auto lease = claims.Borrow(Payloads::Claim::kKillMove, *cAttacker, acAction.Tick,
                           {{*cAttackerId, Lease::kLock},
                            {*cVictimId, Lease::kLock | Lease::kDeath | Lease::kBody}});

// KillMoveService::Run
case kRefused: EndPair(aMove); /* or a plain swing */ return true;
case kHeld:    return AttackerLeftItsKillMove(aMove);   // letting the lease go is all
```

A ride stays `{mount, kActor}`. A corpse a player drags keeps its body claim as today (a touch needs no message).

Out of `KillMoves.cpp`: `DiesByItsClip`, `Told`, the `ClaimedKillRequest` send, `OnClaimedKill`, the ragdoll take.
Never back in: `DeathSettled`, the revival timer.

## The pieces

### 1. `Lease::Target` names parts

```cpp
struct Target { uint32_t SessionId{}; uint8_t Parts{}; };   // Take becomes kActor
```

`Payloads::ClaimMember` carries the same byte in place of `Take`. `HostClaims` keeps one rule per claim kind; a
kind lists the parts it may ask for (a kill move never `kActor`).

### 2. `kDeath`: the hold lifts the copy's kill hold

```
ClaimService::OnLeaseHeld   member has kDeath and is a copy here -> bridge.CopyDiesHere(copy, true)
ClaimService (each update)  that copy is dead here               -> ClaimedKillRequest, once
ClaimService::Ended         -> bridge.CopyDiesHere(copy, false)
victim's game               NotifyClaimedKill -> see "The victim's own half" below
```

The engine side is what is built on this branch (`ReplayState::ClipKills`, `UpdateCopyAI`, `DeathCalls::KillByClip`,
`HostClaims::OnClaimedKill`); it moves from `KillMoveService` to `ClaimService`, unchanged.

### 3. `kBody`: the hold takes the ragdoll and waits for its rest

```
ClaimService (that copy is dead here)  -> BodyService::TakeRagdoll(member) -> a fall
Lease let go by its feature            -> record.Returning; the members go back once every fall settled
fall settled                           = at rest, another game's, or never simulated here (2 s)
HostBodies::MayClaim                   accepts the claim's holder (built)
```

The host as holder (its player kill-moves a guest's player) needs the same call on its side: `HostBodies` already
takes "a corpse the host's player took"; it gets `TakeRagdoll` beside it, so `BodyService::TakeRagdoll` has one
meaning on every game.

### 4. The victim's own half (the crossed kill move)

The victim's game plays its half of the pair and its own clip kills it; the holder's word is for when it cannot.

```
NotifyClaimedKill on the victim's game
  in the kill move, or dead           -> end it now by its recorded killer (38614)
  its half still due (ActionClaims)   -> wait: the pair plays, its clip kills it
  its half skipped or refused         -> kill it now by the word's killer
```

One rule (`ReplayState`), one unit test, and the November flow ("the loser lives to play it") stays as written.
This is the one decision in this proposal that is a judgement: the alternative is "the word always kills at once",
which is simpler and gives a player a plain death when two kill moves cross.

## What it does not do

- It does not merge the two protocols or add typestate to `Lease`. `GetState()` stays; the parts are the change.
- It does not fix the rest that never confirmed (2026-12-09: the guest's rest of a taken ragdoll never reached the
  host as a rest; the host called it silent after 2 s). That is in `GuestBodies`/`HostBodies` whatever holds the
  ragdoll, and comes first (step 0).
- It does not change who owns an NPC. The victim is the host's throughout.

## Steps

Each is one PR to `feature/ownership` with its fast tests; each but step 2 removes more than it adds.

0. **The taken ragdoll's rest.** Find why a guest's rest of a ragdoll it took is not heard as a rest. A `GameTests`
   flow first (the fake confirms it today, so the fake is missing an engine fact). Duo: `kill-move-drops-at-blow`.
1. **Parts on the target.** `Take` becomes `Parts`; no behaviour change. `HostAuthorityTests` for a kind's parts.
2. **`kDeath` and `kBody` in `ClaimService`.** Moved from `KillMoveService`; the flows in `pair_claim_flows.cpp`
   stay as they are and must pass untouched. A `HostAuthorityTests` case for `ClaimedKillRequest`.
3. **The victim's own half** (piece 4), with its unit test and the crossed flow.
4. **The host as holder** (`HostBodies::TakeRagdoll`), with a flow for a host kill move on a guest's player.
5. **Duo:** `kill-move-drops-at-blow` (its expectation: the host's victim dies by the holder's word),
   `kill-moves-by-weapon`, `kill-moves-cross`, `kill-move-kills-guest`, one ride.

## Not verified

- That `HostBodies` can take a guest player's ragdoll the way it takes a corpse the host's player drags (step 4).
- The cost of holding the lock until the body rests (about 2 s more per kill move): no second kill move or ride on
  that victim meanwhile. It is dead, so none is expected.
