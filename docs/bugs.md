# Open bugs

Every entry is a valid, open bug: none is accepted or shipped with. Each entry: what a player sees, the evidence, where
to start, and the test that shows it. Fixing one: a test in the fastest tier that can show it first (CLAUDE.md), then
the fix, then delete the entry. Unfinished work and unexplained behaviour are in `docs/progress.md` ("Loose ends");
ideas in `docs/ideas.md`.

Each `###` section is one task for one agent: a paste-ready "Agent task", its size (small: a day or less; medium: a few
days), what it needs, and what it waits for. Delete a section when its last entry goes, and its index line with it.

Design notes (`docs/design`, `docs/research`, `docs/reports`) were removed on 2026-11-26. A pointer to one, here or in a
code comment, reads from history: `git show b7b43a3bd:docs/design/<name>.md`. Evidence paths under `build/` are from
the runs that found each bug and may be gone.

## Index

Each line gives a section's size. "waits" means another branch or plan comes first; "no duo" means no Skyrim is needed;
every other section needs the duo.

**Copy-desync follow-ups**

- [A seated owner's copy keeps an old action](#a-seated-owners-copy-keeps-an-old-action): small
- [A re-leveled copy leaves its old temporary NPC](#a-re-leveled-copy-leaves-its-old-temporary-npc): small
- [A speaker's copy faces apart after a guest's conversation](#a-speakers-copy-faces-apart-after-a-guests-conversation): small
- [Headtracking on copies](#headtracking-on-copies): medium
- [Animation mods' random picks](#animation-mods-random-picks): small
- [Creature copies wobble](#creature-copies-wobble): small
- [A copy of an NPC frozen at spawn bobs](#a-copy-of-an-npc-frozen-at-spawn-bobs): small
- [A copy without its weapon](#a-copy-without-its-weapon): medium
- [A refused rider left crouched](#a-refused-rider-left-crouched): small
- [The Greybeards scene never casts the host's player](#the-greybeards-scene-never-casts-the-hosts-player): small

**Ragdolls and death poses**

- [A ragdolled copy holds its pose between updates](#a-ragdolled-copy-holds-its-pose-between-updates): small
- [A script's reference added to a body is not on the guest's copy](#a-scripts-reference-added-to-a-body-is-not-on-the-guests-copy): small
- [Revive leaves the body wrong](#revive-leaves-the-body-wrong): medium
- [A dead NPC's copy apart after a host load](#a-dead-npcs-copy-apart-after-a-host-load): small

**Physics**

- [Physics against vanilla](#physics-against-vanilla): medium

**Party scripts**

- [The werewolf's turn back](#the-werewolfs-turn-back): medium

**Party travel**

- [A passenger jumps 57 units as it takes the reins](#a-passenger-jumps-57-units-as-it-takes-the-reins): small

**Plugin compatibility**

- [Quest start and stop events](#quest-start-and-stop-events): medium

**Crime and aggro**

- [A guest's take leaves the host's item reference enabled](#a-guests-take-leaves-the-hosts-item-reference-enabled) (and the Ivarstead arrests): medium

**Combat**

- [A guest's game stalls on its first swing](#a-guests-game-stalls-on-its-first-swing): small
- [A trap's hit on a horse handed back](#a-traps-hit-on-a-horse-handed-back): small

**Found by the playthrough flow**

- [The host's copy after a door](#the-hosts-copy-after-a-door): small

**Found by the full runs of 2026-11-11 and 2026-11-12**

- [A guest's store of an item held in a list](#a-guests-store-of-an-item-held-in-a-list): small
- [A party item removed without its tag](#a-party-item-removed-without-its-tag): small
- [Cover plates after the host leaves](#cover-plates-after-the-host-leaves): small
- [A follower's party ahead of its copies](#a-followers-party-ahead-of-its-copies): small
- [Failures only deep in a long run](#failures-only-deep-in-a-long-run): medium

**Seen in the final review's duo runs (2026-11-12)**

- [No kill move on a giant, sabre cat or bear](#no-kill-move-on-a-giant-sabre-cat-or-bear): small
- [A victim the host removes while the guest holds it stays on the guest](#a-victim-the-host-removes-while-the-guest-holds-it-stays-on-the-guest): small
- [A kill move's dead copy awake or lying apart](#a-kill-moves-dead-copy-awake-or-lying-apart): small
- [A claimed kill's victim holds its pose for the host's replay](#a-claimed-kills-victim-holds-its-pose-for-the-hosts-replay): small
- [Sync points asked for over and over](#sync-points-asked-for-over-and-over): medium

**Found by the full run of 2026-11-16**

- [A guest that never arrives after a fast travel](#a-guest-that-never-arrives-after-a-fast-travel): small

**Found by the full run of 2026-11-22**

- [A host 980 units from its saved place after a load](#a-host-980-units-from-its-saved-place-after-a-load): small
- [A copy at Sheathed while its owner draws](#a-copy-at-sheathed-while-its-owner-draws): small
- [The party's sword unnamed at a merchant](#the-partys-sword-unnamed-at-a-merchant): small
- [A dragged corpse's copy apart from its owner](#a-dragged-corpses-copy-apart-from-its-owner): small
- [Seen once in the run of 2026-11-22](#seen-once-in-the-run-of-2026-11-22): small

**Found by the full run of 2026-11-28**

- [The guest's chat misses a refused start](#the-guests-chat-misses-a-refused-start): small
- [The guest's Load list never opens](#the-guests-load-list-never-opens): small
- [A new guest's race list misses a press](#a-new-guests-race-list-misses-a-press): small
- [A guest's rejoin from the host's menu load](#a-guests-rejoin-from-the-hosts-menu-load): small
- [Seen once in the run of 2026-11-28](#seen-once-in-the-run-of-2026-11-28): small

**Found by the audit of 2026-12-01**

- [The guest's menu never takes a pick](#the-guests-menu-never-takes-a-pick): small
- [A guest's game hangs at barter](#a-guests-game-hangs-at-barter): small
- [A guest crash in the head update](#a-guest-crash-in-the-head-update): small
- [The host's combat flag after a live scene](#the-hosts-combat-flag-after-a-live-scene): small
- [Seen in the audit of 2026-12-01](#seen-in-the-audit-of-2026-12-01): small
- [Seen in the gate's shuffled run of 2026-12-01](#seen-in-the-gates-shuffled-run-of-2026-12-01): small

**Found fixing the full run's flows (2026-12-02)**

- [A guest's drag of the dead host](#a-guests-drag-of-the-dead-host): small
- [No quicksave after a player's death and respawn](#no-quicksave-after-a-players-death-and-respawn): small
- [The host's copy of a guest off the floor after a knockdown](#the-hosts-copy-of-a-guest-off-the-floor-after-a-knockdown): small

**Found by the timed run of 2026-12-03**

- [No three-word shout event from the guest](#no-three-word-shout-event-from-the-guest): small
- [A guest's witnessed theft charges nobody](#a-guests-witnessed-theft-charges-nobody): small
- [A ridden-across horse's copy gone](#a-ridden-across-horses-copy-gone): small
- [The guest's hands after its own reload](#the-guests-hands-after-its-own-reload): small
- [A party quest item left on the copies](#a-party-quest-item-left-on-the-copies): small
- [Seen once in the timed run of 2026-12-03](#seen-once-in-the-timed-run-of-2026-12-03): small

**Test tools**

- [The gate fails on GameTests now and then](#the-gate-fails-on-gametests-now-and-then): medium to large, no duo
- [The end comparison's ambient differences](#the-end-comparisons-ambient-differences): medium
- [Scenario checks that misjudge](#scenario-checks-that-misjudge): small each
- [S4 has no Skyrim check](#s4-has-no-skyrim-check): small

## Copy-desync follow-ups

### A re-leveled copy leaves its old temporary NPC

PR #114 review, 2026-11-23 ([leveled-copy-base.md](re/systems/leveled-copy-base.md)): `RelevelActor` builds a new
temporary NPC (14375) and sets it; the displaced temporary is not collected, so each correction after a guest re-roll
leaves one NPC form behind. It is left on purpose: a queued 3D load may still read it, unread when its last reader ends.

Agent task: read when the background loader (QueuedCharacter 13108 -> 37177) lets go of an actor's base, then hand the
displaced temporary to the collector (36460) after that; GameTests `[copy-level]` checks it is retired.

Size: small. Needs: IDA, then GameTests.


### A seated owner's copy keeps an old action

**Unclear (triage 2026-11-28):** seen once (2026-11-06, 1 of 7), before the graph input stream; not seen on Proventus
since (2026-11-22: 2 of 2 failed on other shapes). `party-buys-house-host --repeat 6` on dev settles it.

Agent task: read how a copy reused from an earlier visit gets its animation state when its owner already sits.

Size: small. Needs: IDA, the duo (`party-buys-house-host`, `--repeat`), then GameTests.

- **A held copy shows an action from an earlier visit** (1 of 7): Proventus `1A67D` placed in his chair on the host,
  `IdleChairEnterInstant`, which it never sent (`animation_sent` empty); his copy's last action was `IdleTalkAndUseItem`, 17 minutes
  old. Both report sitting, the copy with no furniture; live graphs apart 6.3 s. Whether a player sees it: unread.

### A speaker's copy faces apart after a guest's conversation

After the guest's conversation with Lucan ended (his goodbye, the host's E waited out), the scenario's closing
comparison found his copy facing 34 degrees off his owner: host `[0, 0, 3.139]`, guest copy `[0, 0, 3.734]`
(`dialogue-host-talks-during-guest-turn-in`, 1 of 2 runs, 2026-11-27, `agent/dialogue-interrupted-reset`). Every step before
it passed. Not read: whether the owner's turn back after the conversation is sent, or the copy keeps the turn to the
guest's character (`HookShouldRotateToTrack`, dialogue.md "Who the speaker looks at").

Agent task: recreate it through the MCP (the flow was deleted 2026-12-02; GameTests `dialogue_races.cpp` "The host
talking to an NPC saying a guest's goodbye" does not check facing), read Lucan's rotation on both games through the
conversation's end (`observe`), and find which side stops following.

Size: small. Needs: the duo.

### Headtracking on copies

A copy's look target differs from its owner's, where the engine reads it. Step 1 is done: the check compares what the
engine reads (actor-ai-and-copies.md, "When the slots are read"); what stayed below are its real cases.

Agent task: find why a copy's slot holds a target its owner's does not, starting with the player's copy (the one that
shows now). If a copy's own write is the cause, the engine's lever is `Actor::headTrackingUpdateDelay` (`+0xEC`;
`EndDialogue` 37552 sets it to 1.0 to hold the pick back).

Size: medium. Needs: IDA, then the duo (`kill-moves-cross`), then GameTests.

Each case by what was measured with the check fixed, 2026-11-06 (30 flows, run twice; `ai.head_track_slots` shows the
raw slots, `ai.head_track_shut` what shuts the gate):

- **A player's copy looks at the other player, its owner at nothing: `kill-moves-cross`, 1 of 12** (10 of 10 passed on the corrected check). The guest as owner
  `[]`, in third person for the kill move, its copy on the host `['session 1']`, the host's own player (raw: slot 0).
  It lasted the check's whole window, though the hook pushes the owner's slots each frame and the ambient pick
  (`PickAmbientHeadtrackTarget` 38012) writes slot 0 only every 1.0-1.5 s, so the pick alone does not explain it: unread.
  The same copy's slot read so through the flows after it in the same boot, with its owner in first person and the check
  saying `unread`.
  - Full run of 2026-11-11: the same reading (guest `[]`, its copy on the host `['session 1']`) failed the end comparison
    of `friendly-fire-kill`, `kill-move-kills-guest`, `kill-move-runs-full-length` and `kill-moves-cross`, one after the
    other about 50 minutes into the boot. Each passed alone on both builds, so something earlier in a boot leaves it.
  - The reverse, on dev's plugin (`party-travel-mounted-guest`, 1 of 10, 2026-11-11): while riding, the guest as owner
    `['session 1']`, its copy on the host `[]`.
- **Faendal fighting the guest** (2026-11-06, before the fix): his copy's slot 1 held himself, his owner's nothing. Now the
  same reads as none on both, unless a lower slot of the owner's is what he looks at. Why the copy writes itself: unread.
- **Not seen again, each on its one flow:**
  - Belethor (`guest-menus-close-when-target-goes`): the copy held the guest's player in slot 1 while alive. The flow
    failed first on its chest lid both runs (fixed 2026-11-18, progress.md); no lasting raw difference on him.
  - Elk (`follower-guest-recruits`): the owner's slots 1 and 5 on the guest, the copy's none. The flow now fails first on
    `vanilla recruitment fills the shared follower alias`, with its watch off too; no lasting raw difference on it.
  - Proventus (`party-buys-house-host`): the owner's dialogue slot on the host's player, the copy's none. Not seen in 15 runs.
  - Chicken (`spec:guest-joins-elsewhere`): the copy's slot 0 on a player. Passed once, failed once on a facing.
- **A temporary form in a slot** (`FF000820`, seen in `late-join-gets-calendar`, deleted 2026-12-02): no id the other game shares, as with
  `combat_target`. Passes now because that slot was on a first-person player's owner, which nothing reads; an NPC's would
  still show. [bugs-map.md](bugs-map.md), cluster E.

Settled by the check, recorded so they are not filed again:

- **Dead or dying.** `KillImpl` clears all six (39477). Measured on a killed wolf: at dying, slot 1 becomes each game's own
  player, about 2 s later it moves to slot 0, the owner's clears at life state 2; the copy's clear-all ran before its local
  write, so its slot 0 stays on its own player. The gate is shut on both. What writes slot 1 at dying is not found (written
  inline at `+0x144`). `BSDirectAtModifier` (43657) reads the slots from the graph, outside the gate, but `KillImpl` stops a dead
  actor's graph. For a knocked or sleeping actor that reader is unread: if a head turns there, this check will not show it.
- **A player's slot on itself** (dives, fus-ro-dah): a self-target. Not one of `ProcessTracking`'s targets; that it turns
  no head is inferred, not measured.
- Live actors agree: a hunting wolf, 680 samples on both games, every one the same; a combat slot switch reached the copy in
  70 ms.
- 2026-11-22, dev `aa723513`: `kill-moves-cross` and the kill-move four passed. Two other NPCs now: Hulda
  (`dead-player-keeps-weapon` (now `death-spectate-guest`), Whiterun: owner `['session 1']`, copy `[]` at the end) and Lucan
  (`guest-rejoins-while-joined`: owner `['session 5', 'session 5']`, copy `['session 5']`, 7.1 s into a 10 s hold).

### Animation mods' random picks

Stands alone: a plugin's own generator.

Agent task: Run `npc-clips-match` on a modded profile and sync Open Animation Replacer's random picks if it differs.

Size: small. Needs: duo with an animation mod.

- **Animation mods' random picks are not synced** (2026-11-04). Open Animation Replacer's Random condition draws from its
  own generator, not the graph's, so each game can choose a different replacement clip.
  - Start: OAR's `RandomCondition` state data (`reference/plugins/OpenAnimationReplacer/src/Conditions.cpp`).
  - Test: a modded run through `npc-clips-match` first, to see what breaks.

### Creature copies wobble

Stands alone: a quadruped's capsule on its copy.

Agent task: Read whether the capsule tilt moves a creature's reported position and stop the wobble.

Size: small. Needs: IDA, duo (`jitter`), then a fast test.

- **Creature copies wobble a little around their goal** (2026-11-05). A stepped wolf's or deer's copy on the guest's game
  turns back on itself up to 326 times in 25 s, its biggest steps 1.6 to 3.3 units (far-off creatures in Riverwood,
  `9F361` and `8CACD`; owners do not). Not furniture: their sit state is 0 and placing copies in furniture did not change
  it.
  - Known from IDA: NPC capsules are rigid bodies whose place is written back after physics (actor-movement.md, "A copy in
    furniture"); these creatures' controllers carry `kQuadruped` and `kCanPitch`/`kCanRoll`, which tilt the capsule to the
    ground (`bhkCharacterController::sub_78292`). Not yet read: whether that tilt moves the reported position.
  - Test: `jitter` on a creature, then a fast test once the cause is read.

### A copy of an NPC frozen at spawn bobs

A host NPC whose AI is switched off as it spawns (the harness's `freeze`, as `stage` does; a quest script's `EnableAI(false)`
the same way, inferred): its copy on the guest never settles. A player would see the NPC bob in place.

Agent task: Read what moves the copy's controller while its owner sends nothing new (its owner frozen mid-fall, its
step velocity -16, is the lead), then a GameTests case.

Size: small. Needs: the duo, IDA.

- **Measured** (2026-12-02, duo, QASmoke stage, a restrained wolf `23ABE` frozen by `stage`): the owner still at z 6977.35;
  its copy's character controller cycling between 6985 and 7064 every second or so (velocity -11 to +37), the copy's
  reference 6955 to 6987 (16 samples over 4 s). Thawed: the copy at once at 6977.25 and still; frozen again after that:
  still (10 samples). So freezing a landed NPC is fine; freezing one as it spawns is not.
- Effect seen: `frozen-wolf-kill-move` refused the guest's kill move on its own game in 3 of 4 runs (the copy 22 to 32
  below the guest; kill-moves.md, "What a first blow needs"). The scenario now freezes the wolf after it lands.

### A copy without its weapon

Some NPCs' and other players' copies show no weapon on a guest's game (the user, in play, 2026-11-06), not reproduced
since.

Agent task: Add a readout of the weapon's 3D on a copy, catch it empty-handed, then read what took the weapon.

Size: medium. Needs: IDA, a harness readout, duo, then GameTests.

- Fixed meanwhile, so not these: the engine's outfit reset emptying a copy's hands (GameTests "A copy whose hands the
  engine's outfit reset emptied holds its owner's weapon again") and a bow left in one hand (PR #108, GameTests "A
  copy left holding its bow in one hand holds it in both again"; `re/systems/hand-slots.md`).
- Lead: copy `13485`'s engine tried to equip about once a second for over 2 minutes in the 2026-11-04 playtest.
- The Winterhold guards' torches (2026-11-22 playtest) did not reproduce (2026-11-23, 30 s at night); a `/bug` on one
  would show its hands and worn marks.
- Still open: the `[0, bow]` writer is unread (39811 sets one hand per call: outfit reset, MoveToHigh, disarm;
  `re/systems/actor-state.md`), and a weapon's 3D missing in play is not observed: the 3D readout is the next step.

### A refused rider left crouched

`two-players-race-for-horse`, when the host wins the race: the guest's ride is refused and its player taken off
(`OnNotifyMountRefused`, `PlayerStopRiding` -> `StopRidingQuick`), but sometimes it is left with its pelvis at its feet
and sit state 0 on its own game while the host's copy of it stays at sit state 2 (getting on). A player would see the
loser of a race for a horse stuck crouched, or getting on, on the other game.

Agent task: read what `StopRidingQuick` does to a player still in its get-on clip (the mount interaction, 37905's
package, the graph's state), and whether the refusal's arrival time within that clip decides it.

Size: small. Needs: IDA, the duo.

- **Measured** (2026-11-20, `agent/piece-4b`, action claims): 3 of 7 runs (`fe9a7048` and the next build); 0 of 3 later
  runs where the host also won and "Ride on 1C refused ... our player gets off" logged; 0 of 2 runs before the claim
  refactor (those failed on Riverwood's drift). Not read yet whether the refactor changed the refusal's timing.
- 2026-11-22, dev `aa723513`: 1 of 4 runs passed; the three failures were other shapes (a rabbit's and a fox's copy off
  their owners, the mill's log: fixed by piece F, 2026-11-22), none crouched. Not enough
  runs to say the crouch is gone.
- **Unclear (triage 2026-11-28):** 0 crouched in the 9 runs since 2026-11-20. `two-players-race-for-horse --repeat 8`
  with the host winning settles it; none crouched there, delete this.

### The Greybeards scene never casts the host's player

`greybeards-scene-casts-party` runs from its story save now (`duo --save LateAfterDragonRising`, from
`scripts/fetch_late_saves.py`; the save booted in 37 s on 2026-11-16) and fails at its first step: after `setstage
MQ105 270` on the host, "[host] a scene casts its player" timed out after 60 s, 1 of 1. The players stood at
(-389, 2731, 105) and (-282, 2731, 105), first person, no menu. Not read: whether the stage ran its fragment, and whether
the scene's actors (the Greybeards) are loaded where the party stands.

Agent task: read MQ105's stage 270 fragment and its scene's start conditions, then rerun with the party where the
scene plays.

Size: small. Needs: the duo with the late save.
- 2026-11-22, dev `aa723513` (`duo --save LateAfterDragonRising`): 1 of 1 again, the same step.
- **Unclear (triage 2026-11-28):** whether a player at High Hrothgar would see it or the scenario stages the party
  where the scene's actors are not loaded is not told apart; reading the stage 270 fragment settles which.

## Ragdolls and death poses

### A script's reference added to a body is not on the guest's copy

Papyrus `AddItem` of a reference into dead Arvel (2026-11-23, 1 of 1): the host's body held it, and the guest's Take
All found nothing. Not traced: whether the guest's copy lacked the item, or the take missed it. A chest works
(`alias-key-taken-guest`).

Agent task: read the guest's copy's items after the call, then what raises an NPC's items part for it.

Size: small. Needs: duo, then GameTests.

### A ragdolled copy holds its pose between updates

Read, not measured (2026-11-23, `re/systems/actor-movement.md`, "A copy's pose between its owner's updates"): in a frame
where none of its owner's updates are due, the real 63587 does not run on a copy, so it is not registered for the
ragdoll passes (63761), and with its ragdoll in the world 63589 writes no skeleton either. A copy knocked down or
getting up holds its pose for that frame; the blend (`PoseTimeline`) reaches it only in the frames with an update.

Agent task: measure it (held frames of a copy getting up), then register the graph in frames without an update as 63587
does when a far graph's countdown has not run out, without stepping it; teach the fake the ragdoll passes first.

Size: small. Needs: duo (knockdown scenarios), IDA (63587's countdown path).

### Revive leaves the body wrong

A revived player's body, now and then, stays in its ragdoll.

Agent task: find what puts a revived player's ragdoll back in the world, sunk into the floor, from a failing run's
ragdoll trace.

Size: medium. Needs: duo (`revived-guest-gets-up --until-fail`), then a GameTests revive
flow (beside `travel_flows.cpp` "A dead following player travels with the party and stays dead").

- **A respawned guest can stay ragdolled, sunk into the floor** (2026-10-29, v1 triage). `death-spectate-guest` once
  timed out on "the respawned player can walk again": the guest's player had its 18 ragdoll bodies awake and stood
  49 units into the floor after its revive. Seen again 2026-11-06: `party-travel-dead-guest` (deleted 2026-12-02), 1 of 7, the guest's
  own body and its copy 36 units under the floor. Not seen in 2026-11-18's runs: `party-travel-dead-guest` 2 of 2,
  `revived-guest-gets-up` (it checks the revived ragdoll is out of the world) and `kill-move-kills-guest`'s respawn
  check passed every run.
  - Read in IDA 2026-11-18 (`docs/re/systems/physics.md`, "Resurrect and the knock state"): `Actor::Resurrect`
    (37321) zeroes the knock state; it plays `kActionResetAnimationGraph` while the actor is still dead;
    `Actor::DoReset3D` (40255) rebuilds the worn models, not the graph. `PlayerCharacter::Revive` takes the ragdoll
    out once (`RemoveRagdollFromWorld`); what puts it back is not known.
  - 2026-12-02: until then a respawn could land inside a floor (34 units into the inn's stairs, measured) or behind a
    wall (`re/systems/player-travel.md`, "Respawn"; fixed): a sunk revived body may have been that.
  - Start: a failing run's `RagdollTrace` of the guest after its revive: when its bodies go back in the world, and
    which graph event (`AddRagdollToWorld`, 42873) or death action came just before.
- 2026-11-22, dev `aa723513`: `revived-guest-gets-up`, `party-travel-dead-guest`, `death-spectate-guest` and
  `kill-move-kills-guest` passed 1 of 1 each.
- **Unclear (triage 2026-11-28):** not seen since 2026-11-06 (every revive scenario passed on 2026-11-18 and
  2026-11-22). `revived-guest-gets-up --until-fail` (20 runs) settles it; clean there, delete this.

### A dead NPC's copy apart after a host load

Measured 2026-11-29 (`guest-rocks-after-host-load`, WarehouseTraps, the party loading a checkpoint made a few seconds
before): its end comparison found the dead Skeever (`8B4EE`, dead in the cell before the scene) apart, the guest's copy
at (1471, -1500) facing 87 degrees against the host's corpse at (1475, -1283) facing 321, 216 units. The rocks the
scenario checks agreed. Not compared without the load; `progress.md` lists a dead body's pose at a cell load as not built.

Agent task: read where a dead NPC's copy is put when the guest rejoins after a host load (its spawn's pose against the
owner's ragdoll rest record), with a GameTests flow (a dead NPC, a host load, the copy lies as the host's corpse).

Size: small. Needs: no duo first.

## Physics

### Physics against vanilla

What the vanilla baseline still fails on (2026-11-15, `docs/design/physics-sync.md`, "One simulator per pile"). Still
valid 2026-11-18: rerun on `agent/bugs-physics` (dev `2423b5de` plus a chest lid fix that touches no physics), 4 of the 8
pass; every failure is a shape below.

Agent task: rerun the eight `*-like-vanilla` scenarios (`collision_suite`), then trace whichever item below still shows.

Size: medium. Needs: the duo, then GameTests.

- **A body the guest's physics will not keep at the host's rest** (a ladle leaning, a pot in a pile): after two asks
  that both answer the rest it already had (`GuestHands::kAsksAtMost`), the guest leaves it where it lies, so the two
  games can disagree by a few units on that one object (3.1 units in one round). Before the cap it was put back and
  fell again every 1.2 s for good. Not traced: why that body does not stay where the host's lies.
- **A body that creeps off its rest on the guest is put back in one frame** (a wine bottle drifted 11 units at 4
  units/s, was asked about, and the host's answer placed it back at once). A glide back on a second delivery of the
  same rest was tried and reverted: the host resends rests every couple of seconds, so it restarted the glide each
  time and the objects never slept (a wheel shook 233 times).
- **A guest standing in objects the host's game then places** (staging: items spawned at the players' feet, then set
  on the lane by the console). The host takes each back (`HostHands::OnHostPlaced`), yet seconds later the guest's
  log had its player pushing one from 184 units away. Not traced. The trials place the players before making
  objects, so they no longer stand among them.
- **Shaking in a pile on the guest while the host carries into it, in some rounds** (turns over vanilla's highest).
- **A snap of 6 to 13 units now and then in a pile, on the guest** (2026-11-16): the host's answer to an ask is held
  at once. Tried and reverted: gliding back before the hold (16 to 19 s of motion), putting the whole island to sleep
  when all of it is still (the guest's own carry jumped 75 units), gliding onto the answer (the host's carry left
  rests 8 and 16 units apart), a third ask (no change), and the guest's pose taken as the rest after two asks (the
  games then chattered: the host re-sent a pile's rests every 0.3 s and the carry never settled).
- **Pile rests 2 to 15 units apart on the two games now and then** (tavern, carry): asked twice, the guest leaves a
  body where its physics put it (`GuestHands::kAsksAtMost`). One case (2026-11-16): a body the guest's player pushed
  up onto another rested there, its rest went out, then it slid down in the guest's game and was taken for the host's.
  Claiming its own rest moving again within 3 s as its own ("settles") made the suite worse (4 of 8: piles never
  settled, staging timed out); reverted.
- **2026-11-18, reruns of the 8:** `guest-push`, `host-push`, `host-push-mixed`, `host-tavern` pass;
  `guest-push-mixed` once passed, once timed out staging (a cheese wheel not resting on the lane); `guest-tavern` a rest
  2.2 units apart (round 2, object 64B33); `guest-carries-into-pile` timed out staging both runs (a cabbage still
  moving, a bucket resting off the lane); `host-carries-into-pile` the carried object moving 18.3 s on the guest in the
  middle round (vanilla 1.9 to 10.5), a shape not listed before: after the carry, the guest's copy of it keeps
  moving. Run in batches: the duo's 15-minute cap takes a longer run's games when someone waits.
- **2026-11-16, dev's full run:** 5 of the 8 passed; `guest-carries-into-pile-like-vanilla` (a rest 3.4 units apart),
  `host-carries-into-pile-like-vanilla` (staging timed out) and `host-push-mixed-like-vanilla` (a pot turning 7 and 11
  times where vanilla turns up to 6), each a shape below.
- **Staging times out now and then** (`stage_objects`, "[host] ... rests on the lane"): a staged object rests, then
  moves again with nobody near, past the 20 s wait. Seen before and after the pile changes; not traced.
- **`guest_drops_wheel_on_wheels_like_vanilla` not rerun** since its cause was fixed (2026-11-23, a guest's touch overrode
  a host's placement 2300 units away; GameTests `[placed]`): passing in the fast tests only.
- **Physics scenarios of the authority change, not passing or not rerun** (`agent/physics-audit`): on an earlier build
  `guest-grabs-orgnar-bottle`, `guest-push-like-vanilla` and
  `host-push-mixed-like-vanilla` passed once each. On an earlier build failed and not rerun: `guest-drags-host-corpse`
  (the grab broke at its first frame, so the corpse echo's fix is unproven in Skyrim; it has no fast test),
  `guest_drops_on_bottles_like_vanilla` (108.5 units, vanilla from 109.2), `host-tavern-like-vanilla` (9 turns, vanilla up
  to 8). None compared with dev.
- **A mask set on Orgnar's back snapped on the guest** (the 2026-11-23 playtest), not reproduced: `RestPlacer::kKeep`
  (`physics-sync.md`) is shown by fast tests only. Start: a real placement by a player's grab, both games traced.
- **Orgnar's copy leaning on his bar is posed 2 to 4 units higher, hands and feet 5 to 13 off** (measured 2026-11-23,
  before dev's pose blending, `physics.md`). Not read why.
- **2026-11-22, a guest's drop onto a pile** (`agent/physics-piles-drop`, final build; `physics-sync.md`, "A drop onto
  a pile"). Guest walker, 3 rounds a run: `drop_wheel_on_wheels` 3 runs of 3 as vanilla, `drop_on_bottles` 1 of 1,
  `pile_carry_release`, `tavern`, `push_mixed` 1 of 1, `carry_into_pile` 1 of 2 (the other a staging timeout, below).
  Still open: **`drop_on_pile` (a bucket onto nine tavern items) settles at the top of vanilla's range on the guest**:
  the middle round's seconds 5.8, 5.0 and 6.4 against vanilla's 2.5 to 5.8 (the let go bucket's 2.7 to 5.0) in 3 runs
  of 4, so `guest-drops-on-pile-like-vanilla` fails about as often as it passes; rests agree, no jump, no shake. Not
  traced: which bodies move last (the host's rests of the pile coming back after the guest's went out is the guess).
  After the review's changes (one run each): `carry_into_pile`, `drop_wheel_on_wheels` and `drop_on_bottles` as
  vanilla, `drop_on_pile` a staging timeout.
  Seen once and not traced: the host's copy of the wheel pile moving 13 s where the guest's settled in 6. The host's
  own drops onto a pile were not run.
- **2026-11-22, dev `aa723513`:** the full run passed `guest-push`, `host-push`, `guest-push-mixed`, `guest-tavern`;
  `host-tavern` (a jump 5.2, vanilla's up to 4.8) and `host-push-mixed` (staging: "no physics world, or this frame's
  picks are spent") passed in the rerun; `guest-carries-into-pile` 2 of 2 (jumps 7.6, 6.3), `host-carries-into-pile`
  2 of 2 (staging, then a rest 3.2 units apart and a jump 4.9). `guest_pile_release_falls` 2 of 2 (rests 2.2-5.7 units
  apart, then a let-go object put to sleep while it moved).
- **2026-11-28, dev `087613325`:** `guest_drops_on_pile_like_vanilla` 2 of 2 (the host's peak 332 and 308 against vanilla's 192 to
  302), `guest_drops_on_bottles_like_vanilla` 2 of 2 (the host's objects turn 6 and 7 times, vanilla's up to 5),
  `guest_pile_release_falls` 1 of 1 (16 turns, vanilla's up to 11.2), `guest-carries-into-pile-like-vanilla` 1 of 2
  (14.9 s, vanilla's 1.9 to 10.5), `guest-tavern-like-vanilla` 1 of 1 (a wine bottle never rests on the lane in 20 s).
  The pushes, `host-tavern` and `host-carries-into-pile` passed.

## Party scripts

### The werewolf's turn back

Stands alone: a crash, not reproduced. The stuck copy beside it is fixed (2026-11-28, below).

Agent task: Catch the crash itself: a crash bundle or a heap-history run that names the node 58360 was given.

Size: medium. Needs: the duo, heap history.

- **The guest's game can crash as the host's werewolf turns back** (2026-10-28, party-scripts-2). In
  `host-beast-form-stays-host` the client crashed in its copy's graph update (hkbBehaviorGraph 58360, after the
  copy refused `IdleWerewolfTransformation`), once in the heap (bhkThreadMemorySource) on dev's DLL.
  - Not reproduced since: 2026-10-29, 2026-11-18, 2026-11-22, and 2026-11-28 (`agent/werewolf-turn-crash`: 15 runs
    of the two beast-form scenarios, the first 6 with heap history and all with the quarantine, no crash and no
    double free).
  - What 58360 is (read in IDA): `hkbBehaviorGraph::GetOrCreateNodeClone`, the clone of a template node for this
    character from the graph's map (+0xE0), made by the node's vfunc +0x60 if missing. Read alone it does not say whose node
    faulted. Inferred: a node or map that is not this graph's, freed or from the graph a race switch replaced (the copy
    gets a new graph on each race, measured: `docs/re/systems/actor-state.md`, "A race switch and a copy's hands"). The 2026-10-28 copy replayed actions
    (before the graph stream); the forced sheathe on the old graph fixed below was one such write into a graph about
    to go, so it is a candidate, not a proven cause.
  - The same place as the other guest graph crashes: `travel-graph-crash` reads the clone made from 58360 (CloneNode
    59690) and `horse-replay-crash` the machine and graph-manager lock around 58359. Not shown to be one cause.
  - **The stuck copy, fixed 2026-11-28:** the end comparison's copy on `WeapUnEquip` (`46BAF`) and weapon state 3
    against its owner's `IdleWerewolfTransformation` and 0 (1 of 3 passed on dev) was a forced sheathe on the
    werewolf copy while its stream waited for the new graph's sync point, then a race switch that keeps a copy's
    weapon state (24669, 37925). A copy waiting for its sync point now takes its hands with it (8 of 8 passed; GameTests
    "A copy whose owner turns back from a werewolf plays no sheathe of its own").

## Party travel

### A passenger jumps 57 units as it takes the reins

Seen on the duo 2026-11-18; `party-shares-a-horse` (Whiterun plains, `cow Tamriel 0 -4`) is its scenario.

Agent task: read what hands the horse to a seated passenger and why its body jumps (start below).

Size: small. Needs: IDA, the duo (`party-shares-a-horse`), then GameTests.

- `party-shares-a-horse`, "the host gets off": the guest's own player, seated as a passenger, moved 57 units in one
  frame (19 ms) 0.84 s into the host's get-off, as the horse was handed to it. 1 of 3 runs; the other two smooth.
- Not the rider-off message: it reached the guest after the host's copy was already off (`Unboard ...: its copy on 0,
  sit state 4`) in every logged run.
- Start: trace the guest's player and horse around `PlayerTakeReins` (`EndMountPair`, `HoldRider`, 40725,
  `EvaluatePackage` 37401) with `riders_smooth`'s body trace; read what 40725 / the mount package do to a seated rider.
- 2026-11-22, dev `aa723513`: 1 of 3 runs, "the host gets off: [client 14] jumped 50 units in 16 ms at 0.77 s"; the
  other two passed whole (their end comparisons too).
- 2026-11-28 (`agent/idle-clips-crash`, heap history and quarantine on): 1 of 1, at another step, "the guest gets
  on: [host FF000834] jumped 67 units in 31 ms at 1.67 s" (the host's game, its horse).

## Plugin compatibility

### Quest start and stop events

Needs the intended consumer installed.

Agent task: Install Experience, find the native sources of `TESQuestStartStopEvent` and make a plugin see each stop
once.

Size: medium. Needs: duo with mods.

- **Quest start/stop notification parity is open (mod work).** Vanilla guest journal, stage and completion
  synchronization works, but a plugin consuming only TESQuestStartStopEvent can miss a stop. The audit removed
  the additional relay after it produced host stop 1 / guest stop 2 on a native turn-in
  (`build/check/evidence-audit/native-gameplay.log`). Experience and Skill Uncapper compatibility is not started.
  - Start: investigate actual native notification sources with the intended consumer installed. Do not synthesize
    another stop from flag changes or add a timing-based duplicate filter. Native counters remain available through
    `quest_fragments`; journal/reward tests keep their vanilla stage and completion assertions.

## Crime and aggro

### A guest's take leaves the host's item reference enabled

`guest-theft-at-bar-bounty` (and `guest-theft-warned` after its give-back) fail their end comparison on the bottle the
guest took off Orgnar's bar: `33288 (ALCH 64B36): flags 0x29 vs 0x829 (bits 0x800); owner 64B36 vs 35D44`. On the guest
the picked-up reference is deleted and disabled with its owner kept; on the host it is deleted but not disabled, and
its `ExtraOwnership` names the bottle's own base. Measured 2026-11-29 on the branch of PR "The fine ends an NPC's
fight with a guest" with no give-back (the take alone), 2 of 2; the host logs `delete 33288` for it. Not read: which
call the host runs for a guest's pickup of a reference it did not create (`HookPickUpObject` 40533 on the host's copy?)
and what writes that ownership. Second, `guest-theft-warned`'s warning walk reached the guest's copy in 2 of 3 runs
(the third: no given-back in 30 s, nothing in the host's log after "Steal warning: to the guest's copy").
On PR #191's final code (2026-11-30) `guest-theft-warned` reached its end and failed on 33288 as above;
`guest-theft-at-bar-bounty` stopped earlier, its guest's crosshair on 33284 (108 units) instead of the bottle.

Also open from the same entry ("The older crime scenarios"):

- `guest-ivarstead-fine-mouse` (deleted 2026-12-01), `-fine-mouse-sweep` and `-jail-mouse` (a Rift guard, placed items; not the
  `guard_arrest` fixture): 2 of 2 each on 2026-11-28, dev `087613325`, "the guard naturally arrests the party" timed out
  after 20 s. On PR #191's final code (2026-11-30, one combined run): `-jail-mouse` passed; `-fine-mouse-sweep` the
  same timeout; `-fine-mouse` reached its end and failed the comparison on the sharpening wheel 101970 (FURN 6E9C2,
  its pose turned differently).
- A warned guest's give-back is proposed once (`CrimeService::GiveBack`): if the host's copy of the guest does not hold
  the stolen stack yet (its items part pending), the host moves less or nothing and nothing retries.

Agent task: read the host's path for a guest's take of a placed (non-created) item in IDA, fix the host's reference
state, and rerun both scenes, then the three Ivarstead arrests.

- The party-alarm controls: `guest-lockpick-party-alarm`, `-murder-` and `-assault-` time out at "the host is unseen in
  the guest theft control" (2026-11-30, PR #191's final code, 1 of 1 each; `-assault-` the same on 2026-11-29). The
  invisible host is heard: the `sight` readout gives sight 0, sound 178, target noise 100 (timer 0.9), level 171.
  `-pickpocket-` and `guest-container-theft-and-fine` passed. Not read: what makes the host's noise after
  `setav invisibility 1` and the fresh witness's spawn.

Size: medium. Needs: duo.

## Combat

### A guest's game stalls on its first swing

Seen once, 2026-11-27, in `melee-client-hits-host-npc` (now `client-melee-kill-credit`) on the branch of PR #150 before its melee fix
(`HookDamageActor`, `HookStagger` off `World::Get()`): the guest's game gave the harness no answer for 3 s at the
guest's first swing (`graph_bool` for `IsAttacking`: "refused: no answer"), then went on; the rerun passed. Evidence:
that worktree's `build/coop-test/results/20261127-122636-96390f`. Not investigated: a stall that long on a first
swing reads like a file load on the game's thread (the swing's clips) or a lock held, not a slow frame.

Agent task: `coop_test.py scenario --repeat 10 client-melee-kill-credit` on fresh games; on a stall, the watchdog's
report and the guest's log around the swing say what the main thread waited on. Not seen in ten runs: delete this.

Size: small. Needs: the duo.

### A trap's hit on a horse handed back

Agent task: keep a trap's hit on a horse whose guest rider just got off: a GameTests flow that ends the dismount between
the contact and the script's hit, the horse losing health once.

Size: small. Needs: no duo first (GameTests).

- **A hit lost in the hand-back** (review of PR #187, 2026-11-29, read, not measured): after the dismount
  `HostClaims::GiveBack` makes the host the horse's owner while `HostTakeBacks` keeps the host's engine actor a copy
  until its last graph update plays. A trap's `ProcessTrapHit` in that window: `TrapRules::OfHit(Copy)` asks the owner,
  and `HostCombat::OnTrapHit` drops it because the owner is the host. Neither game applies it.
  - Start: `HostCombat::OnTrapHit`, `HostTakeBacks`.

## Found by the playthrough flow

### The host's copy after a door

Copies of a player.

Agent task: Find why the host's copy on the guest stands sunk after the host goes through a load door and back.

Size: small. Needs: duo.

- **The host's copy is 26 units in the floor** (every run reaching `reward`). After the host goes into the Riverwood
  Trader and out (two load doors) and walks to Faendal, the guest sees the host's copy sunk 26 units. Start: how a
  copy is placed when its owner changes cell and comes back. (Its empty left hand was fixed 2026-11-07:
  copy-hand-spells.md, "Selected, not held".)
  - The 2026-11-06 run that reached `leave` (out of Embershard Mine) read every body sunk 21 to 25 units: both owners
    and both copies. So "sunk" may be the body check's floor reading at a door's arrival spot: check it against
    vanilla first.
  - Test: the flow's `reward` and `leave` steps (SEEN: `placement.position`).
- **Unclear (triage 2026-11-28):** not rerun since copies stopped being stepped toward the cell they left and late
  snapshots stopped taking a copy back (58583b68f, 7d64cb1d1, 2026-11-25; `copies_keep_place_through_door` (now `copies_keep_place_on_arrival`)). The
  flow's `reward` step against a session-idle game at the same spot settles it.

## Found by the full runs of 2026-11-11 and 2026-11-12

From the three full runs on the graph input stream's branch (388 scenarios each; progress.md, "Test suite"). Every
entry here showed on dev's plugin too, or passed alone on both builds. They were triaged from the runs' messages: their
engine paths are still to be read (step 0, CLAUDE.md). The run-by-run sorting of those failures is in git history
(this file before 2026-11-16).

### A guest's store of an item held in a list

Stands alone: one container scenario.

Agent task: Make the guest's own removal of a stored item take it from the list that holds it.

Size: small. Needs: the duo (the fake holds no plain lists on an actor).

- From the review of PR #83 (read, not run): a guest storing an item its game holds only in a list that reads as
  plain (worn, or a roll's `ExtraLeveledItem`) gets a plain negative grant (`ContainerTransfers::Stack` clears the
  worn flags). `TESObjectREFR::AddOrRemoveItem` passes no list for it, and 16059 takes only the loose count, so the
  guest keeps the item the chest was given. The host's side moves the copy's real list (`HostEngine::TransferContainer`).
  Dev does the same on the guest.
  - Start: in `AddOrRemoveItem`'s plain removal, take the rest through the lists that read as plain, each by its
    `ExtraCount`, as `SetCarriedStacks` does.

### A party item removed without its tag

Stands alone: one party stack on a player's copy.

Agent task: Make a party item a guest's game removes without naming its stack (console `player.removeitem`, a script's
`RemoveItem` of the base) leave every player as the party's store says.

Size: small. Needs: GameTests, then the duo.

- **The host's copy keeps the key** (2026-11-19, `party-item-moves-guest` then `guest-pickpockets-lucan` in one boot):
  the first scenario's cleanup removes "[P] Key to Breezehome" (`93B08`) from the guest's player by console; the
  removal's event names no stack, so it is no party change (HostPartyItems), and since one-simulator.md piece 3 nothing
  else carries it (a player's items part leaves party stacks out). The host's copy holds 1, the guest 0; the next
  scenario's end comparison fails on it. Before piece 3 the relay took it off the copy, the party's store still at 1.
  - Start: `SendRemoval` (TESObjectREFR.cpp) reads no list for a plain removal; what the party's store should do then.
- **Both copies keep it** (2026-11-19, review of PR #83): a player's copy now applies only its owner's private items and
  keeps its party stacks as the party's store sets them, so after that cleanup the store's 1 stays on the host's and the
  guest's copies (players 0), and `party-item-moves-host` run next stops at "a player carries [P] Key to Breezehome to
  begin with". Alone on a fresh boot it passes.
- 2026-11-22, dev `aa723513`: the second shape again in the full run, `party-item-moves-guest` stopping at its start
  (`{'host player': 0, 'host copy': 1, 'client player': 0, 'client copy': 1}`) after the party-item scenarios before
  it, and `party-quest-item-guest` beside it ("a player carries the Golden Claw to begin with"); both passed in the
  shuffled rerun.
- 2026-11-23 (`agent/golden-claw-quest`): `party-item-moves-guest` passed, then `party-item-moves-host` stopped at its
  start with both copies holding the key: the cleanup removed it from both players by console 0.1 s apart.
- 2026-12-01 (the audit): the baseline now compares what each player and copy carries, so the flow that leaves the
  stack fails at its own cleanup, 3 of 3: `party-item-moves-host` and `-guest` (both copies keep the key),
  `party-quest-item-guest` (the Golden Claw), `party-buys-house-host` and `-guest`. The baseline save puts it back.
- 2026-12-02 (agent/party-items): a key is no party item now, each player's copy its own (a console removal is an
  ordinary removal), so the key shapes are gone. Left: a quest item's mirror, 2026-12-02 3 of 3 at cleanup (`party-quest-item-host` and `-guest`'s Golden Claw,
  `alias-key-taken-guest`'s alias key: both copies keep it).

### Cover plates after the host leaves

Stands alone: seven references' pose.

Agent task: Find what turns the seven `CoverPlate01` activators on one game after the host quits to the main menu
(the MCP's `quit_to_main_menu` on the host, then a load; `host-quits-to-main-menu` was deleted 2026-12-02).

Size: small. Needs: the duo.

- **Seven activators end posed differently** (2026-11-11, every run on both builds, `host-quits-to-main-menu` and
  `host-ingredient-knowledge-control`): ACTI `1BA5A`, references `402A8AC`, `402A8AB`, `402A8AA`, `402A89B`,
  `402A1B8` among them, nodes `CoverPlate01`, `:18` and `:8` "turned differently". The same seven every time, in two
  scenarios that share a place, so a property of the place's animated plates rather than of either scenario: an
  ambient animation each game runs on its own clock, which the world check should then not compare, or a state one
  game misses.
  - Start: whether the plates animate with nobody touching them (two world checks a few seconds apart on one game).
- 2026-12-02, `agent/transfer-simplify`: `guest-joins-from-main-menu-as-kept-character` (now `guest-picks-character-at-join`) fails on the same seven plates
  after every join step passed. Measured on a fresh duo, dev `7a42189ca` too (`world_state` details, plate `402A8AA`):
  right after boot the **host** (`coc QASmoke`, no load) has `CoverPlate01`'s world rotation (the node's
  `NiAVObject::world`, read by the harness) without its local turn (`0, -1, 0`), the guest has it (`0, 0.97, -0.22`,
  the 13 degrees). So the host is stale from boot, not only after a quit and load (measured). The scenario passed on
  dev only while the guest's join load left it as stale (inferred, not measured after dev's join); on this branch the
  guest keeps the turn after its load (measured, the scenario's failing check).
- 2026-11-22, dev `aa723513`: `host-quits-to-main-menu` 2 of 2 and `host-ingredient-knowledge-control` once (its
  rerun crashed the guest first), the same seven plates.
- **Read, 2026-11-22 (piece F, duo, plate `402A89C`):** before the quit both games agree. After it the graph
  states are byte-equal (`Ready`) and `CoverPlate01`'s local turn is equal (about 13 degrees about x); only its world
  turn differs, and the stale side is the **host**, which loaded its own save: its world turn is the parent's alone
  (the local turn never carried up), and its 3D lost flag `0x4000000`. The guest is right because our `ApplyGraph`
  updates the node after restoring (2026-10-29). One run also failed earlier, on the guest's rejoin ("couldn't join
  (unreachable)"). Vanilla (the stand-in, no plugin of ours; its new `@node` readout): after an
  in-game save and load in QASmoke (the load shown by the player put back from z 8884 to 6976) the cover's world turn
  is still right, flags `0x8000e`. So vanilla's load does not leave it stale; the host in session does.
- **Narrowed, 2026-11-22 (duo; the stand-in's `@node` and `@quit`, the MCP's `quit_to_main_menu` verb):**
  - Right: vanilla after an in-game load, after a load from the main menu at boot, and after `@quit`
    (`Game.QuitToMainMenu` 55490) then a load; our plugin after a fresh load from the main menu at boot, and after an
    in-game save and load in session.
  - Stale: our host, on the load right after it quits its session to the main menu (System > Quit > Main Menu), before
    any guest joins (world turn `0, -1, 0`, the parent's alone); a second, in-game load puts it right.
  - Still stale with these hook files off (`SKYRIMCOOP_DISABLE_HOOKS`, three runs): Animation, FormChanges, References,
    TESObjectREFR, SaveLoad, SaveLoadManager, LoadGameEvents, PortalGraphFix; HavokStepFix, TimeManager, Sky,
    CopyRagdollPhysics, RagdollWatch, PlayerHands, PlayerCollision, SwingWatch, KnockState, MeleeStagger, Projectile,
    NiCamera; and the 41 gameplay files from Actor to WorldEvents. Not tested: BSTimer, BSThread, LoadingScreen,
    LockOrder, PlayerCharacter, QuitToMainMenu, VirtualMachine, HUDMenuUtils, BSTaskletManager (a run with these off
    booted, then was not read); SkyrimVM64 (the main loop), BSGraphicsRenderer, Memory, input, menus and UI stay on
    for the session to run; and code the switch does not cover (the graph stream's hooks, our services).
  - Cosmetic (a cover drawn at another angle on the host until the next load); parked by the user, 2026-11-22.
- 2026-11-28, dev `087613325`: `host-quits-to-main-menu` 2 of 2, `host-ingredient-knowledge-control` once (its rerun failed on
  the guest's player still casting `409782` against its copy's nothing).
  - Start: the run with the nine untested files off; then what our session's end leaves for the next load.
- 2026-12-02 (`agent/full-run-fix`): `quest-dresses-every-player` passed its steps and failed its end comparison on the
  same activators (`402A89C`, `402A8AA`, `402A89B` among the seven), after the duo booted with the mods and again
  without them (no quit to the main menu in it): a boot or load, not the quit, is the common part.

### A follower's party ahead of its copies

The common shape of the end comparisons in towns: copies of the host's townsfolk and animals trailing their owners, or
off their owners' furniture, when a scenario compares the games after a travel, a rejoin or a load. A player would see
an NPC standing apart or not sitting, if it lasts.

Agent task: Find why NPCs' copies are 65-150 units from their owners when `follower-travels-with-anchor` compares:
whether the same actors agree two seconds later (`expect stays`). If they do, the scenarios' waits are the bug and this
moves to Test tools; if not, read what holds the copy (its goal, its furniture).

Size: small. Needs: the duo.

- **`follower-travels-with-anchor`** (every run since 2026-11-11): Stump 111-159 units from his copy, Dorthe 124, an elk
  65 (41 of it in height: the copy on the ground plane, z -147.0, its owner at -105.9). The actors differ each run and
  all were moving.
- The same shape elsewhere (2026-11-22 to 2026-11-26): `save-load-gate` (Dorthe 103 units; Hilde sitting on the host
  and standing on the guest, `sit_sleep` 3 against 0), `copy_holds_furniture_prop` (Dorthe 58), `guest_shows_only_hosts_npcs`
  after its rejoin (Olava, Lucia and Sigurd sitting on the host and not on the guest; Mila Valentia 66 off),
  `rejoined-guest-sees-rider` (villagers' sit state, a rabbit 121 units off, Dorthe 94, an elk's facing),
  `copies_keep_place_on_arrival` (Embry and Hilde `sit_sleep` 0 against 3; rabbits drawn against sheathed), and in
  Solitude `guest-trips-platform-guard` (townsfolk scattering from the interrupted execution 57-94 units off; Roggvir
  facing 57 degrees apart).
- Creatures' copies 57-58 units off their owners in height alone, x and y within a unit (`wolf_copy_turns_with_owner` (now `copies_follow_owners_graphs_in_town`),
  2026-11-09: wolf `9B0DB` 58 below, deer `8480B` 57 above), their graphs equal to their owners' throughout. Unread:
  what holds the copy's capsule at that height.
- 2026-11-28, dev `087613325`: `follower-travels-with-anchor` 2 of 2 (Stump 152 units, Dorthe 124, Hilde seated on the host only, an
  elk). `save-load-gate` failed twice at other points: "the door's autosave did not restore the party outside the
  inn", then a wolf's `stamina_regen.delay` 2.7 on the host and 0.0 on its copy.

### Failures only deep in a long run

Each passed alone on both builds: something an earlier scenario leaves behind, or a rare race.

Agent task: Rerun each with the scenarios that ran before it in the full run (`build/coop-test/results/` keeps the
order) and file or fix what it finds.

Size: medium. Needs: the duo.

Each failed in the full runs (2026-11-11 to 2026-11-22) and passed alone. The others of that list passed in the full
run of 2026-11-22 and were dropped (triage 2026-11-28).

- **`dialogue-refused-pick-restores-list` (now `dialogue-question-answered-by-who-can`)** (see also [The guest's chat misses a refused
  start](#the-guests-chat-misses-a-refused-start)): "[client] its chat shows the host's refusal". 2026-11-11, 2026-11-16 (the
  run's 25th scenario, so not only deep in a run) and 2026-11-22 (the 23rd); passed in each rerun.
  2026-11-28, dev `087613325`: the same in the full run, passed in the rerun.

## Seen in the final review's duo runs (2026-11-12)

Each line is a run of the branch's current code unless it says committed build. All are intermittent; none is read yet
(step 0, CLAUDE.md). Rates are from runs of 3 to 6, so they say "sometimes" and no more.

### No kill move on a giant, sabre cat or bear

`kill_move_table` (host attacker, 2026-11-25): trolls pair, but every giant, sabre cat and bear row swings plainly. The
swing's target is the victim (the harness's `kill_move_check`: `should_attack_kill` and `killable` true, `attack_target`
the victim; a reused form id made it look like an earlier victim at first). Same on dev `c5265779` (A/B on the duo).
Draugr too: 7 of 7 rows on `agent/compass-enemy-dots` (2026-11-25), not compared with dev.
2026-11-28, dev `087613325`: `kill-moves-every` 257 rows wrong, the guest attacking too: "no kill move: sabre cat, dagger" and on,
with `should_attack_kill` and `killable` true.
Which of the kill move idles' conditions refuses (the race roots, `GetTargetHeight`, `GetRelativeAngle`, the attack
data) is not read (kill-moves.md, "Every kill move").

Agent task: the same swing in the stand-in (`vanilla_start`): if vanilla plays it, read the idle tree's pick (24570)
for a giant in our game.

Size: small. Needs: the duo, IDA.

### A victim the host removes while the guest holds it stays on the guest

`kill-moves-every` (2026-11-25, the guest attacking): the guest took a bear for a kill move (its own AI state records for
session 0x5F from 12:19:52), and the host's stage removed the bear while the guest still held it. Inferred, from one log: on the host it was a
copy then, so no removal reached the guest (a search of its log found none for 0x5F): the guest's bear went back to a copy with no
owner (`desync`: "copy in client with no owner"), and the guest's next swings aimed at it (damage to 0x5F, a refused kill
move on it) instead of the new victim. Not reproduced alone (the bear
rows never paired, so nothing was taken). The claim and give-back path (`ClaimService`, `KillMoveService`) is
suspected; never A/B'd against dev, so the copy combat groups' change is not ruled out.

Agent task: take a host NPC for a guest kill move, remove it on the host before the give-back, and read whether the
host's removal of a copy it lends out reaches the holder.

Size: small. Needs: the duo.

### A kill move's dead copy awake or lying apart

`kill-moves-by-weapon`, 4 of 14 rows in one run (2026-11-22), all a guest's kill move, the copy on the guest: its
ragdoll still awake 30 s after the death, twice (a bandit under `2HMSlash`, a wolf under `1HMWolfA`: the log shows
`CopyRagdollPhysics: ... at its owner's rest: step 0 (22 bodies, near false, still false, woken true)` and no later
step), and asleep but 6 to 10 units and 12 to 29 degrees off its owner's body on 8 and 2 bones (`KillMoveD`,
`ShortC`; `rests asleep` then `step 3 (near false)`). The other 10 rows, the host's four among them, lay alike. The next run: 1 of
14 (`ShortA`, 11 bones 8 to 9 units off). Also unread: the host's `2HMSlash` row gave no `KillActor` and no dying
state in its trace on either game, both runs (the verb now says so). Not
read. Not known: whether the copy's death taken when heard (that day's change, about 100 ms before its owner's
frames) adds to it; 16 rows on the builds before and after that change lay alike with a 15 s wait.

2026-11-28, dev `087613325`: 1 of 14, the guest's `pa_KillMove1HMGrappleStab` with an iron dagger: the dead victim's 18 bodies still
awake.

Agent task: `kill-moves-by-weapon --repeat 3` with a `RagdollTrace` of each victim, then read why the rest's steps
stop at 0 (`CopyRagdollPhysics`, `BodyPrediction::StepToRest`).

Size: small. Needs: the duo.

### A claimed kill's victim holds its pose for the host's replay

On the game of a guest that kills a host NPC with a kill move, the victim holds its clip's last pose 0.08 to 0.35 s
after the blow before it drops (26 kill moves, 2026-11-22, `kill_move_on`; 1.5 s and more before that day's two fixes,
`docs/re/systems/kill-moves.md`, "The claimer's victim waits for the host's word"). The death is the host's, and
the host's game kills at its own replay's `KillActor` (`HostTakeBacks`), which runs that far behind the guest's clip.

Agent task: decide whose ragdoll starts first. The host killing at the give-back (before its own replay's blow) or
the claimer dropping its victim at its own `KillActor` both start one game's ragdoll ahead of the other's frames;
measure the pull that gives a copy (`RagdollTrace`) before choosing.

Size: small. Needs: the duo.

### Sync points asked for over and over

Whole-session logs of the duo show some copies starting on a new sync point about every sixth update for long stretches: one
actor 1189 times on the host, one hare 384 on the guest, against 69 and 127 restores logged in the same sessions. In the
last three-scenario run, starts and restores matched (4 and 4, 32 and 32). Which scenario loops, and whether the asks, the
points or the logging is what repeats: not found. It costs messages and a graph restore each time, so it is the first
thing to look at when the host is profiled in a crowded cell (graph-input-stream.md, "The final review").

Agent task: log why `ShouldAsk` fires again for one looping actor (`Asked` reset by `Feed` on a gap, `Replay` on a failed
load, `SeeGraph`), in the scenario that shows it.

Size: medium. Needs: the duo, GameTests.

## Found by the full run of 2026-11-16

From the 402-scenario run on dev (`0a2f618a`, this triage's branch): 364 passed, 38 failed; then three reruns of every
entry's scenario that had passed, and of the failures new to this file. Each entry below was not listed before.
Evidence: `build/coop-test/results/<time>/at-failure.json` in the `triage-bugs` worktree. Their engine paths are still
to be read (step 0, CLAUDE.md).

### A guest that never arrives after a fast travel

`party-fast-travels`, 1 of 5 runs (the full run; `20261116-172932-1b1cf2`, `-172936-b39f96`): "[client] arrived in
QASmoke" timed out after 60 s, and the cleanup then got no answer from the guest's game (`{'cmd': 'dialogue'}
refused: no answer`), so the duo was booted again. It passed 3 of 3 after; its lock audit passed each time (the alias/list
pair: lock-order.md, "Reports read"). Not read: the guest's log through the travel.

Agent task: read the guest's log from the travel to the timeout: a load that never ended, or a hang.

Size: small. Needs: the evidence above, then the duo (`party-fast-travels --repeat 8`).
- 2026-11-22, dev `aa723513`: `party-fast-travels` passed; `late-join-gets-load-door-lock` (deleted 2026-12-02) failed the same way once
  ("[client] arrived in QASmoke" timed out after 60 s, then `{'cmd': 'dialogue'} refused: no answer`; passed in the
  rerun). The guest's game had crashed: `crash-2026-11-22-03-04-37.log` in the worktree's client prefix, a null read
  (`+0x18`) in `hkbBehaviorGraph` code (60025, from 59686, 59311, 58329) under our graph hooks (two frames of ours,
  from 63587 and 63358). So at least one such hang is that crash.
- 2026-11-28, `agent/travel-graph-crash`: the engine path read in IDA
  ([behaviour-expressions.md](re/systems/behaviour-expressions.md)); the crash log is gone. The faulting function
  is an expression modifier's evaluate (60025). Its only read that faults at `0x18` is the compiled set's (its memory
  router reads fault at `0x10` first), and the update (59686) checks the modifier's expressions but not its compiled
  set (`+0x58`): the crash points at a modifier with no set (inferred, no log). `0_Master.hkb` has one,
  `BodyMorphWeightExpressionModifier`, enabled on the players and the copies sampled. A set is built only by a
  template's precompute and a clone takes its template's as it is then (59684); a release (58977) nulls it. Which
  branch of our hook (63587) reached the real update is unknown: passed through, a recording owner's, or a copy's
  stream replay. The harness readout `graph_expressions` (new) showed every clone and template compiled on both
  games, the players and their copies, before and after a party travel to Riverwood. Not reproduced:
  `party-fast-travels` 4 of 4 and `late-join-gets-load-door-lock` 4 of 4 passed with heap history on, no crash.
  - Compared with the other two guest graph crashes: the werewolf's is in clone creation (58360) in a copy's update,
    the horse's in a state machine's exit (59411) from a replayed event. This one's faulting node is a modifier in an
    update; a replay may or may not be in its stack. All three need a node clone in a state the engine never leaves
    it in, so a shared cause would be how our code makes, replays or frees clones; nothing read so far shows that.
  - Next: a crash log with registers. The modifier is `rbp` in the unwound 59686 frame (its name at +0x38), and the
    hook's branch shows in our frames' lines. The heap quarantine cannot catch a freed node: clones and sets come
    from the Havok memory router's heap (59690, 59688).

## Found by the full run of 2026-11-22

From the run on dev `aa723513` (one-simulator.md pieces 1-10 merged; the header above). Each entry failed in the full
run and again in a shuffled rerun of every failure, unless it says otherwise. Evidence:
`build/coop-test/results/<time>/at-failure.json` and the client prefix's `SKSE/crash-*.log` in the `bugs-audit-suite`
worktree. Engine paths are still to be read (step 0, CLAUDE.md) unless an entry says read.

### A host 980 units from its saved place after a load

`held_copy_shown_again_frees_no_list_twice` (2026-11-22, `agent/copy-teardown`): 3 of 10 runs failed
`host_loads_party`'s "[host] did not return to its saved place: at [-1189, 1513, 6976], saved at [-363, 2035, 6976]",
each the first run after a duo boot inside a batch; alone it passed 5 of 5 and through the MCP 2 of 2. The party had
gone to the Ivarstead inn and back to QASmoke seconds before the save. Measured: `coc QASmoke` lands the host at
(-365, 2034), so the saved place is right and the load (or something after it) left the host elsewhere in QASmoke.
`host-quickloads-party` (no travel first) passed 4 of 4 beside it. Not read: what is at (-1189, 1513), and the
host's log through the load.

2026-11-28, dev `087613325`, 1 of 1 (after a duo boot in a batch again): at (-1211, 1500), saved at (-363, 2035).

Agent task: read the host's log from `load HostLoadSelected...` to the check in a failing run (a queued travel or an
arrival placement replayed after the load?), then the engine path it names.

Size: small. Needs: the duo (`held_copy_shown_again_frees_no_list_twice` after another scenario, `--repeat 4`), IDA.

### A copy at Sheathed while its owner draws

`client-angers-host-ally` (now `guest-angers-ally-party-enemy`) 2 of 2 (2026-11-22): the guest burns the host's ally Lydia until she turns on it; every step
passes, then the end comparison finds her owner at `state.weapon_state` 2 (Drawing, `WeaponState.h`) and her copy on
the guest at 0 (Sheathed), both times. Neither capture shows a transition: whether the copy's draw never started, or
started and was undone, is not read.

**Unclear (triage 2026-11-28):** piece D's fixes for a copy left drawing or sheathed against its owner (b5657ebee,
f9b978cfe) landed after this run; `client-angers-host-ally` (now `guest-angers-ally-party-enemy`) was not rerun. Its owner itself read Drawing (2), a
passing state, at the end. Rerunning it settles whether this is left.

Agent task: trace Lydia's weapon state on both games through the fight, then read where the copy's draw starts or
fails to.

Size: small. Needs: the duo, then GameTests.

### The party's sword unnamed at a merchant

`party-item-sold-guest`: on 2026-11-22 (2 of 2) the guest's barter list lacked "[P] Iron Sword"; on 2026-11-23 the tag
showed (quest-object tags were fixed 2026-11-27, 606168380) and a later step failed:

2026-11-23 (`agent/golden-claw-quest`, 1 of 1): the guest's sale found "[P] Iron Sword" and went through (nobody
carried it, the purse was paid); the host's buy-back then failed, Belethor on the host listing no sword. The host's log
shows the guest's sale only as the guest's count change (`Party item 12EB7 ... asked -1`, no container put): the sold
sword reaches no merchant on the host, so there is nothing to buy back. Not read: where a guest's barter sale goes.

2026-11-28, dev `087613325`, 2 of 2: the tag missing again, "[P] Iron Sword is absent" with a plain "Iron Sword" listed, after
606168380.

2026-12-02: party items are only what a quest alias holds now (`[Q]`); the scenario's tagged sword stands for such an
item (a quest's sword sold), not a reward, which is each player's own copy.

Agent task: read where a guest's barter sale lands on the host, and check the tag in the guest's barter list again.

Size: small. Needs: the duo, then GameTests.

### A dragged corpse's copy apart from its owner

`guest-drags-host-corpse` 2 of 2 (2026-11-22): the guest drags a host wolf's corpse back. First run: its copy on the
guest does not lie as the host's body (bones 1 to 19 degrees and 1-8 units off). Second: "[host] the ragdoll of
FF0019A6 comes to rest" timed out after 30 s. Not read.

Agent task: trace the corpse's bodies on both games after the drag (`ragdoll_trace`), then read which game's rest is
kept.

Size: small. Needs: the duo, then GameTests.

### Seen once in the run of 2026-11-22

Each failed once and passed in the shuffled rerun (or ran once). Recorded so a second sighting can join them.

Agent task: when one shows again, give it its own entry.

Size: small. Needs: the duo.

- `dive-host-player` (now `dive-client-player`): "copy's health while under water [97, 98, 99, 100], owner's 100".
- `names-in-every-case`: its end comparison found a container (`C2CE8`, CONT `C2CDD`) with 1 of each of about 15
  items on one game and 0 on the other.
- `guest-sets-down-item` (now `guest-throw-lands-where-thrown`): "[host] shows it where it rests" timed out after 5 s.
- `guest-bump-moves-host`: "[host] 1 objects back where they were" timed out after 30 s.
- `world-changes-reach-guest`: "the client's world does not follow the host's". Second sighting 2026-11-27 (the
  cleanup branch `20a4acde`, 1 of 8 runs that night): the `open` step, the host saw `lock_changed` and `open`, the
  guest only `lock_changed`; the next 4 runs passed.
- `guest-steals-created-item` (now `guest-theft-bounty-message`) (scene, one run): "the party's bounty is {'host': {}, 'guest': {}}, expected at least 1".
- `object-rests-beside-orgnar` (scene, one run): "[guest] cheese has the host's rest" timed out after 2 s.
- `guest-rejoins-while-joined` and `guest_shows_only_hosts_npcs` (scenes): see [Headtracking on copies](#headtracking-on-copies)
  and [A follower's party ahead of its copies](#a-followers-party-ahead-of-its-copies).
- `guest-weather-own-region` (2026-11-23, every step passed): its end comparison found a Snow Fox (`107C2B`, Winterhold)
  at `weapon_state` 0 on the host and its copy on the guest at 3 (Drawn). The reverse of
  [A copy at Sheathed while its owner draws](#a-copy-at-sheathed-while-its-owner-draws); not read whether its copy
  missed a sheathe.
  Second sighting 2026-11-28, dev `087613325`: the same fox's copy idle (animation action, event and idle 0) against its owner's
  `moveStop`.
- `guest-mounts-bought-horse` (now `party-buys-horse-host`) (2026-11-23, every step passed): its end comparison found Ria (`1A6D8`, QASmoke) at
  `values.stamina_regen.delay` 1.17 on the host and 0.0 on its copy. A new readout (the stamina-regen gates, same
  day); not read whether a copy's delay should follow its owner's at all.
- `guest-rides-host-horse` (2026-11-28, `agent/killmove-simultaneous-race`, right after `furniture-client-player`): the
  guest crashed (c0000005) 0.2 s after its mount package began, replaying the host's copy's graph input stream:
  `GraphStreams::Replay` -> `SkyrimGraphTarget::SendEvent` -> `BShkbAnimationGraph::SendEvent` 63591 ->
  `hkbBehaviorGraph::HandleEventOnActiveNodes` 58377 -> `hkbStateMachine::StartTransition` 59383 -> `SetActiveState`
  59390 -> 59411 (+0x24). 0 of 3 again in the same order on the same build.
  - Read in IDA 2026-11-28 (`agent/horse-replay-crash`; the engine path in
    [animation-replay-recovery.md](re/systems/animation-replay-recovery.md), "A machine's exit"): 59411 is
    `ExitCurrentState`, and +0x24 is its one load, `states[index]` (+0x90) with the index from +0x102 and the entered
    bit set. 59390 calls 59411 at two sites: on the machine itself (return +0xB3) and on each active nested machine in
    the sendEvents walk (return +0x18F); the crash log's frame gave neither. Both stay open: the outer machine with a
    valid destination index (59390 read `states[to]` just before) but an invalid current one, or a damaged array; or a
    nested clone whose +0x90 is first read there (a stale or wrong clone, inferred, not measured). Which copy is
    unknown (the log is gone): a horse copy restores from its sync point about 3 s before each mount here.
  - Not reproduced: 5 of 5 more (`furniture-client-player guest-rides-host-horse --repeat 5`, heap history 2,
    quarantine on). The quarantine poisons the game heap's tracked blocks (allocate 68115, free 68117 ->
    `HeapHistory::Quarantine`); whether Havok's node clones and their arrays come from there was not read, so the clean
    runs say nothing about those lifetimes.
  - Readout added: after every sync-point restore the guest warns of an active machine whose +0x102 index is past its
    states or whose states array is null, following no pointer (`Graph stream: <id>'s machine <node> after its
    restore`, with the entered bit, size and array address); silent in those 135 restores, which shows only the
    normal path. Our restore writes the owner's +0x102 onto the copy's clones (a declared member, so a plain runtime
    member), so a bad value from a restore would show there first.
  - Not the travel crash's cause (an expression modifier's clone sharing a template's null compiled set, 60025); the
    werewolf crash is in clone creation (58360): no shared evidence yet with either.

- Older single sightings, each not seen since in its scenario's later runs (moved here 2026-11-28):
  - `guest-makes-character-then-joins` (2026-11-11, 1 of 3): "[client] the starting kit changed", `F11B6` beside the
    two expected items.
  - The guest's horse menu lacked the bought horse (2026-11-16, once).
  - `knockdown-lies-as-host` (deleted 2026-12-01; 2026-11-12, once in about 25): Lydia's copy placed 62 units above its owner as she stood.
  - `death-spectate-guest` (2026-11-16, 1 of 7): the guest's player held effect `B8782` eighteen times before its
    death and none after its revive.
  - A deer's copy leaving water jumped 47 units in a frame and back (2026-11-24, `6E297` in Riverwood, `races`), on
    its first step after `Place`.
  - The HUD crashed in GFx (`FloatingQuestMarker::Update` 51676 on the guest, the compass update 51668 on the host;
    a read of 0xFFFFFFFFFFFFFFFF), 2026-11-15, once each, during physics trials.

## Found by the full run of 2026-11-28

The run of all 460 scenarios on dev `087613325` (this triage's branch; it changes no code): 369 passed, 44 failed, 48
never ran (a guest crash, the first entry, left the duo unbootable). Then a shuffled rerun of the 92, and of the 44 the
same crash stopped again. "2 of 2" counts the full run and a rerun. Evidence: `build/coop-test/results/<time>/` and
the prefixes' `SKSE/crash-*.log` in the `bugs-triage` worktree. Engine paths are not read (step 0, CLAUDE.md) unless
an entry says read.


### The guest's chat misses a refused start

`dialogue-refused-start` 2 of 2: the guest talks to a copy whose owner on the host is in combat, and "[client] its
chat says the host can't talk to them" times out after 10 s; the cleanup then waits for the host's conversation to
end. `dialogue-refused-pick-restores-list` (now `dialogue-question-answered-by-who-can`) misses its refusal in chat the same way, but only now and then.

Agent task: read whether the host refused (its log) and whether the refusal reached the guest's chat.

Size: small. Needs: the duo.

### The guest's Load list never opens

`guest-cannot-load` 2 of 2: the guest's console load and quickload are refused in chat as meant; then the host's
Journal > System > Load list opens and the guest's does not ("the load list opens" timed out after 10 s). **Unclear:**
since 9eab5ed60 (2026-11-27) a game's Load lists only the loaded playthrough's saves, so a guest with none may show no
list at all, and the scenario's expectation would be the stale part.

- 2026-12-01 (the audit), 3 of 3: the same timeout, and the Journal stayed open on the guest, so the next flow's
  input went to it (`guest_drops_on_bottles_like_vanilla`). The baseline now closes a left menu with Esc.

Agent task: read what the guest's Load list does with no save of its playthrough, then fix the scenario or the menu.

Size: small. Needs: the duo.

### A new guest's race list misses a press

`first-time-join-breton` (now `guest-makes-character-then-joins`) failed once (2026-11-28) at "[client] the race list takes the press": the race list's
highlight did not move for 5 s, then its end comparison differed on a door's lock level (`200CAAC`, 25 against 0).
The Body category's lost click of the same scenarios was the race menu's movie missing the cursor's move
([race-menu.md](re/systems/race-menu.md)), fixed in the harness; a press lost that way moves the focus off the list,
but no click comes before the race list in this scenario, so this one is not explained. The wait now prints the
menu's state (category, highlights, pending race change, loading icon, arrow, the movie's pointer).

Agent task: when it shows again, read that state at the timeout.

Size: small. Needs: the duo.

### A guest's rejoin from the host's menu load

`host-menu-loads-party`: "the guest loads the save from its store and rejoins" timed out after 120 s (2026-11-22, and
in the run of 2026-11-28's second rerun). Its full run failed earlier: Aela's copy on the guest with action, event and
idle 0 against her owner's `torchEquip`. Not seen in 2026-11-28's reruns on a fresh duo (PR #179, which fixed the
host's empty Load menu after a `coc` boot, a different failure). Since PR #179 the scenario first waits for "[host]
its load reaches the guest", so a load that never reached the guest fails there. 0 of 6 in the timed run (2026-12-03, after 2 of 2
on 2026-12-01): four times this timeout, once "the whole party loads and rejoins in the saved world" (120 s), once no
quicksave (below).

Agent task: when it shows again, read the guest's log from the host's load to the timeout: the store load, then the
rejoin.

Size: small. Needs: the duo.

### Seen once in the run of 2026-11-28

Each failed once and passed in a rerun, or ran once. Agent task: when one shows again, give it its own entry.

Size: small. Needs: the duo.

- `kill-moves-every`, 40 minutes in: the guest crashed in d3d11 as `BSTriShape::LoadBinary` loaded a water mesh
  (`Water2048`, `Ripples02`). The runner then could not boot the duo, so `guest-barter-follows-merchant-stock` went
  unrun (its full run had failed: "[client] the copy's reconcile takes the sword").
- `knockdown-front-and-back`: the copy's visible skeleton up to 17.6 units from its owner's.
- `dive-client-player`: the guest's player at `swimStop` and its copy on the host at `SwimStart`.
- `party-item-moves-host` and `-guest`: both players' copies carried the house key and neither player did, at the start.
- `party-buys-horse-host`: "[client] its player is off its horse" timed out (riding true, sit state 3).
- `created-chest-reaches-guest-empty`: "[client] does not take input: menus ['Fader Menu']".
- `dialogue-guest-s9-exits` (now `dialogue-guest-exits-alone`) ("the guest opens dialogue alone" timed out) and `dialogue-guest-picks-at-greeting-end` (now `dialogue-pick-reaches-host`)
  ("the host accepts the selected topic and INFO", the guest's SWF unchanged by the press).
- `rejoined-guest-sees-rider`: its end comparison on an iron longsword (`35514`): in the world on one game, inside a
  container on the other.
- `death-host-npc` (2026-11-29, `agent/player-combat-flag`, then 3 of 3 passed): the host crashed after the bandit's
  `resurrect`, in `Actor::Update` (37348) -> `GetEquippedWeapon` (38574) -> `AIProcess::GetCurrentWeapon` (39806)
  reading freed memory (the quarantine's poison) on a job thread.
- `host-drags-dead-guest` (2026-11-29): its end comparison on the wolf's `ai_state.head_track`, the host ['session 1']
  against the guest's copy [].
- `party-travel-mounted-guest` (2026-11-29): "[client] does not take input: menus ['Fader Menu']".

## Found by the audit of 2026-12-01

The full default run (463 flows) on `agent/test-suite-audit`, then each of its 49 failures 3 more times in one boot:
"2 of 3" counts those reruns. Logs: `build/coop-test/audit/` in that worktree.

### The guest's menu never takes a pick

Stands alone: the guest's dialogue menu after its copy's line.

Agent task: Find why the guest's dialogue menu stays locked after its copy's line in `follower-hireling` and
`dialogue-question-answered-by-who-can`.

Size: small. Needs: the duo.

- **3 of 3 each, and again alone** (`follower-hireling`, `dialogue-question-answered-by-who-can`,
  `dialogue-refused-pick-restores-list` (now `dialogue-question-answered-by-who-can`)): "[client] the menu takes a pick" times out after 10 s. The wait's readout
  shows two shapes. `follower-hireling`: nobody talks, and the guest's SWF holds `allow_progress 0` (state 1,
  3 options). `dialogue-question-answered-by-who-can`: the speaker's copy still voices its line 10 s on (state 1,
  `allow_progress 1`). Alone, `dialogue-refused-pick-restores-list` (now `dialogue-question-answered-by-who-can`) instead stops at "[client] its menu lists the
  client's answer, not being a Nord" (60 s).
  - Start: the guest's dialogue log and its SWF's `bAllowProgress` through the copy's line end (dialogue.md, "A press
    after a line's end").

### A guest's game hangs at barter

Stands alone: barter's stock after the host's script takes an item.

Agent task: Find why the guest's game stops answering in `guest-barter-follows-merchant-stock`.

Size: small. Needs: the duo.

- **3 of 3, and in the full run:** the guest barters with Belethor's copy, the host's script takes the named sword,
  and "[client] the copy's reconcile takes the sword" times out after 5 s; the guest's game then answers no harness
  command, and the runner boots the duo again. No crash log: a hang, not a crash.
  - Start: the watchdog's report on the guest's hang (`docs/design/testing.md`, Heap tools on the duo), beside the
    scenario's fix (barter's stock merges the merchant's own lists, 0x14023D080: `InventoryChanges::MergeInto`,
    16135, read in IDA, journal `agent-fabien-crashes.tsv`). The hang's cause is open: nothing here ties it to the merge.

### A guest crash in the head update

Stands alone: one crash.

Agent task: Find the freed memory the guest's head update read in `guest-weather-own-region` (deleted 2026-12-02:
recreate through the MCP).

Size: small. Needs: the duo.

- **Once, in the third rerun** of `guest-weather-own-region`: the guest crashed in our plugin, reading `0xDBDB...`
  (freed memory, inferred from the fill pattern; no allocation history was taken) on a job thread, in the `ActorHeadUpdateEvent` handler (`RunnerService`). On the stack: a
  `BSDynamicTriShape` "MaleHeadNord", its facegen material, and Character `FF000DFA`. Its other two reruns failed
  differently: an NPC's facing (Enthir, 23 degrees) and 18 banner poses at the end, then the guest stopped answering.
  The crash log: the guest's `SKSE/crash-2026-12-01-15-58-37.log`. PR #190 changed the head hook.
- **Again in the gate's shuffled run (2026-12-01), `party-panel`, 1 of 5:** during the flow's cog swap the guest
  crashed in our plugin reading `0x388` (`mov r8d, [rbx]`), a `QueuedHead` and a `BSFadeNode` "skeleton.nif" in the
  registers: `SKSE/crash-2026-12-01-22-16-26.log`. Not shown to be the same fault.
- **Again in the timed run (2026-12-03), `hands-survive-reload-host-player`, its first step:** the guest crashed
  reading `0x388` (`mov r8d, [rbx]`, `SkyrimCoop.dll+123E2B7`) in the `ActorHeadUpdateEvent` handler's lambda during
  the host's cog swap, Ysolda's `Character` and "skeleton_female.nif" on the stack:
  `SKSE/crash-2026-12-03-18-03-11.log` (the worktree's guest prefix). The same read as `party-panel`'s.

### The host's combat flag after a live scene

Stands alone: one field on the host's player.

Agent task: Find why the host's player ends a scene in combat while its copy on the guest does not.

Size: small. Needs: the duo.

- **2 of 3** `copy-leaves-water-with-owner`, **1 of 3** `dive-client-player` (and both in the full run, with
  `dive-host-player` (now `dive-client-player`) and `party-travel-mounted-guest`): the end comparison has the host's player
  `ai_state.in_combat` true and the guest's copy of it false. The baseline's reset stops the combat afterwards
  (`player.stopcombat`), so the next flow starts clean.

### Seen in the audit of 2026-12-01

Size: small. Needs: the duo.

- `death-wipe-host-loads`, 3 of 3: twice "the host's load restores the checkpoint on both games" timed out after
  120 s; once the host's player ended with the checkpoint's items (its baseline save put them back).
- `guest-push-mixed-like-vanilla`, 2 of 3: the host's object peaks at 339.7 and 333.3, under vanilla's 340.8
  (Physics, above): the guest's push is slower than vanilla's.
- `follower-guest-recruits` 2 of 3 and `follower-travels-with-anchor` 3 of 3: "desync before removing" the follower,
  on wildlife (an elk or a stump 90 to 120 units apart) and once Hilde's `sit_sleep` (host 3, guest 0).
- `party-item-sold-guest`, 3 of 3: barter lists the Iron Sword without its "[P]" (The party's sword unnamed at a
  merchant, above).

### Seen in the gate's shuffled run of 2026-12-01

Size: small. Needs: the duo.

`--tag gate --shuffle --repeat 5` on the audit's and test-speed's merged code, twice (`build/coop-test/audit/gate-5x.log`,
`gate-5x-2.log`). The second run, without the brewing flow: 45 of 51 flows passed 5 of 5, and those 45 are the gate.
The flows below left it and join again at 5 of 5 (failures in run 1 of 5, run 2 of 5):

- **The alchemy lab's arms after a guest brews** (`guest-poison-coating-reaches-host`; run 1: 18 failures in 13 later
  flows; the flow was deleted 2026-12-02 and none uses the lab now: recreate through the MCP):
  after it, QASmoke's lab `10196B` (FURN BAD0C) has `Emit_LargeOuterArms` and `Emit_LargeOuterArms:0` turned
  differently in the two games, still in both, for minutes (it ended at a host load or a restart). The brewing flow
  itself passes. Start: whether the host's game plays the lab's animation for the guest's copy.
- `guest_keeps_own_state_on_reload` (1, 1): the guest's `favorite_items` empty after the reload.
- `kill-moves-cross-frozen-copy` (now `kill-moves-cross`) (0, 1): "the two swings did not start a pair on each game: nothing crossed".

Once in run 1, not in run 2 (still in the gate):

- `dialogue-lucan-claw-under-stress`, 2 of 5: the host's engine says `MS13__0003BC61_1` twice more than the guest's copy.
- `guest-guard-arrest-fine`: "the guest follows the host's weather and calendar" timed out after 5 s.
- `ragdoll-lies-as-host`: the copy's body 14 turned back 7 times within a second, its owner's once.
- Four flows "left behind: calendar hour 12.08": the harness skipped the world's reset on a status read from before a
  load; fixed (the reset is unconditional again), none in run 2.

## Found fixing the full run's flows (2026-12-02)

`agent/full-run-fix`: the audit's FIX flows, their staging fixed, each run two or three times on the duo.

Seen once: `guest-murder-party-alarm` passed its steps and failed its comparison on two lock-order inversions on the
host, ours on the stack (`SkyrimSE.exe+0x8185a5 > +0x11d4493` against `+0x11d394e > +0x818c83`); 1 of 2 passed
after its staging fix. When it shows again, give it its own entry.

### A guest's drag of the dead host

`guest-drags-dead-host` (its staging fixed: the hidden host while the wolf takes the guest's copy), 1 of 3 passed
(2026-12-02): once "the dead player's own body lies 1 units from where it fell: the drag never reached its game" (as
once on 2026-11-28), once "[client] the copy FF000E14 does not lie as the host's body" (bones 15 and 17: 0.1 to 1.7
units, 5 and 6 degrees). 0 of 6 in the timed run (2026-12-03): three of each failure. The mirror,
`host-drags-dead-guest`, passed then and failed in the timed run's full run (the drag never reached the guest's game). The guest's held E on its copy of the host's
body must reach the host's own body, then every game lies as it.

Agent task: trace both bodies through the guest's grab and walk (`ragdoll_trace`, the flow's `RagdollTrace`), and read
whether the host's game receives the drag and which game's rest the copy keeps.

Size: small. Needs: the duo, then GameTests `[corpse-drag]`.

### No quicksave after a player's death and respawn

`host-menu-loads-party` 2 of 2 right after `guest-drags-dead-host` (2026-12-02; that flow failed once and passed once
before it), alone 1 of 1 passed: the host's Quicksave key reaches every input sink ("continue") and no save is written
("the host's quicksave appears" timed out after 15 s; the Saves folder holds only `coop-baseline`). The runner loaded
the baseline save between the two flows. Start: what refuses the save (the engine's own rules, combat or a death
still held, or our save hooks) after a host's death and respawn.

Size: small. Needs: the duo.

### The host's copy of a guest off the floor after a knockdown

`knockdown-front-and-back` 2 of 4 (the full run's audit, 2026-12-01): the host's copy of the guest's player sunk 32
units, or floating 34, in the check before Lydia is removed, while its owner stands. Cause not read.

Agent task: trace the guest's player and its copy on the host through the get-up (`RagdollTrace`), and read which
game's pose the copy keeps once its owner stands.

Size: small. Needs: the duo, then GameTests `physics_flows.cpp` (the knockdown cases).

## Found by the timed run of 2026-12-03

`agent/duo-timed-run` on `33f1a121a`: the full run once, shuffled, then 20 flows 5x shuffled
([the run](audit/timed-run-2026-12-03.md)). One run each unless counted.

### No three-word shout event from the guest

`fus-ro-dah-guest-hits-host` 0 of 6 (3 of 4 in the audit) and `shout-disintegrates-lying-host` 0 of 1: the guest is
taught the three Unrelenting Force words, equips the shout (its console says so), holds the Shout key 120 game frames
(the press and release reach every sink, "continue"), and no `spell_cast` event with the player as caster and the
three-word spell comes within 5 s. Measured only that: whether the guest cast nothing, a weaker word, or the shout
without our event is not known. The host's side,
`fus-ro-dah-host-hits-guest`, passed.

Agent task: trace the guest's shout through the hold (`trace_start`): its graph events and the spell it casts.

Size: small. Needs: the duo.

### The guest's hands after its own reload

`guest_keeps_own_state_on_reload` 0 of 6 (2 of 2 on 2026-12-01): every step passes, then the cleanup finds the guest
holding `FB99A` and `13790` against its baseline, the baseline save does not mend it and the duo boots again (about a
minute each).

Agent task: read what the flow equips last and what the reset unequips; whether the guest's reload gives back hands
the reset then cannot lower.

Size: small. Needs: the duo.

### A party quest item left on the copies

`party-quest-item-host` (`00039647`), `party-quest-item-guest` (`00039647`), `alias-item-guest-drops` (`000747FB`),
`alias-key-taken-guest` (`00093B08`), each once, each in its cleanup: the host's and the guest's copies still carry the
item (baseline 0); the guest's calendar 12.06 against 12.0 in two. Each broke the baseline (a save load). Passed once
each in the audit's run.

Agent task: read the reset's item return for a copy that carries a party item (the owner gives it back, the copy
follows) and whether the party-item path adds it back.

Size: small. Needs: the duo.

### A guest's witnessed theft charges nobody

`guest-guard-arrest-fine` failed both full-run attempts of 2026-12-03 the same way (2 of 4 in the history before):
"the witnessed theft charges the party" timed out (10 s), the witness seeing the guest (in view, 110 to 131 units).

Agent task: read what the witness's crime report does with the guest's copy on the host after it sees the theft.

Size: small. Needs: the duo.

### A ridden-across horse's copy gone

`guest-rides-across-border` failed both full-run attempts of 2026-12-03 the same way (0 of 2 before): its cleanup's
console found no `FF001189` / `FF001199` (a reference the flow made; which one not read) to delete after the ride
across a cell border.

Agent task: read which reference the flow deletes there and whether it went with the border's cell.

Size: small. Needs: the duo.

### Seen once in the timed run of 2026-12-03

Each failed in its only run. Agent task: when one shows again, give it its own entry.

- `party-shows-levels`: "[client] the player is level 2" timed out (5 s).
- `host-quickloads-party`: a created potion `64B33` with flag `0x100` on the host only, after the load.
- `race-menu-tab-after-race-change`: container `C2CE8` with items on one game only afterwards.
- `copy-unloads-with-stored-package`: "[client] 105A25, let go with its cell unloaded, is saved and collected" timed
  out (10 s).
- `dialogue-picker-gets-speech-experience`: the persuade's `QueryStat` not answered for the guest (10 s).
- `guest-player-in-switched-combat`: the guest's `1A695` did not follow the host's (deleted on the host).
- `client-beast-form-stays-client`: "[client] human again" timed out (30 s).
- `dialogue-guest-placed-barter-reopens`: "the merchant offers its barter line" timed out (30 s); the host left in
  combat.
- `guest-theft-bounty-message`: the bounty 1 in both games, at least 2 expected.
- `journey-town-visit`: "the shared purse decreases on barter" timed out (10 s).
- `copy-strafes-with-host`, failed 1 of 5: one copy frame off its owner's speed by a third.
- `guest-murder-party-alarm`, failed 3 of 5: the host's lock order inversion again (above, 2026-12-02), Orgnar not seeing the
  host for the control, and the Prisoner lying or kneeling on the host (its owner) while its copy on the guest stands.
- `dialogue-lucan-claw-under-stress`, failed 1 of 5: Lucan's line said twice on the host, not on the guest's copy.
- `guest-ivarstead-jail-mouse`, failed 1 of 5: "[client] shows server actor D" timed out (15 s).

## Test tools

### The gate fails on GameTests now and then

`scripts/check.sh` fails on a GameTests case now and then and passes on the next run with nothing changed (since
2026-11-11; the gate keeps each shard's log and prints the failed case, `build/check/`). The case seen most is "A host
NPC gets up from a knockdown: its copy's ragdoll follows its owner's until both stand" (`physics_flows.cpp`: the copy's
head 15.7 to 42.4 units from its owner's, limit 15; about 3 in 100 under load, 13 of 440 on dev `c5265779`; not the
blend, measured with `RagdollStart`'s blend on and off).

2026-11-27, measured (dev `bba3a3b2`, the gate's eight shards, 28 cores): 0 of 4 runs failed on an idle machine; 6 of 6
with 26 busy loops beside them, on ten cases of 645: six in `physics_flows.cpp` (the ragdoll cases at 514, 653 and
997, the bucket cases at 2095 and 2200), `copy_playback_flows.cpp` 178 and 484, `animation_replay_flows.cpp` 605,
`friendly_fire_flows.cpp` 422, `travel_flows.cpp` 533. Two kinds: a `Party::Until` that gives up after 2 s of wall
time, and a check of a result that real sleeps were meant to line up within milliseconds. The cause is the harness,
not the cases: an in-process game runs in wall time (the host's network tick, `SynchronizedClock`, enet's own timers,
`Seams.cpp`'s frame delta), so a busy machine changes what a test sees. Counting frames instead of seconds would not
help: the loop spins frames while it waits for real time.

Agent task: time the tests step. The seams that exist: `World::Step(delta, frameMs)`, `FakeEngine::FrameMs`,
`HostNetwork`'s in-process routes. What is missing: the session tick and `SynchronizedClock` from a clock the test
advances, an in-memory line in place of enet between the test's games, the 29 `now()` calls in `Code/sync` through
that clock, and the tests' own `while (now() < until)` loops as "run this many ms". A design first, proven on
`physics_flows.cpp`.

Size: medium to large. Needs: nothing but the fast suite.

### The end comparison's ambient differences

Scenarios that pass every step and then fail the runner's end comparison on world objects a player cannot tell apart
between the games, a different set each run. Each kind is either game-local (leave it out of the comparison, as piece
F did for containers' `0x8000000` and loose items' places) or a real desync (give it an entry).

Agent task: for each kind below, two world checks a few seconds apart on one game say whether it moves on its own;
leave the game-local ones out of the comparison and file the rest.

Size: medium. Needs: the duo.

- About 55 fish references (ACTI `10C3BA`) posed differently in Riverwood (`copy-leaves-furniture-steady`,
  `faendal-letter`), 59 references in Whiterun (`copy-holds-spell-after-trip`), 2026-11-05 to 2026-11-07.
- Trees' branch bones (TREE `5D2D7`, `5D2D9`: `BranchBoneCluster02`, `BranchBoneLow02`) turned differently,
  `golden-claw-guest` (now `golden-claw-party-tag`) and `golden-claw-party-tag` (2026-11-27, 1-6 references a run): likely the wind pose.
- Riverwood mill's log (71DFC, FURN `71C47`, collision `MillLogLeft`) 13 units apart (`instant_clip_load_replaced`,
  2026-11-28): the mill's loop, likely each game's own phase.
- Furniture `1B752` (FURN `74A4E`) graph variable `IsReady` 1 on the host, 0 on the guest (`courier-force-greet-continues`,
  2026-11-27).
- Weapon racks (ACTI `8AF59` `WeaponRackMidACTIVATOR`) with `0x8000000` on one game (`copy-keep-spell-after-party-travel`,
  2026-11-22: an activator has no container).
- Resting objects a few units apart: the Riverwood forge's sword (35514, `IronLongSword01`, 5 units:
  `rejoined-guest-sees-rider`, `two-players-race-for-horse`, 2026-11-26/27), a ladle and the sharpening wheel (the
  Ivarstead crime scenarios), a coin and a wine bottle (`guest-theft-at-bar-bounty`), a door among 45-52 references
  (`copies_follow_owners_graphs_in_town`, 2026-11-09).
- The same scenarios' guest `take` from Arvel's body missed twice in four runs ("the crosshair is on nothing, not
  arvel: 130/191 units off"): the body still moving after the console kill. `take` should wait for the body to rest
  (`wait_rest`) before it aims.

### Scenario checks that misjudge

Scenarios whose own step or check is wrong, so a run fails (or would pass) for the harness's reasons. Each was a bug
entry before the triage of 2026-11-28.

Agent task: fix each scenario's step or check as its bullet says, and run it to see what it then shows.

Size: small each. Needs: the duo.

- **The end comparison compares a copy's last action**, which only the comparison and the owner's resurrect stamp
  read (`HookResurrect`); the graph is the stream's. After a travel the host's new copy of a guest's player held the
  action before its owner's last (`JumpFall` against `swimStop`, `JumpLand` against `JumpLandEnd`; once `state1`'s
  swimming bit), 2 of 9 runs of `party-travel-mounted-guest` (2026-11-11) and once in `party-buys-house-host`
  (2026-11-22). Leave the field out, or trace which message the host drops (`party-travel-mounted-guest`).

### S4 has no Skyrim check

S4 (the playtest's creeping inn clutter at 144 fps) is checked only by `UnitTests` `[havok-step]`. Its duo flow,
`clutter-rests-at-any-frame-rate`, was dropped on 2026-12-02: it passed with the fix it guards left out. A player sees
nothing of this; the gap is the missing Skyrim check.

Agent task: reproduce S4 on the duo first (the frame rate it needs: the playtest's 144 fps, a step shorter than the
fixed 1/60), then write a flow that measures what crept, and check it fails with `SKYRIMCOOP_DISABLE_HOOKS=HavokStepFix`.

Size: small. Needs: the duo.

- 2026-12-02: its failures (2 of 5 shuffled) were Orgnar's: the bar's seven woke through his body 13486 at either step
  (physics.md, "Woken still"); with the inn's NPCs frozen it passed 5 of 5 shuffled. But with `HavokStepFix` left out
  it passes too, frozen (0 awake at 0.04) or not (15 against 15 awake, nothing moved over 1 unit in either window).
  With the hook in, `setini fMaxTime` is overwritten each frame (`HookUpdatePhysicsTimes`), so its two windows run
  the same step. Dropped.
