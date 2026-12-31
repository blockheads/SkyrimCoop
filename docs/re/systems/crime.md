# Crime: theft, witnesses, bounty

Read on Steam 1.7.104 in IDA, 2026-11-04 (names and comments in the database, exported to `ida_notes_1.7.104.tsv`).
How the party shares this is in [shared-party-bounty.md](../../design/shared-party-bounty.md); this page is the engine.

## Theft: StealAlarm (37422)

`Actor::StealAlarm(criminal, ref, item, count, total, owner, allowWarning)`, called by `PickUpObject` (37521) for an
owned loose item and by the container menu on close (`item` null, `total` the menu's value).

```
criminal must be the real player (a teammate is folded into it), else return
value = count * item gold value, else total, else 1
crime = Crime::ctor (42502): type, victim handle +0x08, criminal handle +0x0C, item +0x18
ProcessLists__AddPlayerCrime (41349): kept only if criminal handle == the player's handle
ownerActor = ProcessLists__FindStolenOwnerActor (41335):
    a high-process actor matching the owner (NPC base / leveled base, or faction member)
    when highest detection of the player (41408) + weight factor > 0
no owner actor: player's unwitnessed stolen value (+0x428 map, 40650), return
seen = RequestDetectionLevel(ownerActor, criminal, 3) > 0
if seen && allowWarning && player +0x6D8 (`TheftWarnings`) < 2 (0x14209EAF8):
    Actor__StartStealWarning (37556): a package (type 34) going to g_thePlayer, count + 1, no bounty; return
    (the warning itself: "The steal warning" below)
37369 (not read: a process call, topic 38)
if seen: Actor__StartAlarm(ownerActor, crime) (37554)
witness loop (ProcessLists__GatherCrimeWitnesses 38094, all high actors; asks each at priority 5):
    a witness that detects the criminal (37764, priority 3) in the shared crime faction -> witnessed
    every gathered witness, seen or not: AIProcess__SetPendingCrime (39557), process +0x440 = crime
if witnessed:
    Character__ReportCrimeAddBounty (37679): bounty = 37680(victim, type, faction, value),
        criminal->ModCrimeGold (vfunc 0xB6) and the "N Bounty added" HUD line; only for the player
    ActorProcess__AlertNearbyToCrime (39361) -> 39695: guards in the faction StartCombat(guard, g_thePlayer)
        or StartAlarm(guard, crime)
else: unwitnessed stolen value only
```

The bounty is written by 37679, at StealAlarm's call when an owner or witness detected the criminal then. Later reports:
a type 34 warning ending with the item kept (`Actor::EndInterruptPackage`), and in 39631 a guard searching for the crime
(`kCrimeSearch`) that finds the criminal (0x140703CE5-0x140703D19). Other later witnesses only react (below).

So the party's first two seen thefts only warn; the third alarms and adds bounty. The count is the host player's, so a
guest's and the host's thefts share it. (Also gated by the thief's "stole today" flag, +0xE8 bit 0x8000, cleared by day.)

## After the call: the alarm and each witness act on their own update

The alarm StartAlarm made runs in `AIProcess__UpdateAlarmPackage` (39651), a non-guard's next update:

```
for each crime on the package (+0xE0, next +0xE8):
    attack = ShouldAttack(witness, target)
    owner = crime type <= 1, the player's, and this witness owns what was stolen
if attack: assault the package's target
if owner and the target stole today: Actor__SetAngryWithPlayer, assault the package's target
```

This is what attacked the host on the duo: 16 ms after the guest's theft, `SetAngry` from `0x711B1B` and the assault from
`0x711ADF`, target `0x14`. Under the party rule that is right when the host is the nearest (below).

Every other witness: `AIProcess__ProcessPendingCrime` (39631), also from `UpdateHighProcessAI`, after StealAlarm returned:

```
crime = process +0x440; criminal = crime +0x0C
sees criminal (37764, 3) && shared crime faction && !Actor__IgnoresCrime (37303):
    ShouldAttack(witness, criminal) (not a guard):
        criminal is the player: Actor__SetAngryWithPlayer (37463)
        assault (39359 -> 40079 -> Actor::StartCombat)
    else: voice line, Actor__StartAlarm(witness, crime)
```

An alarm package reaching its target (`AIProcess__ConfrontAlarmTarget`, 40076):

```
target is the real player:
    no bounty in the witness's faction: end
    Actor__CrimeFactionIsHostileNow (37429): SetPlayerEnemy, assault the player
    else: force greet (the arrest)
target is anyone else: SetPlayerEnemy(faction) and assault it, whatever the crime
```

So the arrest exists only for the real player: an alarm aimed at a copy would turn a theft into a hostile faction.

`kAngryWithPlayer` (+0x204 bit 0x800) stays on the NPC, saves included. `Actor__ShouldAttack` (37534) answers yes for the
real player while it is set, before aggression or reaction are read. `Actor__ComputeReaction` (37667) reads the faction's
player-enemy flag, which only a violent crime or the branches above set and `iCrimeEnemyCoolDownTimer` clears.

## Who the reactions target

Every reaction aims at the crime's criminal, which StealAlarm requires to be the real player:

- `Actor__StartAlarm` (37554) reads the criminal from crime +0x0C: an assault (39359) when the witness is aggressive
  toward it (or it is attack-on-sight), otherwise an alarm package (type 21) whose location and target are that
  handle.
- `Actor__StartStealWarning` (37556) builds its package on `g_thePlayer`.
- 39695 starts guards' combat on `g_thePlayer` directly.

So a guest's theft judged on the host (the bridge passes the host's player as the criminal, `CrimeBridge::Judge`) sends
every reaction to the host's player, wherever the guest stands.

## Detection is on request: a witness sees only what it was asked about lately

`RequestDetectionLevel` (37764) = `ActorKnowledge__GetFreshDetectionState` (42702) on the witness's knowledge of the
target (39515, created on first use):

- The knowledge's `DetectionState` (+0x20) is filled only by a later detection pass; a request (42712) queues one
  and stamps +0x44.
- Priority 3 (every crime check) accepts a state at most 2 s old (table `0x1420B8AB8`: {refresh 1 s, max 2 s}).
  Older or missing: it queues an update and answers -1000, unseen, for this call.

StealAlarm judges once, synchronously, so a witness whose state of the criminal is older than 2 s cannot catch it.

What keeps the player's state fresh in vanilla is `AIProcess__UpdateGreetAndPlayerDetection` (`UpdateHighProcessAI`): every
high NPC asks for `g_thePlayer` at priority 3 on each update, at any distance. Nothing asks for another actor, which is
why Hulda's state of the host read 0.5 s old and of the guest's copy 4.7 s.

On the host, `HookProcessKnowledge` redirects those checks to the guest's copy, but only inside `Judge`'s scope. Gather's
priority 5 asks land on the copy; `ProcessPendingCrime` then runs outside the scope and reads the host's body.

## The bounty map moved on 1.7.104 (the playtest's missing bounty)

`PlayerCharacter::GetCrimeGoldValue` (40641) reads the map at +0x3F8 (capacity +0x3FC, entries +0x418), and GoToPrison
(40655) the jail faction at +0x728 and sentence at +0x730: 1.6.1170's offsets plus `SkyrimRuntime::PlayerShift`.
`CrimeEngine::Player` still had the 1.6 values, so `ReadGold` read 8 bytes off and found nothing. The engine wrote the
bounty; the host never saw it change and sent no `NotifyCrimeState`. The fix applies the shift.

Proof: with the shift, the host read a bounty of 8 that earlier thefts had already written and the guest received it;
from 0, a guest's chest theft through the menu made it 1 in both games. With the shift removed, `guest-theft-witnessed`
failed with `{}` in both. Those runs also asked every frame (below), and the scenario then accepted a leftover bounty.

Every "no bounty" read before that fix was blind, so none of them shows a theft went unwitnessed.

## Measured on the duo (2026-11-04)

Harness `crime knowledge` (39763) reads a witness's state without asking for one.

- Bannered Mare, nobody asking: Hulda knew the guest's copy with no state at all, later read it 4.7 s old while her
  state of the nearby host was 0.5 s old.
- Asking for every copy each frame (41408, tried, since removed) held her state of the copy at 0.3 s.
- Same chest and witness, warnings spent, witness perceiving the host unasked: a guest's theft wrote no bounty in 5 of 5
  runs with nobody asking and did in 2 of 2 with `wait_seen` just before. The host's own unasked theft wrote one.
- `guest-theft-witnessed` (removed) passed on a stale sighting: the guest walked out of the witness's view to the chest,
  and a state under 2 s old still counted. With a fresh ask at the theft that is correctly unseen; `guest-theft-aggro`
  stages the theft in view.
- A value 200 chest theft raised the bounty by 1, and one of value 100 by 1 (8 to 9). Not explained.
- `SetPlayerReportCrime` (+0xBEC bit 2) ends StealAlarm when clear. Whether the duo's characters start with it clear
  was not read: `report_crimes` logs it now.
- Harness: a frozen NPC stops detecting (its age only grows). After a hot reload, states of existing copies went stale
  and `Judge` logged nothing until a save load; suspected, not proved: the copies lost their player flag.

## The steal warning (2026-11-13)

Read in IDA. `Actor__StartStealWarning` (37556) clears the owner's run-once package, makes a type 34 package with
procedure 40 (+0xD8), sets its location (`PackageLocation` 29811, `0x140690870`) and target
(`PackageTarget__SetReference` 29855, `0x1406908ba`, type 0 with the ref's handle at +0x8) to `g_thePlayer`, puts it
on the owner (`PutCreatedPackage` 37570) and counts the party's warning (`PlayerCharacter__CountTheftWarning`, +0x6D8).

Procedure 40 is `AIProcess__ProcStealWarning` (39673), from `UpdateHighProcessAI`'s procedure switch:

```
timer (high process +0x200) counts down; out of time: StartAlarm (37554) on the owner's theft
not at the package location: travel to it (walk; run when high process +0x278 is over 500 squared)
not facing g_thePlayer (Actor__IsFacingRef 37250, 0x14071846b): TurnBodyToPoint (37811) to its position
then once: owner +0x100 = g_thePlayer's handle (12325), say topic 38 (Steal) to g_thePlayer (39333),
    play default action 55 (39255), and for each theft (type <= 1) on the owner's crime list (extra 0x34):
    Confiscate (16120) what the crime's owner (+0x40) owns from g_thePlayer to the owner (or its +0x168's +0xD0),
    free the crime; nothing is reported
```

The package ending with the theft still listed (the item kept: no given-back) reports it in `EndInterruptPackage`
(37474) and alerts the guards, the bounty a warned theft gets.

`Confiscate` (16120) is (items, from, to, owner filter, every stolen item, show): the 4th is a form compared with
each stack's owner (0x14023b35a). Our hook typed it `uint32_t`, cutting the pointer, so before 2026-11-13 a warning's
given-back found nothing, the host's own included.

Coop: every step names `g_thePlayer`, never the package's target, so a guest's warning faced, warned and took from the
host's player. `CrimeBridge` swaps those seven calls (by Address Library ID and offset, each checked to call the
callee) to put the guest's copy in the player's place: in 37556 inside `Judge`'s criminal scope, in procedure 40 while
the running type 34 package targets a player's copy (`HookWarningStep`). The given-back from a copy finds nothing (a
copy's items keep no ownership), so the host sends it (`NotifyCrimeConfiscation`: owner, to). Since a copy's item
changes are not sent (its items are its owner's part, 2026-11-19), the guest's game no longer runs Confiscate on its own
player: `CrimeService::GiveBack` puts each stack the owner owns into the owner (`ContainerTransfers::Propose`, the
put the container menu makes), once the owner's copy is there (kept pending while that spawn waits), and the host moves
it from its copy of the guest (`HostEngine::TransferContainer`). Running 16120 on the guest's player instead took the
bottle off the guest and put it in the owner's copy, which nothing sends: it was lost (2026-11-29).

Measured on the duo (`guest-theft-warned`): Orgnar walked to the guest's copy, the guest's game gave the bottle back
to Orgnar (both games: 0 on the guest, 1 on Orgnar), warnings 1, bounty 0, 7 s after the theft.

Where the given-back goes (read in IDA 1.7.104, 2026-12-19). Procedure 40 confiscates into the warning actor's vendor
faction's merchant container (`Actor +0x168` in 1.7.104, CommonLibSSE-NG's `vendorFaction` at 0x160; `TESFaction +0xD0`,
the faction's VENC). Without a vendor faction it confiscates into the actor itself (0x140718598). The vendor faction is
computed on a timer (`calculateVendorFactionTimer`), so it can still be null. Orgnar's is
`ServicesRiverwoodSleepingGiantInn`, VENC 0x78C0F, the inn's merchant chest. `Justice::Seize` sends whichever
recipient Skyrim chose, and the host deposits there. Of the five `guest-theft-warned` runs on 2026-12-19, two
(165148, 180643) timed out at the give-back with guest 0 and Orgnar 0. The other three reached Orgnar.
Those two runs did not read the chest: that the bottle went there is inferred from this reading, not measured.
The scenario now reads Orgnar and the chest before and after, and expects the guest -1 and their total +1.

Who warns (measured 2026-12-20, runs `20261220-105034` and `20261220-105335` on pair 2). The bar's bottle (ref 33288)
has no owner of its own, so it is its cell's: `RiverwoodSleepingGiantInnFaction` (35D44), which Orgnar and Delphine
both belong to. `ProcessLists__FindStolenOwnerActor` (41335) takes the first high-process member, so either can be
the warning's actor. In both runs it was Delphine: she ran the type 34 package, walked from the far room to the
guest in 9 s (2 s when she stood near) and the bottle went into Delphine herself (she has no vendor faction),
while Orgnar sat in package 18 with nothing. The earlier runs of that day failed with guest 0, Orgnar 0, chest 0
for that reason (`20261220-101057`, `-101910`, `-102455`, `-103420`). The scenario counts the inn's three holders
(Orgnar, Delphine, the chest) together, and passed with both rounds on pair 1 (`20261220-105735`, Delphine again,
and `20261220-110146`).

How fast it comes (read on 1.7.104, 2026-12-29). `+0x278` is the squared distance to `g_thePlayer`, written each update by
`UpdateHighProcessAI` (39637, `0x140704D8D`, from 19824), so the innkeeper ran to a guest whenever the host stood across the
room. Measured at the bar with Orgnar warning: three of three walked to the host's player in 10 to 12 s, and three of
three ran to a guest, caught on the bar's end (-1320, 112) and stood there about 7 s before they were beside the guest.
Two more, in `guest-theft-warned`, still ran on the spot after 30 s, 86 units from the guest, the bottle not taken.
`Justice::Warning` gives the step the thief's distance: then three of three walked all the way to the guest (eight of
eight `guest-theft-warned` rounds passed). Separately, in two of eight thefts by the host Delphine's
warning gave way to her own package (182086) and nothing was taken back: Skyrim's own or not is not measured.

In a scene the warning never runs (measured, not read): with Orgnar in his bar scene (`BCF05`, with Delphine) the type
34 package was replaced before its first step, for the host's own theft as for the guest's, and the theft was reported
(bounty 5, item kept). Which call replaces it was not read. The scenario stops the scene first (`stop_scene`).

## The guest's thefts at Orgnar's bar (playtest 2026-11-13)

The guest held E on the bar's bottles; each was picked up, not grabbed (`physics.md`, "Woken still"), so each was a
theft. On the host: seven `Party crime` judgements and seven `StealAlarm` calls, no bounty. On the duo, same bar, the
same build, from warnings 0 (reporting on, `crime read`): the guest's first seen theft raised `TheftWarnings` to 1 and
no bounty (the warning, to the host's player); its second added 6 in both games, and Orgnar and Delphine went for the
host (inferred, not read: the warning count stayed 1, so the owner's own check missed it and a witness's caught it). Which of the playtest's later five any NPC saw is not known: the log has no
detection readout. With warnings skipped for a guest (measured, same bar, warnings 0, Orgnar seeing the guest at level 17):
the first theft added 5 in both games and the warning count stayed 0 (`guest-theft-at-bar-bounty`).

## Placed items can inherit the cell's owner (2026-12-19)

On 1.7.104, CommonLibSSE and CommonLibSSE-NG identify 20194 as `TESForm* TESObjectREFR::GetOwner() const`.
At 0x140300440 it takes the reference in RCX and returns the owner in RAX. It reads ExtraOwnership first.
Actors stop there. Other references can inherit a linked door's owner. For eligible bases (excluding furniture,
doors and activators) it then tries the encounter zone and finally the cell at +0x60 (0x140300527).
`PlayerCharacter::PickUpObject` (40533) calls 20194 at 0x14074C700 before testing the taking player's
permission with `IsAnOwner(player, true, false)` at 0x14074C71D.

The Sleeping Giant's 33288 and Vilemyr Inn's 9E63D, 9E63A, 9E5C2 and 9E572 lack XOWN. Their cells 133C6
and 13A5C belong to the inns' factions. Our `GetOwner` reads only the reference's own ExtraOwnership, which
world edits need. Using that read for theft skipped the guest's request flag and the host's alarm. Both
now use `ResolvedOwner` (20194). GameTests `[cell-owner]` checks that the guest's flag raises the
host's alarm with that owner. The two reads have no fast test. The picked stack itself still has no explicit owner at the request.

## A created item's theft names its owner (2026-11-07)

Read in IDA. The player's pickup is `PlayerCharacter::PickUpObject` (40533), not `Actor::PickUpObject` (37521). With
an owner the player is not (`IsAnOwner` 20210), it picks the reference `StealAlarm` gets (0x14074C7CE):

```
item has a source file, form flag 0x1 or extra 2 (a plugin's) -> the item itself
else (a created item)  -> ProcessLists__FindHighOwnerOf (41382, our name): the first high-process actor, any cell,
                          owning the item and dealing in it (Character__DealsInItem 37382: any non-key item for a non-vendor)
                          none -> no StealAlarm, the item is only marked stolen
StealAlarm(player, that reference, base, count, 0, the item's owner form, true)
```

`IsAnOwner` (20210) on an actor reference reads only its own `ExtraOwnership`; with none it answers true
(0x140300EA3). `Actor::PickUpObject` (37521, NPCs) alarms with the item itself, then frees a created one
(`GarbageCollector::Add`, 0x14068B5B7).

Measured on the duo (`guest-steals-created-item` (now `guest-theft-bounty-message`), before the fix): the guest's alarm named the owner's copy (sent by its
session id) and the host's `Judge` stopped at its permission recheck, `IsAnOwner(owner NPC, player)` true: "the party
owns it", no log line before 2026-11-07. The item's session id never mattered: the item is not on the wire.

The fix: a theft carries the owner form `StealAlarm` was given (`CrimeRequest::Owner`). For a theft naming an actor,
`Judge` skips the ownership recheck and the same-cell check (41382 reads every loaded cell; `CrimeRules::ChecksFor`),
asks only that the actor is loaded (has a process), and passes the carried owner to `StealAlarm` (`AlarmOwner`: an
actor's `GetOwner` is not the item's). `FindHighOwnerOf` already checked that the actor owns the item.

## Who an NPC fights for a party crime (2026-11-10)

Read in IDA. Every reaction names the host's player, so `HostAggro` must tell an NPC fighting the party for a crime
from one fighting it for anything else; then `PartyThreat` sends it to the nearest player. What the engine leaves on
an NPC that knows a party crime:

```
FactionEnemy     crime faction +0x58 bit 3 (24504): a violent crime, 37679's SetPlayerEnemy, an escape
Victim           extra 0x34 kPlayerCrimeList: the crimes against this actor
                 (Crime__Release 42503 unlinks a crime from its victim, crime +0x08; ExpireOldCrimes 41350)
AngryWithPlayer  +0x204 bit 0x800 (37463): a theft's owner alarm (39651), a pending-crime witness (39631)
Witness          the crime's witness array (+0x28, count +0x38; Crime__AddWitness 42506, Crime__HasWitness 42505):
                 every alarm (37422, 37423, 37425-37428), Actor__StartAlarm, ProcessPendingCrime and each guard
                 AlertCrimeResponders (39695) alerts; KnownCrime (41354) with criminal = g_thePlayer finds it,
                 asked per crime type 0-6 (41350 walks 7 lists; 41354's own guard accepts 7, past the lists)
```

`CriminalInterest` read only the first two. A theft's witness is angry and nothing else for a nonviolent crime,
and a guard answering the alarm is only on the witness list: 39695 calls `StartCombat(guard, g_thePlayer)` for the
crime the player is fleeing (player +0xB18), else `StartAlarm` (an assault or an alarm package on the criminal).
So those fights were not crime fights and kept Skyrim's pick: the host, wherever the thief stood (the user's
playtest, 2026-11-08). Now all four count (`CrimeRules::PartyIsCriminalTo`); the witness walk runs only when the
cheap three are clear. `HookCrimeAttack`/`HookCrimeReaction` read the same answer, so such an NPC also sees every
copy as the criminal and puts it among its targets. An alarm package walking to the host ends in the arrest
(40076), which is the party's: unchanged.

## Every player hears the bounty (2026-11-10)

Read in IDA: `Character__ReportCrimeAddBounty` (37679) writes the bounty (crime +0x58) and, when it is non-zero,
shows `"%d %s %s"`: the bounty, `sAddCrimeGold` (378208, "bounty added to"), the faction's name, queued
(`SendHUDMessage::ShowHUDMessage` 52933). Only for the player, so only the host's game showed it; a guest's game got the
totals through `NotifyCrimeState` and `ApplyGold` (vfunc 0xB5), which shows nothing. `PlayerCharacter::SetEscaping`
(40660) shows the same line for a jail escape; not relayed.

Measured on the duo (`guest-theft-bounty-message`, before the fix): the host showed "5 bounty added to Whiterun",
the guest's HUD showed nothing, both held a bounty of 5.

The fix: the host hooks 37679 and keeps each report naming its player with a bounty (`CrimeReport`: faction,
bounty); `HostCrime` sends them in `NotifyCrimeState.Reports` with the totals, and each guest shows the engine's line
(`CrimeBridge::ShowReport`). A report is shown once, never resent with a snapshot.

## Pickpocket (2026-11-08)

Read in IDA. A sneaking player's Activate on an NPC opens `ContainerMenu` in mode 2 (`TESNPC::Activate` 24715,
0x1403C0C7B: the race allows it, the NPC is not attack-on-sight and was not caught on before). Each take or place in that
menu is `ContainerMenu__TransferItem` (51141):

```
mode 2: AttemptPickpocket(player, victim, entry, count, taking) (40654), false: nothing moves
    chance = ComputePickpocketSuccess (26379), clamped to fPickPocketMinChance..fPickPocketMaxChance
    roll < chance: stat, skill advance, true
    else, not jailed (+0x728 prison faction): Actor__PickpocketAlarm(player, victim, 0, 0) (37423); HUD line; false
taken: victim->RemoveItem (Actor::RemoveItem 37797 -> TESObjectREFR::RemoveItem 19689), reason kSteal, to the player
```

`Actor__PickpocketAlarm(criminal, victim, item, count)` makes a crime of type 1 on the victim, forces detection both ways,
starts its alarm, asks the witnesses, and the victim reports it (`ReportCrimeAddBounty`), angry with the player. The
player's caught try passes no item and count 0: nothing was taken. (`TESNPC::Activate` passes an item only for an NPC
pickpocketing, 0x1403C0BA9.)

What SkyrimCoop does: the take is a container transfer like any guest's menu take (`ContainerTransfers`, Steal), so the
host moves it and both games apply it once. The caught alarm goes to the host naming only its victim (`HookPickpocket`),
and the host raises it on its NPC with no item (`CrimeBridge::Judge`). Before 2026-11-08 the guest's hook, the request's
check and `Judge` each wanted an item and a count, so a caught pickpocket never left the guest
(`guest-pickpockets-lucan`; `guest-pickpocket-party-alarm` (now `guest-pickpockets-lucan`) drove 37423 with gold and 5, a shape the game never makes).

## A hidden guest's theft judged by who sees the host (playtest 2026-11-22)

Every look on the theft path, read in IDA (37422, 41335, 38094, 39557, 39631, 37554, 39651, 39361, 39695, 37534,
42506, 42507, 37757), with whose body it reads in coop. `Judge`'s scope (`HookProcessKnowledge`, 39515) turns a
knowledge read of `g_thePlayer` into the guest's copy, on that call stack only.

```
step                                         reads                           coop reads
1 owner actor (41335)                        highest detection of the        the copy (scope)
    owner NPC / faction member, high         player by ANY high actor (41408)
    process; none: a unique owner NPC's      + item weight factor > 0
    actor, seen or not; else return
2 owner sees (0x14068219c)                   detection(owner, criminal)      the copy (scope)
    yes: warning (37556) or StartAlarm
3 stole-today (+0xE8 bit 0x8000)             written on the criminal         the host's player
4 witness loop (38094, 0x14068265b)          detection(each, criminal)       the copy (scope)
    each high actor, no range: AddWitness,
    SetPendingCrime, seen or not
5 seen: bounty (37679), guards (39361)       distance to the criminal's      the host's place
                                             position, no detection          (party rule: the arrest)
--- StealAlarm returns, the scope ends ---
6 ProcessPendingCrime (39631), each          detection(it, crime +0x0C)      THE HOST'S PLAYER
    witness's next update                    at priority 3
    seen: ShouldAttack (37534: angry, enemy faction, reaction) -> assault; else StartAlarm (alarm package 21)
    not seen: RemoveWitness (42507) once it holds states of criminal and victim (37757)
7 the alarm package (39651)                  no detection: this witness      the host's player
    owns the theft and the target stole      owns it, target's stole-today
    today: SetAngryWithPlayer, assault
    else: walk to the target (40076): no bounty in its faction ends it
```

In vanilla the criminal is the thief at every step. In coop steps 6 and 7 read the host's player, whose detection
the greeting pass keeps fresh, so a guest's theft nobody saw is judged again by who sees the host.

Step 1's unique owner is `TESNPC::GetUniqueActor` (24684), a base -> actor map. `Actor::InitItemImpl` puts every actor
of a unique base in it (`TESNPC__RegisterUniqueActor`), a `placeatme` clone too, and an actor's `Predestroy` erases its
base's entry, whichever actor it held (24683, skipped for a temporary form, flag 0x4000). So once a clone of Orgnar
is deleted, a theft of his unloaded items finds no owner actor and no crime faction: StealAlarm skips the witness
loop and nobody charges it, until Orgnar loads again (measured 2026-11-29: `GetUniqueActor(13479)` null after the
theft controls, a guard seeing the theft at level 64 and no bounty). Scenarios stage clones of unique NPCs, so a
fixture that needs an owner off its cell owns the item by a non-unique NPC that is there (`guard_arrest`: the guard).

Measured on the duo (Sleeping Giant Inn, Orgnar's chest behind a closed door, `crime_watch`; no warning, bounty 0
and stole-today set in all four):

| case | thief hidden | other player | what the NPCs did |
|---|---|---|---|
| A | guest | host at the bar, seen | Orgnar: alarm package at 0.85 s, angry and fighting the host at 2.0 s; Delphine joins at 2.85 s, not angry |
| B | host | guest at the bar, seen | nothing (the vanilla path) |
| C | guest | host hidden too | nothing, nobody left a witness |
| D | guest, chest owned by an absent NPC | host at the bar, seen | Orgnar: alarm package 0.86-2.0 s, ends; no anger, no fight; he stays a witness |

So the attack needs three things: a witness that sees the host (step 6), that witness owning what was stolen, and
the stole-today flag (step 7). A non-owner only walks up and stops, but stays on the witness list
(`CriminalInterest`'s Witness). Scenario: `guest-hidden-theft-host-seen` (case A).

The fix: the bridge hooks 39557 and remembers, by the witness's process, the crime it set inside `Judge`'s scope and
that guest's copy (`CrimeRules::PendingCriminals`). Its 39631 hook runs the witness's look in the same scope when the
witness still holds that crime, and a 37757 hook redirects that function's lookup in the scope too (it reads the
knowledge through 39514, not 39515, and 39631's unseen drop waits on it, 0x1407041c7), so step 6 reads the copy: unseen, the witness drops the crime and leaves the witness
list, as in vanilla; seen, its alarm still names the host's player and the party rule picks the nearest. A copy gone by then (the guest left) drops the crime and removes the witness (42507), as 39631's unseen path does. Every alarm (theft, pickpocket, assault, murder, trespass, werewolf) sets
its witnesses' crimes through 39557 in that scope. Tests: UnitTests "A guest's pending crime is looked at from the
guest's copy", GameTests "A guest's hidden theft is not judged by who sees the host" and "A guest's seen theft alarms
the NPC that saw it".

## An open shop: the player's trespass rule (1.7.104, 2026-11-29)

Found by `dialogue-guest-barter-earns-speech` (now `dialogue-guest-placed-barter-reopens`): the guest activated Belethor's copy at noon and no conversation opened.
Read in IDA unless marked; IDs are Address Library IDs.

```
Actor::Update (37348), every frame
  Actor::UpdateTrespassing (37578)        player only; any other actor's kIsTrespassing cleared
    kIsTrespassing (Actor +0x204 0x1000) = TESObjectCELL::IsTrespassing (18909, cell, player):
      the player reports crime            PlayerCharacter +0xBEC bit 4 (Game.SetPlayerReportCrime 55578)
      and the cell has an owner           18982
      and not public                      cell flags +0x40 bit 0x20 (Cell.SetPublic 19014)
      and not opened by its owner         bit 0x40 (CommonLib kHandChanged), set by 19015
      and IsAllowedByOwner (18908) no     the owner itself, a faction rank at the cell's rank, or for the player
                                          GetOwnerFriendship (40669): a friend of the faction's members
```

- **Who opens a shop:** `SetDoorCellsOpen` (12981, `teleport, door, unlocked`) sets bit 0x40 (19015) and clears warn to
  leave 0x200 (19017) on both cells of a load door that have an owner. Its callers: `UnlockOwnedDoor` (39105: the
  owner's package start, `EvaluatePackage`, `UnLockOwnedDoorsInCell`), `LockOwnedDoor` (39106, false), papyrus
  `ObjectReference.Lock` and the console's `Lock`/`Unlock`. A picked lock (20226 alone) does not open the cell.
- **The friend map** (`PlayerCharacter` +0x460, `TESFaction*` to four counts by relationship level) is filled only by
  papyrus `Actor.SetRelationshipRank` (37674 adds and removes the actor's `kCanBeOwner` factions) and the save.
- **The save keeps** a cell's flags `& 0x260` under change flag 2 (`TESObjectCELL::SaveGame` 19133 / `LoadGame` 19134).
- **The greeting:** `TESNPC::Activate` (24715) picks the actor's greeting (19519, 25541) before `SetDialogueWithPlayer`
  (37200). When its info has the goodbye flag and exactly one response (35222 true, 35223 false), the line is only said
  (`SayLineToPlayer` 37367) and Activate returns. Read in Skyrim.esm: info 88739 is such a greeting (goodbye,
  `IsTrespassing == 1`, the shared line `DGSharedTrespassNotSupposedToBeHere` 8875B). Measured: the guest's log shows its
  copy saying 8875B's voice file as the activate ran, and no ask to the host. That the engine took 88739 is inferred
  from that line.
- **Measured** (duo, Belethor's shop 165B3, owner faction 93B17, noon, harness `crime trespass_state`): both games'
  player reporting, not allowed, friendship 0, not public; the host's cell flags 0xD1 (0x40 set), the guest's 0x91;
  the host's player no trespasser, the guest's trespassing. `SetCellPublicFlag` on the guest ended its trespass at once.
  Inferred, not captured: the host's 0x40 came from Belethor's package unlocking his door (39105), the only owner path
  to 12981; a guest's copies run no AI. Both games booted fresh, so no save set it.

Fix: a cell's flags change (change flag 2) is a row (`FormChangeRows`, `kCellFlags`): live from the host's change
funnel, and always in a guest's cell-state answer (a guest's differing flags go back to the host's); the guest sets
them with 19014, 19015 and 19017. GameTests "A shopkeeper opens their shop on the host's game: a guest in it is no trespasser".

## A take-all that steals nothing, and what stole-today says (2026-12-05)

Read in IDA 1.7.104 (37422, 41335, 14988, 38305). A container menu's theft reaches StealAlarm only with a steal value
(`HookSteal`: no item and `total > 0`, from the takes `HookContainerTake`, on `ContainerMenu__TransferItem` 51141, saw
raise the menu's `StealValue`). An empty
chest's take-all just closes the menu: no theft, no `CrimeRequest`, nothing on the host. `guest-guard-arrest-fine`
failed that way twice on 2026-12-03, after `guest-container-theft-is-stolen` had emptied the test-room chest (measured:
that order reproduces it, no `Party crime` line on the host).

StealAlarm's order on the way (37422):

```
owner actor (41335): needs the highest detection of the criminal (41408) + the item's weight factor > 0;
    a container theft's crime has no item: GetWeight(null) is -1.0 (14988), so a detection of 2 or more
none and no unique owner actor (24684): unwitnessed stolen value, return          (stole-today untouched)
stole-today (+0xE8 bit 0x8000): set with the day when clear, unless 40600(player, 4);
    already set from another day, cleared instead (+0x682329)
warning (37556) or StartAlarm; the witness loop only when the crime has a faction and its criminal is
    not deleted, disabled or dead (38305)
```

So stole-today still clear after a seen theft (the harness's `actor_state`) does not say where it stopped: before
its owner actor, never run, `40600(player, 4)`, or a stale day, the last two going on to the crime.

## An arrest greeting cut short is resisting arrest (2026-12-07)

Read in IDA, caught with a probe on `TESFaction::SetPlayerEnemy` (24505). Once a theft adds a bounty, the guard's alarm
reaches its target and force-greets (40076, the arrest). If that greeting ends unanswered (here: a `moveto` of the
guard, `guest-ivarstead-jail-mouse` staging its next theft), the guard says `DGCrimeResistArrest` (2C169) and its
script calls `Actor.SetPlayerResistingArrest`, which makes the crime faction a player enemy (0x1406844C6). From then
on `ShouldAttack` (37534) answers yes for any guard of that faction:

```
target is the player, no 0x8000 on it:
    guard (+0xE8 0x40000000) and (player escaping, PlayerFlags +0xBE0 bit 0x40 (+8 on 1.7), or faction enemy 37429)
        -> attack
    angry (+0x204 0x800) -> attack
    else aggression and reaction (37667)
```

Vanilla does the same when a player walks off the arrest.

## Owners, relationships, the faction's enemy flag (2026-12-11, IDA 1.7.104, read)

- **A temporary owner is refused.** `ExtraDataList::SetOwnerForm` (11609) does nothing for an owner whose form id is
  temporary (`TESForm::IsTemporaryFormID`), unless the thread's byte at TLS +0x5D8 is set (tested first).
- **Relationships are kept by base.** 24075 and 24084 key the `BGSRelationship` map on the two forms' ids (the
  smaller in the low half); Papyrus `Actor.SetRelationshipRank` (54759) passes the two actors' base objects
  (`Actor`+0x40).
  24075's third argument is the record's level, not the Papyrus rank: 0 lover to 8 archnemesis (CommonLibSSE-NG
  `BGSRelationship::RELATIONSHIP_LEVEL`), and 4 (acquaintance) makes no record and removes an existing one
  (`0x1403A4CD0`, `0x1403A4D0A`). 54759 maps its rank first through 24074 (`0x140A029ED`), which looks it up in the
  table at `0x14209A548` (4, 3, 2, 1, 0, -1, -2, -3, -4) and answers the index, 4 for a rank not listed. A story rank
  the guest's game applies itself goes through the same mapping (`4 - count`, `Code/adapters/Scripts/Rewards.cpp`):
  passed as it was, a wedding's rank 4 was level 4 and did nothing (20261220-055326-marriage-is-the-partys). *Read
  2026-12-20 from the unpacked executable's disassembly. Not journaled: IDA closed.*
- **Stolen items a quest holds are passed over.** 16120 skips an extra list with no owner (`0x14023B31E`) or with a
  quest-object alias (`ExtraDataList::HasQuestObjectAlias`, `0x14023B327`); the owner filter follows (`0x14023B35A`).
- **The player-enemy flag is the faction's own.** `SetPlayerEnemy` (24505) writes only the faction's flag (+0x58 bit
  8) and the time (+0xFC), then 37668 on the player; Papyrus `Faction.SetPlayerEnemy` and the console call it, and
  none of them touches the player's crime-gold map. The read (24504) clears the flag itself once
  `iCrimeEnemyCoolDownTimer` hours have passed since it was set.
- **A cleared bounty keeps its entry.** `PlayerCharacter::ClearAllCrimeGold` (40653) zeroes the faction's violent and
  non-violent bounty and writes the entry back (insert or assign, `0x1407664B0`): the entry stays, at 0, and is made
  if there was none.
- **`ShouldAttack` reads the target's own flag.** 37534 reads the target's flags2 (+0x204) bit 0x8000 whoever the
  target is: at aggression 0 with an enemy reaction it answers yes only for a target with the bit (`0x14068C55C`),
  and for a player target with the bit the guard and `kAngryWithPlayer` tests are skipped (`0x14068C4A9`).
- **A reaction is cached until it is reset.** 37534 reuses an `ActorKnowledge` entry's reaction (+0x18) while it is
  not 4 (42714 fills it from `ComputeReaction` 37667). `Character::ResetKnowledgeOfActor` (37668) sets it to 4 in every
  entry the actor holds and, with `true`, in every high actor's and the player's entry about it.
- **A broken pick, or the unlock, rolls the crime.** 51981 has two callers: `DamagePick` (51975), once for each pick
  that breaks (a caught player's menu closes), and `Unlock` (51968), once and only while `reported` (+0x121) is
  clear (`0x14094F15C`). Nothing calls it while the pick only turns.

## What SkyrimCoop does about it

The party rule (`party-model.md`, Crime): one player's crime flags the whole party, and a hostile NPC attacks whoever is
near it.

- `CrimeEngine::Player` applies `PlayerShift` (above).
- A guest's crime is the host's player's in the engine, as Skyrim needs: record, bounty, alarm, arrest and the angry flag.
  `HookCrimeAttack` / `HookCrimeReaction` make every party body equally hostile to an NPC that knows a party crime.
- Who it attacks: `HostAggro` counts an NPC fighting a player as a party fight, for a crime or any other reason (since
  2026-11-17, `combat-targets.md`, A fight with one player is the party's; before, only `CrimeBridge::PartyIsCriminalTo`), so `PartyThreat` picks by distance, first pick at once. In such a fight a player the NPC sees is a target
  without having hit it (`CanTarget`): the combat group showed the guest known at detection 60-100 with stealth points
  left, which the damage rule turned away. The 1.2 switch ratio still applies, so a nearly equal distance keeps the target.
- `CrimeService` holds a guest's theft 0.5 s, asking every witness each frame (41408), then judges: the greeting pass
  does this for the real player, and a copy's state has to be fresh in that one call. Actions after it wait behind it;
  a lock check is answered at once.
- A witness's later look at a guest's crime (39631) is at that guest's copy ("A hidden guest's theft" above).
- A guest's seen theft is warned like the host's (2026-11-13, "The steal warning" below): the warning's calls that name
  `g_thePlayer` get the guest's copy, and the given-back runs on the guest's game.
- The fine (`PayFine` 40659) drops each party body as a target of every combat group (41340 -> 46875); an NPC fighting
  one keeps its controller and picks again. `HostAggro` counted that NPC as a party fight, so the party rule answered
  "enemy" and it took the copy back: the bridge lists the paid hold's NPCs that were fighting a party body
  (`TakeFinedFighters`, `FinePaidEvent`), and `HostAggro` leaves them out until they leave combat. Their engine then
  picks as for a fine in single player. A copy's held group was the other half (`combat-targets.md`, "A player's copy":
  `ShouldAttack`'s attacker term).
- Tried and removed: remembering which guest did a crime and running 39631 / 39651 in its scope so only that guest was
  attacked (wrong for the party rule, and one alarm can hold several players' crimes).

## IDs

| ID | Name (ours) | What |
|---|---|---|
| 37422 | Actor::StealAlarm | the theft judgment above |
| 37423 | Actor__PickpocketAlarm | a caught pickpocket's alarm; the player's names no item |
| 40654, 26379 | PlayerCharacter::AttemptPickpocket, AIFormulas::ComputePickpocketSuccess | the pickpocket roll |
| 51141 | ContainerMenu__TransferItem | a container menu's take or place; pickpocket first in mode 2 |
| 40533 | PlayerCharacter::PickUpObject | the player's pickup: a created item's alarm names its owner actor |
| 37521 | Actor::PickUpObject | an NPC's pickup: StealAlarm with the item, then a created one is freed |
| 20210 | TESObjectREFR::IsAnOwner | an actor reference with no ownership reads as anyone's |
| 41382 | ProcessLists__FindHighOwnerOf | a created item's owner among the high-process actors |
| 37382 | Character__DealsInItem | false for a key; a vendor's buy list |
| 41335 | ProcessLists__FindStolenOwnerActor | owner actor in high process |
| 41349 | ProcessLists__AddPlayerCrime | keeps only the player's crimes |
| 42502 | Crime__ctor | crime record, criminal +0x0C, faction +0x60, bounty +0x58 |
| 37679 | Character__ReportCrimeAddBounty | writes the bounty (ModCrimeGold 0xB6), HUD line; hooked: `CrimeReport` |
| 378208 | gGameSetting_sAddCrimeGold | the HUD line's "bounty added to" |
| 40660 | PlayerCharacter::SetEscaping | an escape's bounty, the same HUD line |
| 41354 | KnownCrime (coop_RealKnownCrime) | a player crime this witness knows (`CriminalInterest`'s Witness) |
| 42505, 42506, 42507 | Crime__HasWitness, Crime__AddWitness, Crime__RemoveWitness | the crime's witness array |
| 38094 | ProcessLists__GatherCrimeWitnesses | every high actor, no range: StealAlarm's witness candidates |
| 37757 | Actor__FindKnowledgeState (ours) | a witness's detection state of a target, no request |
| 42503, 41350, 37675 | Crime__Release, ProcessLists__ExpireOldCrimes, Actor__ForgivePlayerCrimes | crimes leave victims' lists, angry cleared |
| 37554 | Actor__StartAlarm | witness's alarm or assault on the criminal |
| 39651 | AIProcess__UpdateAlarmPackage | a running alarm assaults its target |
| 39631, 39557 | AIProcess__ProcessPendingCrime, AIProcess__SetPendingCrime | a witness's deferred judgment; both hooked (`PendingCriminals`) |
| 40076 | AIProcess__ConfrontAlarmTarget | alarm at its target: arrest, or assault |
| 39632 | AIProcess__UpdateGreetAndPlayerDetection | keeps detection of the real player fresh |
| 37463, 37429, 24526 | Actor__SetAngryWithPlayer, Actor__CrimeFactionIsHostileNow, TESFaction__PlayerEnemyIsActive | what makes a witness attack |
| 39359, 40079 | ActorProcess::unk_Assault_39359, AIProcess__StartAssault | the assault gate and StartCombat |
| 37556 | Actor__StartStealWarning | first-theft warning package to g_thePlayer |
| 39673 | AIProcess__ProcStealWarning | procedure 40: reach, face, warn, take back (all on g_thePlayer) |
| 39674 | AIProcess__ProcSayWarning | procedure 20: says topic 38 / 41 to the process target |
| 37250, 37811 | Actor__IsFacingRef, Character::TurnBodyToPoint | the warning's facing |
| 39333, 39255 | AIProcess__SayTopicTo (named from its callers, body not read), AIProcess__PlayDefaultAction (read) | the warning's line and its take animation |
| 29811, 29855 | PackageLocation__SetReference, PackageTarget__SetReference (both read) | the warning's location and target |
| 16120 | coop_RealConfiscate | (items, from, to, owner filter, all stolen, show): the given-back and the fine's |
| 39155 | ActorProcess::GetPackageThatIsRunning (read) | run-once package, else the current one (+0x20) |
| 39361, 39695 | ActorProcess__AlertNearbyToCrime, ProcessLists__AlertCrimeResponders | guards respond |
| 40650, 40652 | PlayerCharacter__AddUnwitnessed/WitnessedStolenValue | stolen-value stats, +0x428 |
| 37764 | Actor::RequestDetectionLevel | fresh detection level or -1000 |
| 14988 | TESForm::GetWeight | -1.0 for no form: a container theft's owner needs detection 2+ |
| 38305 | ActorPtr__IsLiveCriminal (ours) | not deleted, disabled or dead: StealAlarm's witness loop gate |
| 42702, 42712 | ActorKnowledge__GetFreshDetectionState, request | freshness rule |
| 39763 | HighProcessData__FindKnowledge | knowledge lookup without creating (harness `knowledge`) |
| 41408 | ProcessLists::RequestHighestDetectionLevelAgainstActor | asks every high actor about one target |
| 40641, 40655 | PlayerCharacter::GetCrimeGoldValue, GoToPrison | where the player's crime offsets were read |
| 55578 | papyrus::Game::SetPlayerReportCrime | +0xBEC bit 2; StealAlarm and the other alarms return early when clear |
