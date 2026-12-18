# Party followers and last ridden horses

Steam 1.7.104, 2026-12-12. Read-only IDA inspection of `SkyrimSE_1.7.104_unpacked.exe`.
The [journal](../journal/1.7.104/rewrite-followers.tsv) gives the function starts. Addresses below are
virtual addresses. The earlier [follower investigation](followers.md) records the scripts, the cached target
and the observed effect of a package reset. The new flows and scenarios still need to run.

## What Skyrim does

- 37717 changes the teammate bit (bit 26 at actor +0xE8) and deals with favors. 38465 takes the
  actor value owner. At 0x1406C5052 the actor is recovered by subtracting 0xB8, the offset of
  `Actor::actorValueOwner`. A write to waiting value 95 can be an order even when the value is
  already zero. The hooks report the write after Skyrim returns. The frame reads actual membership
  and waiting state before acting on it.
- The Follow start 28622 at 0x14046EAD0 passes the actor and quest context into the package data
  call at 0x14046EB4E. 27770 reaches 29846. The latter reads a specific reference handle at
  target +8 for type 0 (0x1404A5AFE) and resolves a quest alias for type 4 (0x1404A5AA2).
  28622 stores the handle in its state at +8 (0x14046ED0B) and updates the process at
  0x14046ED2F. Changing only the process field cannot change the cached procedure.
- 37715 distinguishes package types 1 (Follow) and 7 (Escort). 39344 tests a favor. 37401 with
  reset can rebuild the procedure. Ordinary sandboxing can leave the follow target empty.
- 37348 keeps the actor in R14. The teammate test at 0x14067AD0A precedes the player's
  `IsSneaking` call to 24917 at 0x14067AD1F (+0x53F). The package check at 0x14067AD32 goes
  through 40492. The call at 0x14067AD53 asks about the actor itself. Only the first call is
  replaced, after checking its original destination. A mismatch leaves vanilla sneak in place.
- 37434 distributes arriving teammates behind the player. 37648 handles door following and
  reaches warp 37313 at 0x1406991B9. 41076 reads the player's last ridden mount at +0x924
  (0x14076F6F6). 40725 checks ownership at 0x14075DE06. 40445 already handles that slot when
  the player fast travels. A guest's copy has no player slot.
- The [stable script read](player-mount.md) matters here. The purchase fragments including
  `TIF__00068CF4` assign PlayerFaction with `SetFactionOwner`, add PlayerHorseFaction rank 1
  and fill PlayersHorse. They do not name the guest copy's private NPC base. The owner's test
  reads actor ExtraOwnership. The physical world-object path excludes actors. Mount ownership
  therefore has to travel with the NPC.

## Boundaries

The host decides membership from Skyrim's writes and the teammate bit in the ordinary NPC census.
There is no slot cap in the service. Vanilla's quest can still refuse a second person or a second
animal. Mods using the same teammate, waiting and Follow mechanics can supply several of either.
Scripts that maintain a private list without the teammate flag, custom AI without Follow and aliases
that resolve to a different actor need separate evidence. There is no forced quest edit. Quest helpers,
escorts, summons and raised actors have their own rules.

The local input checks control before forwarding a live, non-talking NPC's ordinary activation.
Talk, pickpocket, loot and mounting keep their own paths. 37469 and 24715 are described in
[dialogue](dialogue.md). The host validates both lives, sender and sequence, then calls 19796
once per target in the batch with the actual player or copy. The VM's OnActivate argument carries
the cause. Dialogue uses the picked line and delayed fragments use `ActiveScript()`. The latter
requires the integrated script dispatcher. There is no attribution timeout. A trade never counts
as a Follow order. 51140 still refuses another player's body. Script menu routing owns opening
mode 3 on the picker and the holder service owns item transfer.

The host stores a character preference per reference and an owned horse per driver. A character
can be offline. An orphaned row is omitted during restore and save. Handles stay local to a load.
The host first tries the preferred living character, then its own player, then the nearest available
guest. It publishes handles before evaluation. Only a teammate's Follow resolution that actually
returned the local player can change. A leader or reference change allows one evaluation and up to
two retries one second apart. A matching target closes the window. A combat package, favor or wait
is left alone. A native start can still resolve the current leader after the window. Resting alone
does not open another one. Orders, roster, registration, sneak and census changes, rides, travel and
pending retries wake native reads. Ending a session clears the worker view before the host resumes
its own Follow packages. Replacing a world skips writes into the outgoing world.

`ActorCondition::mountOwner` is host NPC state. A missing owner field leaves local ownership alone,
zero clears it and a stable faction or NPC form sets it on a mount copy through 20198. This does
not replay the sale. Private temporary owners remain unsupported. A guest's last ride comes from
the accepted driver change, never a passenger or just a press. 40725 promotes the player's own last
horse (15330 at `0x14075deac`) and demotes the one before it. A guest's ride runs on a copy here, which
never reaches 40725, so a created horse unloaded with its cell when the host left. The host holds each
remembered horse the same way, with the horse as its own owner, and lets go when the record drops it. Unowned mounts follow Skyrim's
`IsAnOwner` answer. The host save records form, base and character. Skyrim owns actual horse
persistence and the stable alias.

For a party trip, use the existing departure signal and the host's actual settled destination.
A fast trip adds each present player's last eligible horse once. A ridden mount stays with the
driver's movement path. Recheck waiting, ownership and exact reference before moving. Keep
vanilla arrivals within 1024 units. For a missed arrival use separate 160-unit slots behind the
party. These are geometric offsets, without navmesh fitting. Resolve the attached exterior cell
from worldspace and slot coordinates. A replacement or five seconds without a usable destination
produces a warning. Only overlapping player and follower capsules get the temporary arrival
exemption, until they separate.

## Checks still owed

- Run `native-followers` in the loaded fixture with fresh QASmoke games and both aliases empty.
  It checks real dialogue and activation, the human and animal aliases, resolved leader handle,
  wait, follow, picker-only pack and dismissal. `native-follower-idle` uses one recruited actor
  beside the guest and counts native Follow restarts for 30 seconds. Both are hand-written
  against the documented procedures. The aliases in `follower_status` are independent observations.
- Verify vanilla refusal with a full slot, two teammates of the same kind from a mod, a player
  alias in a mod package, sneaking with a guest, a guest errand and a change of leader through a
  long fight. Check leader leave, revival, rejoin, save/load and return to solo play.
- Buy at a stable through guest dialogue. Verify one shared payment, ownership on both games, no
  theft, a guest ride and dismount, fast travel and host save/load. Repeat with a stolen horse,
  the same horse ridden by two players, and an unloaded created horse. The GameTests purchase
  substitutes the observable script writes. It cannot prove Papyrus execution or dynamic persistence.
- Check a narrow door, adjacent exterior cells, a carriage, a scripted move, a waiting follower,
  the horse and rider together, and no player shove on a shared spot. Inspect the destination
  and logs for a missed warp. Terrain and obstacles can make a generated slot unsuitable.
- Check the hire fee, simultaneous pack access and exactly one item transfer. Check the
  [guest gift](rewrite-commerce.md#a-guest-gives-valdr-a-potion) separately from the follower's ContainerMenu. Verify a mod that uses
  `SetActorOwner` under a guest cause with the script context owner before broadening owner mapping.

## Story actors following PlayerRef

The [story read](../journal/1.7.104/rewrite-storycases.tsv) checked Follow start 28622 again on Steam 1.7.104.
At 0x14046EB4E it asks the parameter for a target. At 0x14046EB6C it looks up the reference. On failure it
can try more candidates at 0x14046EB92. With none it calls the completion path at 0x14046ECF5 and skips
the cached handle and process writes at 0x14046ED0B and 0x14046ED2F. Forcing an invalid handle to make an
NPC wait risks advancing a quest.

The host watches only an observed Follow whose specific reference or alias resolved to PlayerRef. A
non-teammate keeps its exact reference and package for that pursuit only. Roster and procedure changes
wake the check immediately. Every two seconds while a pursuit exists, a check also catches silent
handle replacements or package exits. The first resolution can still
see the host until the frame publishes the nearest player and requests reevaluation. With nobody alive
the host withdraws the substitution and leaves the native procedure alone until a new player is available.
Test that interval live, including Skyrim retaining its old cached handle. Check a mid-procedure save
load and a real escort or courier separately. A different procedure such as Travel that never calls
28622, or a cached procedure that predates connection, gives this hook no evidence.
