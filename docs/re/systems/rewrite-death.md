# Player death, travel and return

Read in IDA on Steam 1.7.104, 2026-12-12. [Read journal](../journal/1.7.104/rewrite-death.tsv).
The new native paths await live checks. Earlier measurements below have their own dates.

## Why a caster takes a different path

**Read.** The player's slot 0xAB (`0x141929C18`) points at `PlayerCharacter::Resurrect` 40491.
The full routine calls `Actor::Resurrect` 37321 with inventory reset off at `0x140749BA4` and tail-jumps
to the 3D graph setup 20103 at `0x140749BB6`. The difference lies **before** those calls.

| Step | Ordinary player through 40491 | Player with a live summoned or raised servant |
|---|---|---|
| Process | At `0x140749A96`, 39250 destroys `Actor+0xF8`. 39107 constructs a fresh 0x140-byte process and 40491 installs it at `0x140749AEE`. | Keep the existing process, including the commanded actors, active effects and other process state. |
| Level and lists | 39107 starts at level 3 (low, `0x1406E678E`). 37269 reads the level. 41291 removes the player's handle from that level's list at `0x140749B19` and again at `0x140749B4E` after 39251 sets level 0 (high) and allocates missing data. | No list edits or level change. Expect a high process on the loaded player. A low process would be a real difference. |
| Hands and appearance | 39107 nulls both equipped objects at `0x1406E6750` and `0x1406E6757`. Middle process constructor 40098 sets alpha to 1 at `0x14073321E`. | The hand pointers and alpha can survive. The adapter restores only hands that need it and releases a hidden ash body's zero alpha. |
| Values | 39703 zeroes the three regen delays (`0x14071B621`, `0x14071B625`). 40216 starts the cached flags at zero (`0x140738691`). No separate magicka or stamina refill in 40491. | The old delays and damaged flags survive process setup. Effects and health restoration can then change them. Neither path calls the load-time recomputation 38480 here. Check regeneration as well as the values. |
| Physics and camera | Slot 0x66 (`0x1419299F0`) calls `InitHavok` 37308 at `0x140749B59`. 37258 gets the controller. Its filter's upper 16 bits go to 50830, or 50831 runs without a controller (`0x140749B77–0x140749B97`). | `PreparePlayerCaster` runs these steps too. The existing controller can be reused, so clear the one player-death flag below. |
| Life, inventory, health and graph | 37321(false) then 20103. | Same calls. Only this actor's synchronous resurrection can spare its servant effects from the dispel visitor. |

39250 frees the high process, calls the middle process destructor 40099 at `0x1406F0144` and frees
the cache. 40099 frees the command array at middle `+0x100` (`0x140733375`) and drains the active
effect list at `+0x1A0` through 36961 (`0x1407333CF`). Keeping an effect out of the later dispel
visitor alone cannot preserve that list. This corrects the shorthand in [physics](physics.md) that
37321 dispels even abilities. The **player wrapper** discards the list. The actor routine filters it.

### What both paths do

- 37321 clears saved Havok data, calls `DispelAllSpells` 34512 (`0x1406785D5`), clears the critical
  stage and sends the graph reset while still dead (`0x140678643`). It ignores the graph's answer.
  38989 then clears the first actor state word including life and knock at `0x1406E1AB8` and
  masks the second. The actor's `+0xE8` bits 0x800000 and 0x800 clear at `0x140678656` and
  `0x1406786D0`. 37592 clears cache bits 0x3C00, distinct from the pool damage bits 21–23.
  Health alone gets the mode 2 restore (AV 24, `0x140678695–0x1406786BF`). See [actor values](actor-values.md).
- `SetLifeState(0)` 37612 at `0x140678734` sees the already cleared life word in the ordinary case.
  Its player camera and control transitions at `0x1406935FA–0x140693651` are for crossing states
  7/8. `KillImpl` can enter the death camera separately (`0x1406AAF72`). 50830/50831 replace or
  clear a helper at camera `+0x120`, never the current view. After spectating, the adapter calls
  `LeaveBleedout` 50824. It can pop state 11 (`0x1408F9EF1`) or remove it beneath another view
  (`0x1408F9FA2`). It skips the transition state.
- `ClearDeathState` 37613 visits the graph to remove ragdolls, conditionally restores collision layer
  8 and connects a present controller to the cell's physics world through 78261 (`0x14069385F`).
  37321 warps that controller (`0x140678838`). The player skips the NPC-only motion and fade branch.
  20103 can load or create the 3D's graph and mark an animation change (`0x1402FD1BD`). Neither call
  proves a usable rig. Both player paths then restore permanent magic and perks, rebuild worn models
  with 40255, enable graph updates, restore hands and queue ragdoll removal in a later frame.

**Controller difference.** On the player branch 37896 sets `controller.flags |= 0x800` at `0x1406AB0B7`.
This is a separate field from the actor's `+0xE8`. 37308 calls 37171 under the actor lock. It can reuse
a controller (`0x1406701A7`) or create the player's proxy (`0x1406702BC`, 79128 then 78257, flags
zero at `0x141063A47`). 37507 branches on this bit at `0x140689A1F` and `0x140689F5D`. In
`CharacterStep` 78275 it lets vertical movement input through outside swimming (`0x1410654F7`).
**Inference.** Clearing that bit on the retained player controller avoids carrying death movement into
the next life. Controller reuse, listener registration, graph recovery and camera transitions still
need a live comparison. No process data is transplanted between allocations.

## What a kill takes from the hands

**Read (1.7.104, 2026-12-17).** 37896 empties the hands in three places.

- At `0x1406AA406`, right after `InterruptCast` 38757, it calls `RevertSelectedSpell` 38768 with no
  spell for all four magic slots. `SelectSpell` 38826 then takes the spell out of the process's hand
  (`0x1406DA102`) and clears `selectedSpells`. At `0x1406AA429` it clears the voice (38770 with null).
- At `0x1406AAE8C` it drops the shield, torch and drawn weapon (37320, [death drops](death-drops.md)).
- At `0x1406AAEC2` and `0x1406AAEE6` it unequips the spell each hand still selects (38902), at
  `0x1406AAF03` the shout (38904). Ordinarily the first step left these nothing. Holding the first
  step alone only moved the loss here (measured: `native-death`, 2026-12-17 16:11).

Holding 37320 alone kept weapons and lost every spell and shout. The hands were empty before anything
read them: the return, the party record and a save made during the death. `dc4d621a2` had the same gap.
Its `Revive` could equip a spell again but never found one. `native-death` showed it once its save
folders were clean.

For a session's player, own or copy, both magic steps are now refused while 37896 runs for that actor
(`KeepsMagic`, `KeepHands`). Choosing a spell or shout passes, in death too. Outside 37896 nothing is refused.
The return still equips the spell: 40491 makes a process with empty hands, and `EquipSpell` 38928
fills the hand (`0x1406DE708`) whether or not the spell is still selected.

## What ends a servant

**Read.** Player kill 40733 calls 37896 at `0x14075E3EC`. The latter sets dying at `0x1406AADC8`.
I found no direct dismissal of all commands there. There are two separate ways for the caster's
active effect to end.

1. `UpdateActiveEffects` 34527 runs `ActiveEffect::Update` 34092. At `0x1405BD323`, duration
   expiry or the setting's immediate end can finish the effect independently of the death test.
   The other branch checks the target's owner (`IsDead(true)`, player slot `0x141929B88`, 37483)
   and effect slot 16. A true answer sets the finished bit 0x40000 at `0x1405BD32D`.
   `SummonCreatureEffect` slot `0x1418FC118` is 34084, which tests setting flag 0x10000000.
   `ReanimateEffect` slot `0x1418FA228` is 34749. Once its `+0x98` flag clears it **calls 34084**
   at `0x1405DA70D`. Both archetypes need protection.
2. On return 34512 walks the effect list through 34573 (visitor slot `0x1418F8E60`,
   call at `0x1405D1453`). It skips a missing spell, checks `IsPermanent` at `0x1405D42BF`,
   filters by spell and casting type, and can call `ActiveEffect::Dispel` 34061. Returning 1
   continues the walk. For added abilities the adapter also calls 34402. Its permanent spell
   functor 34464 checks for an existing spell on the target before finding targets.

**Measured earlier.** The caster holds the reanimation effect, the corpse its secondary effect
([reanimate](reanimate.md), 2026-12-03). A familiar lasted 60 seconds and a copy's familiar
followed it and fought its attacker ([summons](summons.md), 2026-11-21). Neither measured a dead caster.

**Read.** 34992 obtains the commander from the target through 34529 (`0x1405E3765`). It can
dispel on loss or death of the summoned actor (`0x1405E38C5`, `0x1405E3A10`). For a raised body
34750 calls command start 34260 (`0x1405DA97E`), which uses 38798 to set the commander.
34746 calls 34256 (`0x1405DA62D`). The dead test there concerns the commanded body (`+0x90`).
The caster handle (`+0x34`) must still resolve. Losing the native caster on a change of life is a hazard.

**In the rewrite.** Both detours are unrecorded. 34573 outside the scoped resurrection exits
on a thread-local pointer. 34084 keeps a native false answer. Only an unfinished summon or reanimation
effect reaches the owner lookup and the active session check. A registered player or player copy
qualifies. Duration, loss of the servant and direct dispels still run. The host retains the exact
old copy until the same owner reports its next life, then renews registration on that handle. A
departure in that gap dismisses through the old binding. A guest receiving `NotifyReload` can
adopt a new session while Skyrim still has the old world. Only a disconnect with a valid old world
should dismiss at shutdown, after stopping riders. A world replacement only releases bookkeeping.

## Can a wiped host choose a save?

**Read.** 52200 dispatches input through the eligibility and button slots at `0x14095F156` and
`0x14095F1B1`. `MenuOpenHandler::CanProcess` 52259 accepts Journal and Pause first
(`0x1409621A4` and `0x1409621C0`). The consumed-input byte can still suppress the event.
`ProcessButton` 52249 computes dying/dead at `0x14096165C`. It gates Tween, Wait, Map and
shortcuts. The Journal branch at `0x1409617D9` reaches 53327 at `0x1409618B2` or
`0x1409618BE` without that gate. Ordinary menu exclusions still apply. With the Journal closed
and UI `+0x178` clear, `0x1409AD047` reaches 82180 and `AddMessage` at `0x14116EBDB`.
The save list opener 52924 and load entry 35728 have no player-life refusal in the code read.

Quickload 52251 calls 35736. A valid handle at player `+0x1F0`, UI `+0x170` or a disabled pause
menu (82076) can block it. Otherwise it queues 0xD0000400 via 35769 (`0x140961E6A–0x140961E76`).
The dead-player test in 35734 is for saving. **Measured earlier** in [save-game](save-game.md)
on 2026-12-04, a dead host's quicksave wrote no file in five attempts.

40748 checks the life word at `0x1407602F0` and seeds a negative death clock (`0x1420B746C`)
from `fPlayerDeathReloadTime` (371051, value `0x1420A0550`) at `0x14076041C`. It subtracts the
update delta and can queue an automatic load at `0x14076046C` on expiry. The adapter holds the
setting before death and restores its original bits on shutdown. The setting alone cannot extend
a countdown already seeded.

**Inference.** The death control mask leaves menu input enabled, the pre-load waiting screen is for
a guest, and host load requests pass through. There is a native host picker, so no second picker
was added. Static eligibility cannot prove input delivery, Scaleform selection or load completion.

## A dead player moving to another cell

**Read.** `MoveTo` 56626 identifies the player (`0x140A5D3B7`) and calls 40442 at `0x140A5D4FB`.
That queues the destination at player `+0x650` with valid byte `+0x692`. The main update 36564
calls 40438 at `0x1406588DE`. 40438 checks validity at `0x14074314E`. For a position without
a marker it calls 40744 for an interior (`0x140743764`) or 40745 for an exterior
(`0x1407437D1`), which reaches 40744 at `0x14075F8C2`. No dying/dead veto or resurrection
was found on this path. Jail and flying mounts have separate branches.

40744 adds 10 to Z and calls player slot 0xA9 at `0x14075EE53` (`0x141929C08` points to
`Actor::SetPosition` 37309). That places the reference at `0x1406770CC` and can warp a controller
at `0x14067711D`. 40744 sets the parent cell at `0x14075EE81` and can adjust placement again
(`0x14075F201`, `0x14075F28B`). 40438 marks movement at `0x1407437FD` and clears the valid
byte at `0x140743AB8`. Queue consumption alone gives no guarantee about the skeleton.

**Inference.** The host takes the survivor's spot when ordering the return. The survivor can move
afterwards. The order requires a settled report in the same space or interior, horizontal error
below one unit and vertical error at most 32. A fight or loss of the survivor cancels it until
it lands. See [physics](physics.md) for the risk of a moved reference being pulled back to its
old ragdoll.

### The return stands up in its landing's update (2026-12-17)

**Read** (IDA, 1.7.104). `BSTEventSink<BSTransformDeltaEvent>::Handle` 37996 runs in the
animation update. While `Actor::IsInRagdollState` 37491 holds and a graph holds a ragdoll, it
puts the character controller and the reference on the ragdoll's root (`SetPosition` at
`0x1406b1f89`). 37491 is true when actor `+0xE8` bit 31 is set, when the actor is dead (vfunc
0x99) without `flags2` 0x10, when the knock state is 1-5 or 7, or when `flags1` bits 21-24 are 3.
`Resurrect` 37321 zeroes the death and knock state, so 37491 is false after a revive.

**Measured.** In death-spectate-guest and guest-respawns-beside-host-at-wall, the guest landed
on the survivor's spot in its own cell. It was then revived one round trip later, after the host's
next life, on the spot where its body lay. The landing and the revive were one or more animation
updates apart. In run 062344 the host revived 0 units from its rest. In 081632 both players
revived on their rest spots.

**So** the owner revives in the update its Recall lands (`Deaths::Landed`, `DecideBody`), before
37996 runs again. The host's Stand then only gives the next life, and a landed return is final:
a fight, a lost anchor or a wipe the host saw first no longer cancels it (`DecideRecovery`,
`DecideWiped`). The host keeps a return it dropped (a cancel, the 30 s limit, a party trip), so a
landing that crossed the cancel on the wire still ends the fall. dc4d621a2 also revived on the
owner's own arrival (`DeathService::OnRespawnArrival`). Until the next life arrives, the other
games show the old life's dead copy, and the owner sends no reports.

## Live checks still needed

- First run `native-death` on two fresh loaded inn games with separate empty test save folders.
  Save a fallen guest, wipe, wait past automatic reload, and load from the dead host's Journal.
  Load that checkpoint again during ordinary play. The guest should be dead and counting this time,
  follow the door while dead, then stand with the host. Compare actual hands, ability spell IDs,
  the timed blessing, camera, controller and copy readiness. Also try F9 independently.
- With the summon limit raised, have a player command an atronach and a raised body. Wait for
  the raised body to finish getting up. Kill the caster, let it return and walk away. Check both
  servants still follow it on both games, with no new spawn. Repeat for host and guest and across
  cells. Compare `death_status` hands, active spells, command handles, process level, camera and
  controller flag against the same return without servants. Spend magicka and stamina and verify
  regeneration, jumping, slopes, combat, ash visibility and camera switching.
- Let a short remaining duration run out while dead. The servant should stay gone. Repeat with
  an explicit dispel. Leave while dead and again between the stand order and first new report.
  Check every game loses the departing player's servants and other players keep theirs.
- Save on the host with a dead guest's summon present. Check remaining duration, ownership and
  count after ordinary and wipe loads. **Unknown.** The host's native save and loaded caster
  binding decide this. `CanCarry` excludes summons and reanimation from guest timed-effect recasts
  ([player-save-state](player-save-state.md)). Preserving a handle within one world does not
  establish that Skyrim reconnects it across a load. Do not recast a second copy as a workaround.
