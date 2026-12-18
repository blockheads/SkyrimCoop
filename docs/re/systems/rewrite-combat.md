# Physical combat in the rewrite, Steam 1.7.104

Read on 2026-12-12. [IDA journal](../journal/1.7.104/rewrite-combat.tsv).
The observations below describe the executable. The rewritten hooks still need a live check.

## One physical impact

- Swing 38628 scopes the attacker for the sweep 25931. The cone 47297 and projectile collector 44204
  also leave out a rider sharing the attacker's horse. See [mounts](mounts.md).
- At DealDamage 38627 and the shared ProcessHit 38586 intercept, reject replay contacts from another
  player before running native hit processing. NPC blows against the local player run here.
  On the attacking player's game Skyrim owns the hit geometry, perks, charge, poison and impact effects.
  The struck owner never replays 38586 to reconstruct them.
- ProcessHit exits without a process or can queue a later call. The executing call raises TESHitEvent
  at 0x1406CA86A before DoDamage at 0x1406CAB13. Source is HitData+0x30's form or the unarmed weapon.
  Projectile is zero even for a physical shot. Flags carry power, sneak, bash and block in bits 0–3.
  A sink records the first matching event inside this hit's stack frame. The strike carries those
  values even for a fully blocked hit. A temporary weapon ID becomes zero across games.
  The owner dispatches through EventDispatcherManager (14298) while both references are held.
  The event can reenter Skyrim, so the world and victim are checked again before damage.
- 37335 tests MagicTarget slot 4 (Actor+0xA0, call at 0x140679801, including ghost and base invulnerability)
  and the kill-move bit 0x4000. The owner checks both, the synchronized hold, and 40501 for its own player.
  The attacking game calculates difficulty once (26503). The owner enters below the multiplier through
  SetActorValueModifiers 38468 with the real attacker, damage modifier 2 and health 24.
  38606 observes actual health loss. Stagger comes from 37710. Skill use 40488 is suppressed during a
  player-on-player hit. EnemyHealth 52844 can need the subsequent pool change.
- Skyrim asks for the bar in 38492, after any Health change caused by its own player (blow or spell) on another actor,
  unless the player is locked on a target (+3053 bit 4). A copy's pool is written without a cause, so the mod asks
  itself: at once for a relayed blow, and at each loss for 1.5 s after a blow or 5 s after a spell's landing.
  Another player's blow in that time shows the bar too.
- On Steam 1.7.104, 52844 queues a type 8 HUD message. The receiver can decline it.
  HUDMenu 51610 constructs the EnemyHealth object (vtable 215382) and 51612 iterates
  the HUD object list at +0x40, with its count at +0x50. In 51672 the active meter
  stores the actor handle at +0x28 and the display mode at +0x34. An inactive meter
  can keep its previous handle. The harness reports zero for an inactive meter and
  null when it cannot read the HUD. This measures the selected actor, not the pixels.
- 37335 clears life state 7 for a permitted finisher (0x140679824). 38606 asks 38631 about bleedout
  and can queue death through 37316. 38631 calls IsEssential 37228 with false. The protected check
  lives in CanBeKilledBy 37229. KillImpl 37896 recalculates protection and calls 37229 again, potentially
  on a later task. For a protected host NPC and a registered remote player, 37229 alone receives the
  local player for eligibility. Its essential and child tests still run. A confirmed ordinary death
  is part of the published copy record for that life. A queued KillImpl can still read it after
  submission returns, including the null-killer case used to avoid duplicate statistics.
- ActorKill sink 37011 supplies the actual killer and victim. The host waits for the dead record.
  Pair death precedes that record and owns its own award. The ordinary killer's game pays only the
  statistics sink (381142, source 38338). OnHit and OnDeath retain the actual source on the host.
  PlayerRef comparisons in Papyrus belong to [who the player is](../../requirements/party/who-the-player-is.md).
  This slice does not replace script handles.

## Reaction and targeting

Attacked 38626 (0x1406CCC50) counts friendly hits only for the local player. At 0x1406CCDD2 it tests
friend or ally reaction or command, form flag 0x100000 (1000), then settings 370673/370670 for friends
and 370679/370676 for allies, noncombat/combat according to controller presence. The host counts guest
hits per two lives. A refused write spends no allowance. A neutral NPC gets native 38626 with aggression
37671. Only a hit over the allowance forces the initial hostile reaction. That anger can bridge the AI
job until the actual party fight takes over, at most 30 seconds. Player victims never retaliate here.

Hostility 37537, reactions 37666/37667 and ShouldAttack 37534 expose a party foe. The selector 47191
keeps a native non-player choice. When Skyrim picked a player it checks candidates (47196), detection
and recent damage. See [combat targets](combat-targets.md) for the original engine evidence.
These five hooks and 38565, 44703, 47297 and 25931 bypass crash recording. Solo execution checks an
atomic before acquiring a worker view. Peaceful reaction reads also skip that view.

## Controllers and lock order

- The owner samples its own fights at 100 ms. A copy's controller changes on binding, fight or relevant
  group or target changes. StopCombat 38566 reports engine losses such as a warp. Copy UpdateCombat
  38565 maintains search (37273). Group update 44703 leaves groups made entirely of copies alone.
- StartCombat 38561 takes 403935 at 0x1406C9505, then calls CombatManager (405246) start 46873 or join
  46874 and stores the controller. It releases the spin lock at 0x1406C9808. Start with a controller
  adds a target (44704). New start makes a group (46899), adds a member (44711), creates a controller
  and adds a target. Join without a controller calls 44711. Copy replacement stops the old controller
  before joining, avoiding the native move-between-groups branch.
- Both 44711 and 44704 read and then write the group's lock at +0x160. For the paths above the order
  is 403935 then group. Presentation tries 403935 once and tries an existing group's write lock once
  in that order before calling start or join. 68233 at 0x140CE3261 permits recursive reads by
  the writer. The write acquisition follows 68234 through TryLockForWrite, released by 68240.
  RemoveTarget 44705 requires the caller's group write lock. Search state is written under that lock.
  StopCombat, SetTarget 33235 and teardown run outside both adapter locks. Observation takes only the
  group lock. No manager array walk or sleep loop runs on the frame thread. This covers the reviewed
  combat paths only.
- A busy presentation or missing strike reference gets one second. Death confirmation and copy credit
  each get five seconds. Population exposes the world's expiry counts in `expired_combat`.

## Validation still needed

- Compare solo and session Whiterun frame costs. Exercise melee, bow, full block, god mode, a ghost,
  a follower at and over tolerance, a guard and a protected NPC including bleedout and the guest corpse.
  Check event counts when the two games disagree on contact and after a warp.
- Magic delivery for spells, shouts, weapon enchantments and poison across games remains separate.
  Physical strike delivery alone does not cover between-players R1.
