# Reanimate (raise zombie, dead thrall)

Read in IDA 1.7.104 on 2026-12-03 (`resurrect-follower-frozen`); names in that branch's journal.

A Reanimate archetype effect (`ReanimateEffect`, vtable `0x1418FA1A8`) raises a dead actor without
`Actor::Resurrect` (37321) and without a `TESDeathEvent`:

```
ReanimateEffect::Start 34750 (target life state 2, dead)
  health restored (AV 24), flags2 |= 0x100 (kShouldAnimGraphUpdate)
  ActorProcess::SetReanimator(caster, spell) 39577   <- the reanimation data
  graph has a ragdoll interface:
    iGetUpType = 0, action kActionGetUp (default object 108)
    graph: GetUpStart 42879 (type 0: flags2 |= 0x10)
           GetUpEnd   42880 (type 0) -> Character::FinishReanimate 38820
  no ragdoll: keyframed, InitHavok, 38820 at once
  CommandEffect start (a commanded actor)

Character::FinishReanimate 38820: only with a reanimator in the process
  Actor::SetReanimated 37490 -> SetLifeState(4)      <- alive to IsDead (37483)
  flags2 &= ~0x10, perk entry 53, ClearReanimationData

ReanimateEffect::Finish 34751: still up -> Actor::QueueKill (a normal death); else ragdoll
```

- `Actor::IsDead` (37483) counts life states 1, 2, 5 and 7: a reanimated actor (4) is alive.
- What it means for a copy: the owner's 4 is reached without any of our death hooks (`ActorValueEvents`:
  `TESDeathEvent`, `HookResurrect`), and the copy's own `GetUpEnd` finds no reanimator, so 38820 does nothing:
  the copy stays in life state 2 while its graph replays the owner's get-up and movement.
- Measured (duo 2026-12-03, scenario `reanimated-npc-stands-on-copies`, Dread Zombie `16C3F` cast by the host's
  player on a dead draugr): both graphs play `GetUpBegin` -> `ReanimateFaceUp` -> `Reanimated`/`GetUpEnd` about
  6.4 s later; the host's draugr reads life state 4, alive, following its caster; the guest's copy stands (pelvis
  79 units up) but reads life state 2, dead, its flags2 `0x10` (getting up reanimated) never cleared. At the
  effect's end (60 s) the host's draugr ragdolled and died by `QueueKill`, then its body was gone from the host
  (the zombie's ash, inferred); the copy only ragdolled.
- Measured (same day, the host's player walking off 4 s): the host's zombie followed its caster 286 units
  (`moveStart`); its copy played `moveStart` too but stayed where it stood up, still dead: 415 units apart. That is
  the playtest's "stood up dead, running in place". A Bleak Falls Barrow ambush draugr (`380BB`, `ambushSleepPackage`
  in a `CreatureAlcoveBgMarker`) woke in step on both games (`IdleSleepLayExitStart`, 0.15 s behind, 2 units apart).

## What we do (2026-12-03)

```
owner (host): HookFinishReanimate (38820, ActorValueEvents.cpp)
  dead before, alive after -> ActorDeathChangeEvent{Reanimated}
  ActorValueService -> RequestDeathStateChange{IsDead false, Reanimated true} -> relayed to every game
copy: ApplyDeathState, Reanimated -> SkyrimBridge::ReanimateActor -> Actor::Reanimate:
  Actor::SetReanimated 37490 (life state 4), flags2 0x10 cleared (38820's two writes a copy can take)
  no Resurrect: its graph keeps the owner's get-up from the stream
the effect's end: QueueKill on the owner, a normal death the death sync already carries
```

Why 38820 is the hook point: 37490 (`SetReanimated`) has 38820 as its only caller, and 38820 is reached from
`ReanimateEffect::Start`, `GetUpEndHandler::Handle`, `Actor::MoveToMiddleHigh` and a vtable slot: every way into
life state 4, a mod's reanimation included, passes through it.

A guest joining while an NPC is reanimated: the spawn says only `IsDead` false, and the new copy (alive, life state 0)
takes the owner's life state 4 from its actor state part (`ActorStateRules::FromPart1` takes the life bits when
neither side is dying or dead). That rule is also why the in-session case needed `Reanimated`: a dead copy (2) never
takes it. Duo 2026-12-04: the rejoined copy at life state 4 with the glow; GameTests `[reanimate][join]`.

A death and a reanimation in one owner update (`ReanimateEffect::Start`'s no-ragdoll branch, `0x1405DA93F`, keyframes
the body and calls 38820 at once): the owner's cached state reads alive both times, so `RunDeathStateUpdates` sends
the reanimation whenever 38820 raised it, with the owner's latest action tick: the copy's later death replay
(`OnDeathActionReplayed`) keeps the correction (PR #209 review).

Open: on that branch no get-up streams to the copy, which only takes 37490's life state and the flag; whether its
corpse physics leave with no `GetUpEnd` is unread (needs an actor whose graph has no ragdoll; PR #209 review).

Fast tests: GameTests `[reanimate]` (the fake's `Reanimate`, 38820's outcome), HostAuthorityTests relay of the
`Reanimated` field. Duo: `reanimated-npc-stands-on-copies`.

### Its glow (2026-12-03)

The caster holds the `ReanimateEffect` (`16C3D`, hit shader `ReanimateFXShader` 75272, hit art `ReanimateTargetFX`
75271); the corpse holds only `ReanimateSecondayTargetActor` (`10EAD9`). `CommandEffect::GetVisualsTarget` (34255)
makes the engine draw the glow on the corpse. Our effect sync took the holder's effects, so the guest drew the glow
on the caster's copy and none on the corpse's. The owner now sends what its engine draws on each actor
(`change-events.md`, Effect visuals).

A cast on a body at life state 2 whose ragdoll still moves can hold the effect and never raise it: 34750 sends
`kActionGetUp` through the graph, which can refuse it, and nothing retries (duo 2026-12-03, 2 of 3 first casts in
one session). The harness's `reanimate` waits for the body to lie still first.
