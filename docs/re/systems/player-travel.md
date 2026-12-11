# Player travel

How the player gets from one place to another: doors, fast travel, scripted moves, `coc`. They all end in
one engine call, which sends `PositionPlayerEvent`. That event is what our arrivals hang on
(`PlayerCharacter::ConsumeTeleported`, `TravelService`).

## The path (1.6.1170, verified in IDA 2026-10-13)

| Step | ID | What |
|---|---|---|
| Queue the move | 40442 | Copies a `PLAYER_TARGET_LOC` (CommonLibSSE-NG `PlayerCharacter.h`) into the player's `queuedTargetLoc` (`+0x648` on 1.6.1170: world `+0x648`, interior `+0x650`, location `+0x658`, `resetWeather` `+0x688`, `allowAutoSave` `+0x689`). Doors, fast travel and MoveTo call it; coc writes these fields inline. |
| Carry it out | 40438 | `ProcessEvents_Enter` (36564) calls it at the top of every frame; it does nothing unless a move is queued. Sends `PositionPlayerEvent` through the player's event source at `+0x388`: phases 0, 3, 4 (a `coc` or a door), 0 to 4 (fast travel, which also updates packages). Autosaves on the way when the target allows it (`Actor` 40445 → `BGSSaveLoadManager::Save_Impl`). |
| `coc` / `coe` / `cow` | 40437 `CenterOnCell_Impl` | Writes queuedTargetLoc inline, then calls 40438 at once (rechecked 2026-10-27). |

### Who queues a move (every caller of 40442)

| Caller | ID | In the game |
|---|---|---|
| `TESObjectDOOR` | 17924 | Load doors |
| `MapMenu` | 53102 | Fast travel from the map, once confirmed; sets the marker handle (`fastTravelMarker`) |
| `papyrus::Game::FastTravel` | 55457 | Carriages and scripted fast travel; sets the marker handle, `resetWeather` false |
| `GameFunc::handler::FastTravel` | 22612 | The `FastTravel` console function; sets the marker handle |
| `TESObjectREFR::MoveTo_Impl` | 56626 | Any `MoveTo` / Papyrus `SetPosition` of the player, **even within its cell**: quest teleports, `player.moveto`, jail (by its marker) |
| `PlayerCharacter` (with `GameFunc::handler::MoveToMarker` 22278) | 22279 | Script / console moves to a marker |
| `LatentPlayerMover` | 55427 | Papyrus `Debug.CenterOnCellAndWait` / `PlayerMoveToAndWait` (55368, 55369) |
| `TESObjectCELL` / `WinMain` path | 36642, 36549 | Startup and new game: the default cell, not mid-session |

### Not through 40442: jail travel (1.7.104, read in IDA 2026-11-08)

`PlayerCharacter::PayFine` (40659) with `goToJail` and `GoToPrison` (40655) only set a pending flag
(`PlayerCharacter` +0xBEC bit 0x40). `ProcessQueuedTravel` (40438) checks it at its top: with a sentence (+0x730)
`QueueJailSentenceTravel` (40656) aims through the faction's jail marker (`TESFaction` +0x60) into the jail,
without one `QueueJailRelease` (40661) aims at the marker's own spot (Riften: outdoors, in the same worldspace).
Both write `queuedTarget` (+0x650) inline, and 40438 carries it out in the same call. Our hook at 40438's entry
therefore sees no queued target: only the arrival (`PositionPlayerEvent`) reports these moves.

Console `SetPos` (`SetPositionOnAxis` 22053) writes the position in place: no queued target, no
`PositionPlayerEvent`, so it is not a teleport for the party (the harness's `place` neither).

Not through it: walking or riding across exterior cell borders (no teleport; the grid moves) and
loading a save.

So the arrival needs no hook per kind of travel. What differs between kinds is what happens around the move:

- A door's arrival autosaves; `coc` does not (new vanilla lock patterns on that path, `scripts/lock_order_known.txt`).
- Fast travel measures a calendar step on the traveler's game (1.2 h for ~16,000 units, the river to Riverwood).
  A guest sends that skipped native step to HostClock; the host advances once and shares its calendar (2026-10-27).
- A `MoveTo` within the cell sends the event too; the arrival keeps the copies when the cell is the same
  (`CharacterService::OnPlayerArrived`, `teleport-keeps-copies`), and since 2026-11-08 the party follows it like any
  teleport (`docs/design/party-travel.md`, "Every teleport").

The party tether (`TravelService`) moves the others with `MoveTo` on their player (56626, so through 40442 like
any travel): their arrival is the same event, sent as following, not leading
(`docs/design/host-authority-migration.md`, "Party tether"). The players' copies are persistent and moved with
their owners, so no travel drops or respawns them (`docs/design/copy-contract.md`).

Scenarios: `party-uses-door` (the host leads out, the client leads back in),
`party-fast-travels` (each leads once, the other following within the same worldspace), `teleport-keeps-copies`
(a move within the cell); GameTests `travel_flows.cpp` for `coc` and a teleport within the cell. The map's own UI (open the map, pick a marker,
confirm) is not driven: the console's `FastTravel` queues the same move with the marker.

## A move inside the cell (1.7.104, read in IDA 2026-11-09)

What `/tpa` relies on: moving another player with `MoveTo` works from anywhere, its own cell included.

- `TESObjectREFR::MoveTo_Impl` (56626, `0x140a5d370`) checks only whether the reference is the player. For the player
  there is no same-cell test: it always builds a `PLAYER_TARGET_LOC` and queues it (40442); actors go through 37313
  instead, other references through `SetPosition`.
- `PlayerCharacter::QueueTravel` (40442) copies it into `queuedTarget`, at `+0x650` on 1.7.104 (`+0x648` on 1.6.1170,
  `PlayerCharacter.h` asserts it with `PlayerShift`).
- `PlayerCharacter::ProcessQueuedTravel` (40438) loads a new location only for another worldspace or more than 4096
  units outdoors, or another interior cell. A target nearer than that still moves the player and still ends in
  `PositionPlayerEvent`, so the arrival is reported (`ConsumeTeleported`) as for any travel.

So the tether's "already there" (`TravelService::FollowBetweenFrames`, since 2026-11-08 only a player on the spot) is
our rule, not the engine's: a forced follow (`aForce`, used by respawn and `/tpa`) moves a player wherever it is.

### /tpa (2026-11-09)

The chat's `/tpa` (or `/teleportall`) brings every other player onto the spot of whoever typed it, as a door's
arrival puts the party on one spot (the user, 2026-11-09: no spot beside):

1. The summoner's game sends its player's position (`PartySummonRequest`) and stacks the party on it
   (`ArrivalStack`): it never travels, and pass-through (`PlayerCollision`, 78553) needs both actors on that game's
   stack.
2. The host's rule (`HostArrivals::OnPartySummon`) sends `NotifyPartySummon` to every other game and makes the
   spot the tether's last place, so a follower arriving there is not sent on to an older trip.
3. Each game makes a forced tether move there (`FollowTo(..., true)`), so the arrival is following, not leading, and
   stacks even inside the same cell. Everyone passes through everyone on the spot until each walks off it.
4. Down players go too, as the tether takes them. A summon replaces a down player's queued respawn move, as a party
   trip does (only the latest queued move is carried out), so `DeathService` retargets the respawn to it.

GameTests "/tpa brings every other player onto the summoner's spot, even within its cell".

### A load stacks the party (2026-12-05, measured on the duo)

Measured on the host: its load raised no `PositionPlayerEvent` (none in its log around a load), so `ProcessQueuedTravel`
(40438) was not on the path; which code puts the host's player back at its saved place is not read. A guest loads
the host's save, then `JoinService::Arrive` → `JoinBridge::ApplyPlayer` moves its player to its own record's place
(`MoveTo` 56626, a queued move). Every copy respawns under a new form id. Players saved on one arrival spot (a
`coc` of the whole party) came back on it with no stack for the new copies: the stack from before still held the old
ids, and a cell the same as the last arrival's makes no new one. So each game's player was pushed by its copy of the
other, the copy followed its owner's push, and the two walked each other ~1100 units across QASmoke at walking speed
until a wall stopped them (`held_copy_shown_again_frees_no_list_twice`, "did not return to its saved place", caught at a
different point of that walk each run; host and guest players side by side all the way).

Now a load (`GameLoadedEvent`) stacks the party on the player's spot (`TravelService::OnGameLoaded`), and a player's
copy landing on the spot inside the arrival window joins the stack (`ArrivalStack::Update`). Not covered: a guest
that reconnects after the window, and guests whose own saved place is elsewhere in the host's cell (their queued
move ends in the same cell, so no new stack): `bugs.md`, "A load's stack misses a late or moved guest". GameTests "A host load of
a party saved on its arrival spot shoves nobody off it"; the fake's player copies push their players since (the duo's
fact: a player's copy collides like any actor).

## Respawn (1.7.104, read in IDA 2026-12-02)

Where a travel puts the player: `PlayerCharacter::PlaceInCell` (40744, `0x14075ed50`), which every queued travel
ends in (40438; outdoors through `PlayerCharacter::PlaceInExterior` 40745, which finds or makes the worldspace's cell
at the target's grid, then calls 40744). Read in IDA:

```
target z += 10
Actor::SetPosition(target, havok)          37309: the controller warped there too
cell attached, the player's 3D updated
if it has 3D and no save is loading:
    outdoors, in a worldspace with landscape (TESWorldSpace flag 0x10 kNoLandscape, 20480, clear):
        z = max(z, TESObjectCELL::GetLandHeight 18998 + 32)     terrain only, never statics
    up to 100 Actor::Move (37507) steps of 0.16 s, no velocity, the loop's exit read at the call site:
        until z moves < 0.1 or it is submerged >= 0.7
    after 100 steps: back to the spot before the steps
```

`Actor::Move` itself is Havok's character step (actor-movement.md, read 2026-11-02): with no velocity the controller
falls onto what is under it. So nothing a travel does checks where it lands but the terrain: a spot inside a
building's floor, a stair, or past an interior's outer wall stays there, and the player falls through or out of the
map.

The respawn sent such a spot until 2026-12-02 (`HostDeath::Respawn`: 100 units east of the standing player, at its
height). Measured in the Sleeping Giant Inn: with the host against an outer wall the guest came back behind it with no
floor under it (`guest-respawns-beside-host-at-wall`, which failed every run on that code); at the stairs' foot it
came back 34 units inside a step.

Now the host sends the standing player's own spot (a floor it stands on) and a slot; the respawning player's game
travels there and, once arrived, moves its player beside it with `CheckedPlacement::Beside` (floor, room, a clear
line from the anchor's centre at chest height; as joining does, `IPlayerBridge::PlacePlayerBeside`). A respawn a
party move or `/tpa` retargeted stands where the party lands. Where no spot passes it stands on the anchor's spot.

Measured where none passes: the host in the inn's entrance vestibule, a static wall 58 units east, 26 south and 43
west and a closed door (layer 2) 6 units north; every bearing's line met one of them (137 rays, all run through
`bhkWorld::PickObject` 77860, so not its per-frame budget). Starting that line 40 units out, tried once, put the guest
through the door: the line starts at the anchor's centre. GameTests "A guest respawning beside a host at an outer
wall stands on the host's side of it" (the fake engine settles a player's travel as 40744 does, `FakeEngine::Floors`);
UnitTests "A thin wall beside the anchor with room past it is not crossed".

## Copies left behind by travel

Found with `party-fast-travels` (2026-10-13): the host arrived in Riverwood while the client was still at
the river. Outdoors `HostCharacters` counts a player "with the host" by worldspace, so the host got the
client's spawn at the river. The engine deleted that copy (a temporary reference in a cell it does not keep
loaded), and the client's real arrival spawn was then refused as "already spawned": the host never showed the
client again.

Fix: presence reconciliation (`docs/design/host-authority-migration.md`, "Copies converge on their owner").
A spawn for a copy we have refreshes it (`CharacterService::RefreshCopy`), and each copy whose owner is
around us but which is elsewhere, without 3D or gone is moved there or spawned again
(`CharacterService::RunPresence`, the host answering a non-owner's `RespawnRequest` with a fresh spawn).

Since 2026-10-14 players' copies are persistent and travel with the party, so this only applies to the host's
actors (NPC copies); a copy is the actor at its form id only while flagged a copy
(`docs/re/crashes/2026-10-14-reused-copy-form-id.md`).

## Departure before arrival (2026-10-27)

`HookProcessQueuedTravel` (40438) observes the typed `PlayerCharacter::queuedTarget` at +648 before the native
load, queues `PlayerTravelQueuedEvent` for the rules and releases loading only after the destination has been
sent. It catches coc's inline queue as well as 40442's callers. No networking runs in the native cell-lock path.
The actual arrival still reconciles the tether. Timings and cached-load/network limits:
`docs/design/party-travel.md`.

Read 2026-12-11 (IDA 1.7.104): 40438 sends `PositionPlayerEvent` through the player's event source (`+0x390` on
1.7.104) with 0x14076D890, which holds only that source's own lock while it calls each sink (`0x14076D8C0`). 40438
takes no cell lock of its own around the sends (`TESObjectCELL` 18958 and 18959 there are getters), and
`ProcessEvents_Enter` (36564) calls it at `0x1406588DE` with none taken just before. Whether a lock taken inside the
destination's load is still held at the send was not read.
