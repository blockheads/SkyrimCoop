# Combat damage: who reaches DoDamage, fleeing, a cut pair's blow

Read in IDA on 1.7.104, 2026-12-07, for one question: what `HookDamageActor` (`Actor::DoDamage` 37335) needs to know
to become "tell whoever: I damaged you". Journal `docs/re/journal/1.7.104/agent-combat-re.tsv`. References searched
first: CommonLibSSE-NG (`Actor::DoDamage`, `CombatController::IsFleeing`, `CombatState`, `MiddleHighProcessData`,
`TESPackage`), PapyrusExtender (`CalcDoDamage` thunks on the two fall-damage calls), Precision (`DealDamage`). No mod
handles flee state or a cut pair's blow. Q1 to Q3 were read, not measured; what the duo then showed and what was built
from it is at the end (As built).

IDA's byte search returned nothing (not even bytes read in the listing), so the field writers below were found with
`objdump -d` of `SkyrimSE_1.7.104_unpacked.exe`, every store to the field's displacement.

## DoDamage's fourth argument is not a kill move

`DoDamage(actor, damage, hitter, bool)` 0x1406797C0. CommonLib names the bool `a_dontAdjustDifficulty`, and the code
agrees: the difficulty multiplier (26503) is applied unless the bool is set *and* the multiplier is 1 or more. Of all
callers only the landing's fall damage (0x1406B226B) passes 1. Our signature (`Functions/Actor.h`, `aKillMove`) and
`GameplayFormulas::CalculateRealDamage`'s disabled branch ("may not register the kill for others?") are named after
something it is not; that branch is the engine's real rule, so the copy's `HealthChangeEvent` overstates fall damage
on a difficulty below Adept. Kill moves never reach DoDamage with anything but 0 (below).

## Q1. IsFleeing (37577)

```
Actor::IsFleeing 0x140691AA0
  1. controller = Actor+0x160 (CombatController)
     controller && !inactive(+0x43) && !ignoringCombat(+0x42)
       -> return controller->state(+0x8)->isFleeing(+0x4)        (0x140561300)
  2. process(+0xF8)->middleHigh(+0x8)->isFleeing(+0x32B)        (0x140723600)
       -> true
  3. process's running package, TESPackage+0x24 (packData.packType)
       == 22 Flee or 10 FleeNotCombat -> true
```

Who writes each:

- **`CombatState+0x4`**: only the combat behavior tree's Flee context: `CombatBehaviorContextFlee__Enter`
  (0x14089ED20, and the context node 48723 at 0x1408A7116) sets it on the tree's current controller, `__Leave`
  (0x14089ED80) and 0x1408A75F0 clear it. All byte stores to `+0x4` in the combat code range. The tree steps only in
  `CombatBehaviorController::Update`, reached only from `Actor::UpdateCombat` (38565), which a copy skips
  (combat-targets.md, "A copy's combat"). A copy's controller (`CopyCombatGroups::Hold`, a player's copy's too) is
  never stepped, so its flag stays as built: zero, inferred from the constructor not being read.
- **`MiddleHighProcessData+0x32B`**: two stores in the binary. `AIProcess__SetFleeing` (0x1407235E0), called only by
  the Flee procedure's start (`BGSProcedureFleeExecState` 28529, 0x1404696E0) and end (28538), and a zeroing in
  0x1406FC830 (the process data's reset, inferred). A procedure runs only from `UpdateHighProcessAI` (39637), under
  `UpdateAI`, cut for copies (actor-ai-and-copies.md).
- **The package**: a Flee package (type 22) is made by `Actor::InitiateFlee` (vfunc 0xDD, 37555, 0x140690420) and put
  by `PutCreatedPackage`. Its six callers, all AI or script: `AIProcess__FightOrFlee` (0x1406F5730: an actor with no
  combat style flees instead of fighting; from `StartCombat` 38561 and `UpdateHighProcessAI`), `StartAlarm`,
  `StandardDetectionListener__ReactToDetection`, two more high-process AI updates (0x14070D2F0, 0x14072F1C0), and
  Papyrus/console `ForceFlee`. Fear spells are not a separate path: they lower confidence, read by the combat tree
  (inferred, `CheckShouldFlee` not read). Package type 10 comes from a form package (FleeNotCombat).

Readers (xrefs): `ShouldAttack` 37534 (a target that is not the player and is fleeing is not attacked through the
group term; combat-targets.md), `CombatTargetSelectorStandard`, `StartAlarm`, `fUnk_Attacked` 38626 (twice),
`ReactToDetection`, `UpdateGreetAndPlayerDetection`, `TESNPC::Activate` (talking to it), `CalmEffect`,
`MoveToHigh`, `CombatBehavior__ChanceHit` (0x1408B2D00, lower odds against a fleeing target), the `IsFleeing`
condition and Papyrus native. Each was read by name and call site only, not body.

On whom can it be true today:

- **Another player's copy**: no. Path 1 needs its combat tree to run, path 2 its procedure, path 3 a Flee package;
  a copy holds the do-nothing package (type 27) and `HookPutCreatedPackage` lets nothing else in (actor-ai-and-copies.md).
- **This game's player**: path 1 never (the player has no controller), path 2 and 3 only if a script `ForceFlee`s the
  player or makes it AI-driven with a flee package (inferred: nothing in `InitiateFlee` refuses the player).
- An NPC's copy does not go through the hook (it answers for players only).

The 2023 comment's "flee flag set on remote players" dates from when copies ran AI. **Conclusion: the hook is dead.**
Deleting it changes nothing for a copy; for the local player it would let a scripted ForceFlee read as fleeing, which
is what the engine means.

## Q2. Every path into DoDamage (37335)

```
HitFrame (anim event) -> HitFrameHandler 42828 -> SpendAttackStaminaAndHit 38603
    melee, bash, power attack, a kill move's blow        -> DealDamage 38627
ArrowProjectile 44218 (shooter an actor)                  -> DealDamage 38627
DealDamage 38627 -> ProcessHit 38586 -> DoDamage(hitter = HitData aggressor = attacker)
             \-> reflected damage: DoDamage(attacker, ..., hitter = target)

ValueModifierEffect 35086 (health, delta < 0) -> DoDamage(hitter = caster if hostile)
ProcessHit 38586, not through 38627:
  Explosion__ApplyToTargets 0x1407E62F2   hitter = explosion's cause (skipped on it)
  Actor::DoTrap1 37509                    hitter none
  Actor::TakeImpactFromBody 38185         HitData from the impact (aggressor not read)
  Projectile 44123 / 44204, non-actor shooter: InitializeArrowData, hitter none
  CombatBehavior__ChanceHit 0x1408B2D00   hitter = the fighter (its own combat AI)
  BSTaskPool task (ProcessHit queued off the main thread): any of the above, later
fall: TakeRagdollDamage 37336, move-finish sink 0x1406B2277   hitter none
Actor::Update 37348: drowning (player), harmful water          hitter none
BSTaskPool task 9 (destructible damage queued, DamageObject)   hitter none
```

| Path | via 38627 | via 35086 | hitter |
|---|---|---|---|
| melee swing, bash, power attack | yes | no | the attacker |
| arrow, bolt (actor shooter) | yes | no | the shooter |
| kill move's blow | yes (HitFrame) | no | the attacker |
| reflected damage | inside 38627 | no | the struck target |
| spell, enchantment, poison, shout effect, scripted spell | no | yes | caster, if hostile |
| explosion's own damage | no | no | the explosion's cause |
| trap, object-shot dart | no | no | none |
| body impact (thrown object, ragdoll) | no | no | not read |
| fall, drowning, harmful water, DamageObject | no | no | none |
| Papyrus `DamageActorValue` | never reaches DoDamage | | |
| kill move's death | never reaches DoDamage (KillActor / `EndKillMove` 38614 -> `QueueKill`) | | |

Papyrus `DamageActorValue` (54660) goes through `ActorValueOwner::ModActorValue` (vfunc +0x30, modifier 2), and
`ModActorValue`'s health path does not call 37335. Bleeding is a magic effect in vanilla (35086).

Another player's copy's replayed swing: its graph sends HitFrame here, 42828 checks only that it is alive, and 38603
runs for a copy (no hook stops it) -> 38627 -> 38586 -> 37335 with hitter = the copy. Its arrows, relaunched here with
the copy as shooter, take 44218 -> 38627 too.

**The hypothesis holds for weapon hits**: every swing and every arrow of a copy passes 38627 first, so
`HookDealDamage` can drop a copy's replayed blow on this game's player, and DoDamage no longer needs to tell it from
an effect. **What it misses**, the DoDamage calls with another player's copy as hitter that are neither 38627 nor 35086:

- an explosion caused by the copy (a relaunched fireball's or explosive arrow's explosion with nonzero explosion
  damage: `ProcessHit` with the cause as aggressor);
- a body impact the copy caused (Unrelenting Force ragdolls, a thrown object), if `InitializeImpactData`
  (0x1407F0330) records an aggressor: not read;
- `ProcessHit` queued off the main thread (`ShouldUseTaskQueue`), which runs later, outside any scope set by a caller.

None of these is a replayed swing, so whether each should apply here or be dropped is a design question, not the flag's.

## Q3. A cut pair's blow

Where a kill move's blow comes from: the attacker's clip's `HitFrame` annotation. `HitFrameHandler::Handle` (42828,
0x1407CCCC0) calls `SpendAttackStaminaAndHit(actor, leftHand, 1)` (38603); its target is the kill cam's target while
VATS runs for that actor, else `Actor_GetTarget` (38608: `ExtraForcedTarget` 0x9D, set only by the UseWeapon
procedure, else a reach search by the attack data 47272), else `CalculateCurrentHitTargetForWeaponSwing`; an NPC's
must also be its combat target (`+0x104`). Then `DealDamage` 38627. The victim's death is separate: its clip's
`2_KillActor` (`KillActorHandler` 42838) or `KillMoveEnd` (38614 -> `QueueKill`), never DoDamage.

After `YieldPair` (`EndPairs`, `EndKillMove`: instance gone, kill-move flag `+0x204`
0x4000 cleared), the blow can still fire: the attacker's graph keeps playing its clip until `pairedStop` takes
(kill-moves.md: dropped during the entry blend, flags 0xd04), and a `HitFrame` from it goes the whole way above,
through 38627. The event carries only its name and holder: no clip, no pair. 38603 may queue itself as a task when
off the main thread, the only "pending hit" there is (0x1406CBF45).

What the attacker still holds that says "this blow is the cut pair's":

- not the kill-move flag nor the instance: both cleared by the yield;
- not the attack data or attack state: 39004 sets attack state 1 for `pa_Kill` events and HitFrame moves 2 -> 3, the
  same as any swing;
- **the graph's `bIsSynced`**, which `Actor::InPairClip` already reads (true through a pair's clip): a HitFrame while
  `bIsSynced` is set but the attacker is neither in an instance nor in a kill move is exactly a pair's clip playing
  without its pair. Inferred: `bIsSynced` is behavior data, not engine code, and that it stays set until the cut clip
  leaves was not read or measured.

**Conclusion:** the guard can move from DoDamage to `HookDealDamage` (every such blow passes it), and the wall-clock
window can be replaced by that state read at the blow, if the duo confirms `bIsSynced` (below). Without that
confirmation the window stays, but in `HookDealDamage`.

## What this allows

- **Q1: delete `HookIsFleeing` (37577)** and its `ENGINE_SIGNATURE` user. A duo scenario would have to show a player's
  copy and the player read not fleeing (condition `IsFleeing` on both games) through a fight the copy's owner wins and
  loses, with the hook gone; and an NPC that flees from a guest's copy still flees (its owner's AI).
- **Q2: drop a copy's replayed swing in `HookDealDamage`** (attacker another player's copy, target this game's player,
  as `HitRules::CopysHitDropped` decides now), then remove `s_applyingEffect` from `HookDamageActor`: what reaches DoDamage from
  another player's copy is then an effect (apply here), an explosion, or an impact. Decide those three first; the
  explosion one needs a rule either way. Also rename the fourth argument `aDontAdjustDifficulty` and apply the engine's
  rule in `CalculateRealDamage`. Duo: a guest's melee and arrow on the host's player land once (health falls by one
  hit on both games), a guest's spell on the host's player lands once, and a guest's fireball's explosion near the
  host's player (on a staff or scroll with explosion damage) shows which way it goes today.
- **Q3: move the blow guard to `HookDealDamage`** and, if confirmed, read `InPairClip() && !InPair() && !IsInKillMove()`
  on the attacker instead of `ClashUntil`. The duo would have to show, in `kill-moves-cross` (two players on each other) with the loser's `ShortD`
  (blow at 0.34 s), `bIsSynced` still true on the loser at its HitFrame after the yield, false once `pairedStop` took,
  and the blow dropped by the read with the window gone. Missing for a decision by reading alone: the behavior graph's
  writes of `bIsSynced` and whether the clip's annotations still fire during the blend out.

## As built (2026-12-08)

Measured on the duo (counters `health asked` and a scratch ProcessHit probe), then built:

- **Q1.** `HookIsFleeing` is gone. `fleeing-is-the-owners`: a cowardly host wolf the guest's player fights flees on the
  host (`IsFleeing` true through 37577 itself, the harness's `combat_targets` read), and neither player nor its copy
  reads fleeing on either game, before or after the guest's copy kills it. The signature stays for that read.
- **Q2, not as planned.** Dropping a copy's replayed swing in `DealDamage` (or in `ProcessHit`) drops the whole hit on
  the victim's game: its `TESHitEvent`, reaction and stagger with the damage. The host's Companions trial counts a
  guest's hits by `OnHit` from that replayed hit (`vilkas-counts-client-hits` failed: the hits landed, the trial never
  passed). So the hit still runs and only its damage is dropped, by where the damage comes from instead of what an
  effect is: `HookProcessHit` (WorldHits.cpp) scopes every hit, the world's or an actor's
  (`HitRules::Source`: `Hit`, `WorldHit`, `Other`), and DoDamage drops another player's copy's damage on this game's
  actor only inside a hit. A queued `ProcessHit` runs through the hook again (`BSTaskPool_HandleTask` 0x14066A35D
  calls 38586's entry), so the scope holds there too. `s_applyingEffect` (set around 35086) is gone.
- **The three routes past 38627 and 35086**, today against after:
  - explosion: a Fireball (`Fireball01ImpactExplosion` has 2 damage of its own) on the other player: its explosion's
    HitData reaches `ProcessHit` with no damage on both games, nothing was asked or applied. Never, before and after;
    the rule (a hit from another player's copy) would drop the victim's copy of it and keep the attacker's ask.
  - body impact: `HitData__InitializeImpactData` (0x1407F0330) gives no aggressor, or this game's player for a body it
    holds or threw (temporary mass 314159): never another player's copy, so no rule here. Unchanged.
  - queued `ProcessHit`: the guest's arrow on the host's player reached the host's `ProcessHit` twice off the main
    thread (15.6 each, its own reckoning) while the host's player took the one hit the guest asked for (4.5 asked, 3.7
    taken). Once, before and after.
- **Reflection** (DoDamage on the attacker inside `DealDamage`, after its ProcessHit: `Other`): now applied by the
  attacker's own game from its copy's reflect value; the victim's game no longer asks for its copy of it. Before, the
  attacker's game dropped it and the victim's game asked. Once either way.
- **DoDamage's fourth argument** is `aDontAdjustDifficulty`, and `CalculateRealDamage` applies the engine's rule.
- **Q3, not confirmed.** In `kill-move-drops-at-blow` / `kill-moves-cross` one yielded blow (the loser's, inside the
  window) read `InPairClip`, `InPair` and `IsInKillMove` all true at its `ProcessHit`: the inferred read would have let
  it land. `ClashUntil` stays; its guard moved to `HookDealDamage`, so the yielded blow is dropped whole (no hit, no
  `HitEvent`, no health bar) instead of only its damage.

Still not simple: the hit path needs three hooks (`DealDamage` for riders and a yielded blow, `ProcessHit` for where
damage comes from, `DoDamage` for whose game applies it), and the middle one is a thread-local scope (`WorldHits`)
because DoDamage cannot see the HitData it came from. The victim's game still runs a copy's replayed hit for its
OnHit; a forwarded hit that raised its own `TESHitEvent` would let that go, but changes what the host's scripts see.
