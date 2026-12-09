# Ownership survey: what else is a hold

The question (2026-12-07): "shouldn't everything be on the lease basically?" A kill move and a ride are holds
([`ownership.md`](ownership.md), glossary "hold"): this game's actor acts on something another game simulates, starts at
once, the host grants or refuses, and it is given back after. This survey read every feature folder in `Code/sync`, the
messages (`Code/encoding/Messages/*Messages.h`, `Opcodes.h`) and the engine hooks where an action is taken or locked,
looking for the same thing done by hand. Read on `feature/ownership` at `a3c99085b`. No code changed.

**Not a to-do list** (decided 2026-12-08, `ownership.md` decision 10): ownership changes hands only when a guest's game
must answer at once, so follower trade, the passenger seat and furniture stay requests the host decides, the
follower, horse and chair the host's throughout; the candidates below are not planned. A pair other than a kill move
is the one case that fits the rule, and only once one is seen to go wrong in play.

**The short answer: no.** Two things are holds done by hand (follower trade, the passenger seat), two have no
arbitration and could be holds (furniture, pairs other than kill moves), and the rest are one-shot asks, shared party
sessions, or permanent ownership.

## Rows by class

| Class | Count | Rows |
|---|---|---|
| LEASE (on it) | 2 | kill moves, rides |
| LEASE (by hand today) | 2 | follower trade, passenger seat |
| LEASE-REF | 1 | furniture: chairs, beds, workbenches (none today) |
| BODY | 2 | carried and pushed objects, dragged corpses |
| REQUEST | 8 | pickups, chests and corpses, pickpocketing, doors and activators, locks, summons, conversation, wait |
| PERMANENT | 3 | held copies, a guest's own NPCs, the streams (movement, AI, graphs) |
| NONE-TODAY | 2 | furniture (counted under LEASE-REF too), pairs other than kill moves |

## The three best next candidates

1. **Follower trade.** The cleanest hold done by hand: an exclusive "who is using this NPC" map on the host
   (`HostFollowers::m_trading`, `HostFollowers.h:28`), a busy refusal (`HostFollowers.cpp:96-102`), a give-back message
   (`FollowerTradeClosedRequest`, `FollowerMessages.h:26`), and three ways to drop it (dead, gone, player left:
   `HostFollowers.cpp:40-44`). The follower is a locked member (Take false): its owner stays the host, which `Lease`
   already does. The one gap is who starts it. The ask comes from the host's own engine (the follower's "trade" topic
   in the party conversation, `TakeFollowerOrders`, `HostFollowers.cpp:26-30`), not from a guest's `ClaimRequest`. So
   `HostClaims` needs a public start for a rule (today `Grant` is private, `HostClaims.h:59`); the guest already has
   `ClaimService::Adopt` for a grant it did not ask for (`ClaimService.h:135`). One flow, no take, low risk. One
   behaviour change: a follower in a trade is in a claim, so a kill move on it is refused (`kHeld`) meanwhile.
2. **Passenger seat.** Four messages of its own (`BoardRequest`, `UnboardRequest`, `NotifyBoard`, `NotifyMountRefused`;
   `Opcodes.h:73-74,162-163`), a seat list on the host (`RideSeats::Passengers`, `HostRides.h:25`), an asked state on
   the guest (`m_boardingMount`, `MountService.h:99`), and its own refusal path (`MountService.cpp:275-287`). It is a
   lock on the horse, but the horse is already in its driver's claim, and `HostClaims` allows one claim per actor
   (`HostClaims.cpp:64`). `Lease` would need a shared lock (several claims locking one actor, one of them taking it) or
   a queue of waiting holders that `PassOn` serves (`HostRides::HandOver` is that queue by hand, `HostRides.cpp:108-128`).
   Most deleted, but a change to `HostClaims`' core rule and the handover flows: medium risk.
3. **Pairs other than kill moves.** Not a deletion: a gap closed with no change to `Lease`. `KillMoveService` borrows
   only for target events starting `pa_kill` (`ReplayState::EntersKillMove`, `ReplayState.h:51-54`;
   `KillMoveService.cpp:31`). Any other pair this game's player starts on a copy plays the copy's half here
   (`ActionRules.h:33`), which is never sent (`ActionRules.h:9`), while the copy's owner keeps simulating the actor. A
   new claim kind with a rule, and `KillMoveService`'s `Move`/`Run` widened to it, would fit as `Lease` is. Not read:
   which vanilla pairs reach a copy, and what a player sees when one does.

After these, furniture (row 5) is the one real LEASE-REF case: it needs `Lease::Target` to name a reference.

## Where the answer is "no", and why

- **The conversation** (`HostDialogue`). It looks like a hold: one conversation at a time, "Someone else is in a
  conversation already" (`HostDialogue.cpp:95-99`, `:110-118`). But it is shared (every player who talks to the NPC
  joins it, `:100-104`), the NPC never changes owner (the host's engine runs it, `HostConversation.h:15-20`), and
  nothing starts before the answer (the guest's start returns false and waits, `GuestDialogue.cpp:28-43`). It is a
  party session, not one player's hold.
- **Waiting and sleeping** (`HostWait`). One wait for the party, which any player can cancel (`TimeMessages.h:98-100`,
  `HostWait.h:15-39`). Not anyone's hold.
- **Pickups, chests, corpses, pickpocketing, doors, locks.** One-shot asks. The guest's engine does not act first, or
  acts on something the host's row then corrects; the host applies them in arrival order and nothing is handed back.
  Two at once: the first wins (pickups) or both apply (transfers, doors). See rows 7-11.
- **Summons and reanimation.** The host's game makes the summon and keeps it (`HostMagic.cpp:28-34`); a claim refuses to
  take a player's summon (`ClaimService.cpp:299-302`, `HostClaims.cpp:106-110`). Permanent.
- **Held copies and a guest's own NPCs** (`HeldCopyComponent.h`, `ActorExtension::ClaimedIn`, `ActorExtension.h:55-58`).
  Named "held" and "claimed" but they are lifecycle: who owns a reference from its spawn, not an action.
- **The claim's own state**: `ActionClaims` (`ActionClaims.h:10-21`), `HostTakeBacks` (`HostTakeBacks.h:16-18`),
  `ActorExtension::KillHeld` (`ActorExtension.h:33`), held blows (`ActorValueService.h:79`). Parts of the lease
  already, not more holds.
- **Held crimes** (`CrimeService.h:34-41`). A guest's crime waits for witnesses to see its copy. Nothing is held.
- **Follow orders** (`HostFollowers.cpp:61-62`, `:79-87`). The host picks each follower's leader every update; nothing
  is exclusive.
- **Bodies.** A hold, but on purpose a different protocol (decision 9 in `ownership.md`): a body cannot wait a round
  trip. It already gates activation of a held object (`ReferenceHooks/World.cpp:103-106`).
- **Movement, AI, graphs, actor values.** Who owns an actor from its spawn. Only `HostClaims` ever changes an owner
  (`HostCharacters::SetOwner` callers: `HostClaims.cpp:95`, `:216`), so no feature hands actors over by hand.

## The rows

### 1. Kill moves (LEASE, on it)

- A player starts a kill move on an NPC or player another game simulates. `KillMoveService.cpp:29-46`.
- On the lease since phases 1-2. Listed so the table is whole.

### 2. Rides (LEASE, on it)

- A player gets on a horse the host simulates. `MountService.cpp:177-202`, `HostRides.cpp:27-49`.
- On the lease since phase 4. `m_drivers`, `m_partyMounts`, `m_heldRides`, `m_pendingRides` are not ownership
  (`ownership.md` phase 4).

### 3. Follower trade (LEASE, by hand)

- A player asks their follower to trade and gets its inventory; nobody else may meanwhile.
  `HostFollowers.cpp:54-60,91-114`, `FollowerService.cpp:24-86`, `FollowerMessages.h:8-26`.
- Today: the host's engine records the follower's "trade" order in the party conversation (`TakeFollowerOrders`,
  `HostFollowers.cpp:26-30`). The host grants it once the follower's alias is filled (`:54-60`): `m_trading[follower] =
  player`, `NotifyFollowerTrade` to the picker (`:103-106`).
  - Two at once: the second gets a chat line, "Someone is already trading with this follower." (`:96-101`); no message
    its game acts on.
  - The guest opens the menu (`FollowerService.cpp:24-47`). Already trading, or no menu within 5 s: it gives it back
    (`:26-32`, `:63-64`, `Release` `:70-78`).
  - Given back: `FollowerTradeClosedRequest` on the menu's close (`:49-57`); the host erases it if the sender holds it
    (`HostFollowers.cpp:109-114`).
  - Disconnect, death, gone from the followers: pruned each update (`HostFollowers.cpp:40-44`); the guest clears on
    `DisconnectedEvent` (`FollowerService.cpp:66-69`). Unloaded but still a follower: not pruned.
- Onto the lease: deletes `HostFollowers::m_trading`, `OnTradeClosed`, the busy check and the pruning;
  `FollowerTradeClosedRequest` (payload and opcode, `Opcodes.h:57`); `FollowerService::m_trading`, `m_until` and the
  message in `Release`. `NotifyFollowerTrade` could stay as the rule's `Granted` (open the menu).
- `Lease` needs: a public start on `HostClaims` for a rule (a grant with no `ClaimRequest`; today `Grant` is private,
  `HostClaims.h:59`); a refusal that tells only the picker, with its chat line (today `Refuse` sends to all and only for
  a request, `HostClaims.cpp:76-84`); the follower's death to end its claim (`HostClaims::Forget` covers removal only,
  `HostClaims.h:52-53`). `ClaimService::Adopt` takes the grant on the guest as it is.
- Confidence: high on the code. Not read: `TakeFollowerOrders` on the engine side, and whether the host's own player's
  trade goes through `GrantTrade` too (`OwnerOf(cOrder.Character)` suggests it does, `HostFollowers.cpp:59`).

### 4. Passenger seat (LEASE, by hand)

- A player climbs on behind another player who rides a horse. `MountService.cpp:289-346`, `HostRides.cpp:67-97`.
- Today: asked, not begun at once ("Seated once the host says yes", `MountService.cpp:305-311`). The host seats it if
  another party member drives (`HostRides.cpp:69-87`) and adds it to `RideSeats::Passengers` (`HostRides.h:25`).
  - Two at once: both are seated; the list has no limit (`HostRides.cpp:80-82`).
  - Refused: `NotifyMountRefused` to the asker only (`HostRides.cpp:75-77`); its game clears `m_boardingMount`, or gets
    off if seated already (`MountService.cpp:275-287`).
  - The engine's quick get-on fails, or the player rides another horse meanwhile: it gives the seat back with
    `UnboardRequest` (`MountService.cpp:326-333`).
  - The driver leaves or gets off: the first passenger drives, by `HostClaims::PassOn` (`HostRides.cpp:108-128`,
    `:167-191`).
  - The horse dies or unloads: not read.
- Onto the lease: deletes `BoardRequest`, `UnboardRequest`, `NotifyBoard`, `NotifyMountRefused`,
  `RideSeats::Passengers`, `HostRides::OnBoard`/`OnUnboard`/`HandOver`'s list, `m_boardingMount`. `m_boardedMount` and
  the Ride record part stay (they seat the copies, `MountService.cpp:337`, `:350-383`).
- `Lease` needs: more than one claim on one actor (a passenger's locks the horse its driver's claim takes; today one
  claim per actor, `HostClaims.cpp:63-65`), or waiting holders that `PassOn` serves in order.
- Confidence: high on the code; medium on the cost (the handover flows are the risky part).

### 5. Furniture: chairs, beds, workbenches (LEASE-REF; NONE-TODAY)

- A player sits in a chair, lies in a bed, or works at a forge.
- Today nothing arbitrates. The player's activation runs on its own game (`ReferenceHooks/World.cpp:124-128`) and is
  sent to the host (`ObjectService.cpp:45-98`), whose game activates it too (`HostObjects.cpp:23-30`).
- Two at once: each game seats its own player. A copy never runs `SetSitSleepState`, so its occupied furniture stays
  unset on the other game (`docs/re/systems/furniture-graphs.md:24-27`, inferred there, not measured), so the other
  game sees the chair free (inferred). What a player sees: unknown; nothing in `docs/bugs.md`.
- Onto a lease: nothing to delete. It would add the arbitration: sit at once, refused stand up.
- `Lease` needs: a target that is a reference (`Lease::Target` holds an actor's session id, `Lease.h:16-21`), and
  `HostClaims` keyed on references (`m_inClaim` is by actor id, `HostClaims.h:78`). Nothing to take: a lock only.
- Confidence: low. Not read: what the host's game does with a guest's furniture activation, and how the engine marks
  a seat in use.

### 6. Pairs other than kill moves (NONE-TODAY; fits LEASE)

- A player starts a paired action (not a kill move) on an NPC another game simulates.
- Today only `pa_kill*` is claimed (`ReplayState.h:51-54`, `KillMoveService.cpp:31`). For any other pair, the copy
  takes its half here (`ActionRules.h:25-34`) and it is never sent (`ActionRules.h:9`); the owner's game is not told.
- Onto the lease: a new claim kind and rule; `KillMoveService` widened (its `PairDone` and `EndPair` are not kill-move
  specific, `KillMoveService.cpp:53-57,86`). Nothing to delete.
- Confidence: medium on the gap, low on its effect. Not read: which vanilla pairs target an NPC.

### 7. Carried and pushed objects (BODY)

- A player picks up, pushes or knocks over a loose object. `BodyAuthority.h:15-60`, `GuestBodies.h:59`,
  `HostBodies.h:102`, `BodyService.h:72,122-124`.
- Already a hold, on its own protocol (decision 9). An object held by another game cannot be activated here
  (`ReferenceHooks/World.cpp:103-106`).

### 8. Dragged corpses and ragdolls (BODY)

- A player drags a corpse. `GuestBodies.cpp:276-311`. Bones published as their holder's, which the host refuses when
  another holds them (`:337`). Same protocol as row 7.

### 9. Pickups (REQUEST)

- A player picks up a loose item. `PlayerCharacter.cpp:179-189`, `GuestWorldState.cpp:278-292`, `HostItems.cpp:110-150`.
- The guest's pickup is stopped and asked of the host; the host takes the real one and grants it. Two at once: the
  first gets it, the second gets nothing back but a host log ("already gone", `HostItems.cpp:139`). Nothing to give
  back.

### 10. Chests, corpses, pickpocketing (REQUEST)

- A player takes from or puts into a container, an NPC's body or pocket. `ContainerTransfers.h:9-11`,
  `HostItems.cpp:152-175`, `HostObjects.cpp:37-46`.
- Each move is proposed and the host makes it. Two at once: both apply in arrival order (not read: what
  `TransferContainer` does when the stack is gone). Another player's character cannot be looted at all
  (`ContainerOpens.h:5-10`).

### 11. Doors, levers, activators, locks (REQUEST)

- A player opens a door, pulls a lever, picks a lock. `ObjectService.cpp:45-98`, `HostObjects.cpp:23-35`,
  `GuestWorldState.cpp:156-170`.
- Each is one activation or one lock change, applied by the host. Two players on one door: the host activates twice
  (no open state is sent, `WorldMessages.h:22-31`), so it ends where two toggles leave it (inferred).

### 12. Summons (REQUEST)

- A guest casts a summon. `GuestWorldState.cpp:239-256`, `HostMagic.cpp:28-34`. The host's game makes it and keeps it;
  its commander is copied (`CharacterServiceSpawn.cpp:206-211`). Never taken (`ClaimService.cpp:299-302`).

### 13. The conversation (REQUEST, shared)

- A player talks to an NPC. `HostDialogue.cpp:82-376`, `GuestDialogue.cpp:28-43,123-127`. See "no" above.

### 14. Waiting and sleeping (REQUEST, shared)

- A player waits or sleeps. `HostWait.h:15-54`. See "no" above.

### 15. Held copies (PERMANENT)

- A copy whose owner's actor went stays, frozen, until it spawns again. `HeldCopyComponent.h`, `CopyHeldEvent.h`.

### 16. A guest's own NPCs (PERMANENT)

- An NPC the guest's game made waits without AI or 3D for the host's spawn. `ActorExtension.h:55-58`, `GuestNpcs.h`.

### 17. The streams (PERMANENT)

- Movement, AI state, graphs, actor values follow the owner (`HostMovement`, `AiStateService`, `GraphStream`,
  `HostValues`). No other owner change exists: `SetOwner` is called only by `HostClaims` (`HostClaims.cpp:95`, `:216`).

### Features with nothing like a hold

- `crime`: held crimes wait for witnesses (`CrimeService.h:34-41`), not a hold.
- `death`: per player.
- `scripts`: routed calls and cutscene controls are per player (`HostPlayerNatives.h:35-60`).
- `time`: clock, weather and time scale are the host's; wait is row 14.
- `travel`: party travel, leash, waypoints are party-wide asks.
- `combat` (besides kill moves): stagger, traps and targets are relays (`HostCombat.cpp:24-50`).
- `core`, `game`, `join`: no hold.

## Not read

- Engine bridges behind the host's game functions (`TakeFollowerOrders`, `TransferContainer`, `Activate`).
- The duo: no claim here was checked in Skyrim.
- `Code/sync/tools`, `Code/sync/join` beyond their router registrations.
