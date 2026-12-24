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
- [A strafing copy steps twice its owner's after a loss](#a-strafing-copy-steps-twice-its-owners-after-a-loss): small, no duo
- [A copy of an NPC frozen at spawn bobs](#a-copy-of-an-npc-frozen-at-spawn-bobs): small
- [A copy without its weapon](#a-copy-without-its-weapon): medium
- [A rabbit's copy with its weapon drawn](#a-rabbits-copy-with-its-weapon-drawn): small
- [A rider's copy is unseated between tries of a get-on](#a-riders-copy-is-unseated-between-tries-of-a-get-on): small
- [An arrow sticks in a player's copy's inventory](#an-arrow-sticks-in-a-players-copys-inventory): small
- [A copy on a steep bank steps without end](#a-copy-on-a-steep-bank-steps-without-end): small

**Ragdolls and death poses**

- [An ash pile's copy keeps an unseen body](#an-ash-piles-copy-keeps-an-unseen-body): small
- [A ragdolled copy holds its pose between updates](#a-ragdolled-copy-holds-its-pose-between-updates): small
- [A script's reference added to a body is not on the guest's copy](#a-scripts-reference-added-to-a-body-is-not-on-the-guests-copy): small
- [Revive leaves the body wrong](#revive-leaves-the-body-wrong): medium
- [The host's own body invisible in third person](#the-hosts-own-body-invisible-in-third-person): small
- [A dead NPC's copy apart after a host load](#a-dead-npcs-copy-apart-after-a-host-load): small

**Physics**

- [Another player can shove an item someone carries](#another-player-can-shove-an-item-someone-carries): small
- [Physics against vanilla](#physics-against-vanilla): medium
- [A guest's hand opens on an object held against an NPC](#a-guests-hand-opens-on-an-object-held-against-an-npc): small
- [The host's hand opens carrying a wheel off a pile](#the-hosts-hand-opens-carrying-a-wheel-off-a-pile): small
- [The console's delete of a placed item stays in one game](#the-consoles-delete-of-a-placed-item-stays-in-one-game): small, no duo
- [A settled body asleep off its rest loses a poll to moved](#a-settled-body-asleep-off-its-rest-loses-a-poll-to-moved): small, no duo
- [A warehouse pot lay asleep 6 units apart](#a-warehouse-pot-lay-asleep-6-units-apart): small
- [The host claims a body that only jitters on its rest](#the-host-claims-a-body-that-only-jitters-on-its-rest): small
- [A guest's hand opens on a copy the host claimed](#a-guests-hand-opens-on-a-copy-the-host-claimed): small
- [A guest's grab or press leaves a soul gem's trap armed](#a-guests-grab-or-press-leaves-a-soul-gems-trap-armed): small
- [An item the host's script disables stays on the guest](#an-item-the-hosts-script-disables-stays-on-the-guest): small

**Party scripts**

- [The werewolf's turn back](#the-werewolfs-turn-back): medium

**Party travel**

- [A passenger jumps 57 units as it takes the reins](#a-passenger-jumps-57-units-as-it-takes-the-reins): small
- [A guest crashes loading the baseline after a failed ride](#a-guest-crashes-loading-the-baseline-after-a-failed-ride): small
- [A guest that came back stays travelling for the host](#a-guest-that-came-back-stays-travelling-for-the-host): small
- [An arriving guest pushes the horse the host sits on](#an-arriving-guest-pushes-the-horse-the-host-sits-on): small

**Plugin compatibility**

- [Quest start and stop events](#quest-start-and-stop-events): medium

**Crime and aggro**

- [A guard's arrest greeting sometimes never comes](#a-guards-arrest-greeting-sometimes-never-comes): small
- [A guest's take leaves the host's item reference enabled](#a-guests-take-leaves-the-hosts-item-reference-enabled) (and the Ivarstead arrests): medium

**Combat**

- [A guest's game stalls on its first swing](#a-guests-game-stalls-on-its-first-swing): small
- [A kneeling NPC's copy is not bleeding out](#a-kneeling-npcs-copy-is-not-bleeding-out): small
- [A trap's hit on a horse handed back](#a-traps-hit-on-a-horse-handed-back): small
- [The mace touched a guest and did not hurt them](#the-mace-touched-a-guest-and-did-not-hurt-them): small
- [A guest's own script explosion stays on its game](#a-guests-own-script-explosion-stays-on-its-game): small
- [A dragon a guest kills in the air is the host's kill](#a-dragon-a-guest-kills-in-the-air-is-the-hosts-kill): small

**Found by the playthrough flow**

- [The host's copy after a door](#the-hosts-copy-after-a-door): small

**Found by the full runs of 2026-11-11 and 2026-11-12**

- [A guest's store of an item held in a list](#a-guests-store-of-an-item-held-in-a-list): small
- [Cover plates after the host leaves](#cover-plates-after-the-host-leaves): small
- [Failures only deep in a long run](#failures-only-deep-in-a-long-run): medium

**Seen in the final review's duo runs (2026-11-12)**

- [No kill move on a giant, sabre cat or bear](#no-kill-move-on-a-giant-sabre-cat-or-bear): small
- [A kill move held past its blow](#a-kill-move-held-past-its-blow): small
- [Sync points asked for over and over](#sync-points-asked-for-over-and-over): medium

**Found by the full run of 2026-11-16**

- [A guest that never arrives after a fast travel](#a-guest-that-never-arrives-after-a-fast-travel): small

**Found by the full run of 2026-11-22**

- [A copy at Sheathed while its owner draws](#a-copy-at-sheathed-while-its-owner-draws): small
- [A dragged corpse's copy apart from its owner](#a-dragged-corpses-copy-apart-from-its-owner): small
- [Seen once in the run of 2026-11-22](#seen-once-in-the-run-of-2026-11-22): small

**Found by the full run of 2026-11-28**

- [The guest's Load list never opens](#the-guests-load-list-never-opens): small
- [A new guest's race list misses a press](#a-new-guests-race-list-misses-a-press): small
- [Seen once in the run of 2026-11-28](#seen-once-in-the-run-of-2026-11-28): small

**Found by the audit of 2026-12-01**

- [A guest read freed memory in the head update](#a-guest-read-freed-memory-in-the-head-update): small
- [Seen in the audit of 2026-12-01](#seen-in-the-audit-of-2026-12-01): small
- [Seen in the gate's shuffled run of 2026-12-01](#seen-in-the-gates-shuffled-run-of-2026-12-01): small

**Found fixing the full run's flows (2026-12-02)**

- [A guest's drag of the dead host](#a-guests-drag-of-the-dead-host): small
- [The host's copy of a guest off the floor after a knockdown](#the-hosts-copy-of-a-guest-off-the-floor-after-a-knockdown): small

**Found by the timed run of 2026-12-03**

- [A leave's last record over Steam or an instant rejoin](#a-leaves-last-record-over-steam-or-an-instant-rejoin): medium
- [A guest's console line on its own player](#a-guests-console-line-on-its-own-player): medium
- [The host crashes disabling a staged wolf](#the-host-crashes-disabling-a-staged-wolf): medium
- [A load's stack misses a late or moved guest](#a-loads-stack-misses-a-late-or-moved-guest): small
- [Seen once in the timed run of 2026-12-03](#seen-once-in-the-timed-run-of-2026-12-03): small

**Test tools**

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


### A rider's copy is unseated between tries of a get-on

2026-12-09 ([mounts.md](re/systems/mounts.md), "A horse taken back mid-pair"): the engine retries a refused get-on
(37905 again), and between tries the rider reads sit state 4; its copy replays that and is taken off its horse. Today
each retry is told again (`MountRequest` -> `NotifyMount`) and the other games seat the copy again, which patches it:
a copy unseated after the last retry's notice stays off. The known cause of refusals (the horse left in its last
rider's exit pair) is fixed, so retries are rare.

Agent task: read what unseats a copy at sit state 4 (`FinishDismount` 38696 from the copy's replayed exit), and keep a
copy seated while its owner's ride is live (ended only by `NotifyDismount`); then `MountRequest` can go. GameTests
`[mounts][holds]` "A get-on the engine retries" is the flow to change.

Size: small. Needs: IDA, the duo (`party-buys-horse-host` failed without the re-tell).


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
  - Chicken (`guest-joins-elsewhere`): the copy's slot 0 on a player. Passed once, failed once on a facing.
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

### A strafing copy steps twice its owner's after a loss

A player's copy, its owner turning every third of a second over a lossy line (30 ms, 10 ms jitter, 15 % loss): some loss
patterns give one frame over twice its owner's step. A player would see a small hitch at a turn.

Agent task: Read which snapshot is lost in seed 33 and why `CopyCorrection`'s blend steps 10.5 units there, then fix it.

Size: small. Needs: nothing (GameTests).

- **Measured** (2026-12-08, `Over a lossy line a strafing player's copy never jumps back`, seeds 1 to 40, owner's step
  5 units): base `ea2e227ad` seeds 30 (11.05) and 32 (10.21) over 10; with PR "actor leftovers" (two fewer actor-state
  messages, which shifts the line's draws) seeds 33 (10.52), 11 (10.43) and 37 (10.21). The test was on seed 11 and now
  uses 34 (9.90 on both).
  - Test: that scenario with `.Seed = 33`.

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

### A rabbit's copy with its weapon drawn

Agent task: find what draws a Riverwood rabbit's copy (weapon state 3) while its owner reads 1, and how the copy
should take its owner's.

Size: small. Needs: the duo (`copies_keep_place_on_arrival`), then GameTests.

- **Rabbits `105A35` and `6E297`: `weapon_drawn` false and `weapon_state` 1 on the host, true and 3 on the copy**
  (2026-12-06, agent/copy-combat-ai): every run of `copies_keep_place_on_arrival` (4 of 4) and 3 of 5 runs of
  `follower-travels-with-anchor`, at the end comparison after the party's arrival in Riverwood. Also on dev's own build
  (dec1a0d2d, 1 of 1), so not this branch's combat or sit changes.

### A copy on a steep bank steps without end

A copy whose owner stands on a steep bank keeps stepping. At 60 frames a second a player sees next to nothing: it stands
0.8 to 1 unit downhill of its owner. In a slow game (50 ms a frame) it stands 4 to 7 units off.

Agent task: teach the fake's capsules to slide on a slope while they step, then bring such a copy to rest.

Size: small. Needs: GameTests, then the duo.

- No harm seen: an iron ingot beside the copy was asked to wake up to 332 times in 3 s and never woke.
- **Evidence (2026-12-23, Riverwood's bank at 17891, -46448, 36 degrees, two probes):** in 3 of 4 cases the copy stepped
  in all 15 readings (controller flag 8). The fourth, a guest in first person, stood 0.004 off and did not step.

  | Owner | Frame | Aside | Frame | Aside |
  | --- | --- | --- | --- | --- |
  | Host, first person | 50 ms | 7.18 | 18 ms | 0.96 |
  | Host, third person | 50 ms | 7.44 | 16 ms | 0.81 |
  | Guest, third person | 50 ms | 4.29 | 30 ms | 1.28 |

  The frame times are worked out from the gravity part of the step. The copy was at most 8.9 units lower than its owner.
- **Cause, as far as read:** `ApplyVelocity` (79201) gives the capsule a friction of 0 while flag 8 is set, and
  `CharacterStep` (78275) sets the flag for any step. So each frame's gravity pushes a stepping copy down the slope. The
  engine gave it 0.19 to 0.22 of the speed it asked for. It stands where the two are level, and that gap grows with the
  square of the frame time (within 16 % in each case). A copy rests only under 0.5 units aside (`CopyTranslation`). The
  solver that takes the share is not read: the balance is worked out from the readings.
- **Where to start (not built):** when the owner stands and the copy's capsule gets no nearer, place it on the owner's
  spot once and step no more. With its friction back it should stay there, as the fourth case did. A step without height
  cures nothing here: the gap is aside.
- Test: none yet. The fake's capsules do not slide. A `GameTests` flow belongs beside "A guard takes each short walking
  step".

## Ragdolls and death poses

### A script's reference added to a body is not on the guest's copy

Papyrus `AddItem` of a reference into dead Arvel (2026-11-23, 1 of 1): the host's body held it, and the guest's Take
All found nothing. Not traced: whether the guest's copy lacked the item, or the take missed it. A chest works
(`alias-key-taken-guest`).

Agent task: read the guest's copy's items after the call, then what raises an NPC's items part for it.

Size: small. Needs: duo, then GameTests.

### An ash pile's copy keeps an unseen body

Agent task: when an NPC turns to ash, have its body go on every game as it goes on the owner's.

- **A raised NPC that turned to ash still has its body on the guest** (2026-12-23). `reanimated-npc-stands-on-copies`
  left alone for 12 s after the last kill (20261223-190101): the host's draugr has lost its 3D (critical stage 4,
  `docs/re/systems/death-disintegrate.md`), the guest's copy still has its own at alpha 0, in the pile. Nobody sees it.
  Not checked: whether it can be pressed or bumped into. Start: which of the ash script's steps runs on a copy
  (`SetAlpha` and `AttachAshPile` do, `SetCriticalStage` does not seem to), and whether the owner's stage is sent.

### A ragdolled copy holds its pose between updates

On frames with no owner update, the copy skipped 63587. Havok moved the bodies while the skeleton held its pose.
The original knockdown traces recorded 1,342 held frames (4%). Listing the graph for the physics passes reduced
that to 0 of 3,507 frames in the old implementation. See [the measurements](re/systems/physics.md#a-graphs-ragdoll-passes-17104-2026-12-07).

The rewritten playback now registers the graph without advancing the animation on those frames.
The `[ragdoll-passes]` GameTest covers the decision. Repeat the knockdown traces on the current plugin to confirm
the skeleton follows the bodies through the get-up.

Size: small. Needs: duo (knockdown scenarios).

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

### The host's own body invisible in third person

The user's playtest of 2026-12-02 (the 4-plugin pack, Bleak Falls Barrow, while travelling or after a `coc`): the host's
own body was gone in third person, and switching the view back and forth never brought it back. The report and logs
show nothing about the body. Not reproduced on the duo (2026-12-03 and 04, USSEP and Alternate Start): 21 `coc`s,
a party follow, door travel with the view key pressed at 0.3 to 2 s, 29 respawns and a save load. Entering third person
clears the root's `kHidden`, so with both roots present it is not that bit
([player-camera-roots.md](re/systems/player-camera-roots.md)). `/bug` reads only that bit and whether the model is
culled (`body_hidden`, `drawn`).

Agent task: add the other causes on that page to the report's snapshot (root missing, not in the scene, offset, bound,
fade, shapes shown), then read the next report taken while the body is gone.

Size: small. Needs: a report, or the duo with the pack.

### A dead NPC's copy apart after a host load

Measured 2026-11-29 (`guest-rocks-after-host-load`, WarehouseTraps, the party loading a checkpoint made a few seconds
before): its end comparison found the dead Skeever (`8B4EE`, dead in the cell before the scene) apart, the guest's copy
at (1471, -1500) facing 87 degrees against the host's corpse at (1475, -1283) facing 321, 216 units. The rocks the
scenario checks agreed. Not compared without the load; `progress.md` lists a dead body's pose at a cell load as not built.

Agent task: read where a dead NPC's copy is put when the guest rejoins after a host load (its spawn's pose against the
owner's ragdoll rest record), with a GameTests flow (a dead NPC, a host load, the copy lies as the host's corpse).

Size: small. Needs: no duo first.

## Physics

### Another player can shove an item someone carries

[Physics](requirements/features/physics.md) (the carry rule above R1: "while a player carries or drags it, nobody
else can grab it or push it") and [own game first](requirements/general/own-game-first.md) R4. The rewrite shows an
item another game carries dynamic, in the played group (`BodyGroups::kPlayed`), steered to the carrier's pose every
frame (`native-physics-throw` 20261220-064459: motion 3, group 0xFFEC). A second grab is refused at the host
(`HostInventory` `RefuseGrab`), but a played body meets characters (`BodyGroups::Decide`), so the other player walking
into it can shove it until the next steer brings it back. The old code keyframed it (`dc4d621a2` `BodyService`), and a
character's push skips a keyframed body (physics E3). No scenario covers the shove. Found 2026-12-20.

Size: small. Needs: GameTests (a played body against a character), then the duo once.

### Physics against vanilla

What the vanilla baseline still fails on (2026-11-15, `docs/design/physics-sync.md`, "One simulator per pile"). Still
valid 2026-11-18: rerun on `agent/bugs-physics` (dev `2423b5de` plus a chest lid fix that touches no physics), 4 of the 8
pass; every failure is a shape below.

Agent task: rerun the eight `*-like-vanilla` scenarios, then trace whichever item below still shows.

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
- **2026-12-20, `137c14033`, run `20261220-134609-guest-push-mixed-like-vanilla`** (all seven moves, each walker, 3
  rounds): 9 of 14 rows outside the ranges, most by amounts nobody sees (a jump of 5.1 for 4.8, 9 turns for 8). The
  judgement changed that day (`collision_metrics.py`): how fast and how long take a quarter of the bound, a jump
  counts from 15 units, turns from the most any vanilla trial shows. Judged again with it, 12 of the 14 rows are as
  vanilla. What is left is the copy's playback, not the walker's own game:
  - **A copy of a kicked object is slower at its start.** The cheese wheel's highest speed over five frames was
    402 to 414 on the walker's game (vanilla's rounds: 379 to 444) and 269 to 290 on the other game when the guest
    kicked it, 273 to 338 when the host did; the copy also moves about a second longer. Both games rest it at one
    place. The copy follows samples sent at most every 45 ms and eases onto each (`SendBody`, `SteerGroup`,
    `sync/physics/rules/Playback.cpp`), which flattens the kick's first frame (1240 units/s on the walker's game).
    Not traced further. The guest's row fails by 2 % (277.5 for 284.0).
    2026-12-23, 34 `push_mixed` rounds, speed over the same 1/6 s on both games: the copy is slower in 31 of them, 14 %
    in the median and 28 % at worst (262 for 365, `20261222-133413`). The check allows 25 % in the middle round. The
    other six lanes show no such lag.
  - **The first frames of a grab reach the other game as one step.** Round 2 of the guest's drop onto a pile
    (`build/coop-test/traces/20261220-135131-collision-drop_on_pile`): the guest's grab lifted the bucket 5.2, 9.7
    and 8.5 units in its first three frames; the host's copy stood still for 85 ms and then moved 23.5 units in one
    frame, to where the guest's third frame had it, and followed frame for frame after that. Round 1 showed every
    frame 52 ms behind (no jump), round 3 the first two as one (5.6). The lift is 30 units in 70 ms on the guest's
    game, so on the host it is a quicker lift, not an object out of place. Not read: why the first samples of a
    hold are played together (the hold's request and its first samples are separate messages).
  - The guest's pile after its own drop moved for 7.1 and 7.5 s (vanilla's rounds up to 5.2, the limit 6.5): the
    2026-11-22 item above, still there.
- **Timing a bucket's last correction** (2026-12-20, `225502`). In the host's second drop
  (`230230`) the guest's bucket moved for 4.759 s, then shifted 0.112 units at 5.676 s.
  In `230245` the last two steps were 0.103 and 0.093 units after a gap of 1.56 s.
  All travel after either pause, including steps below 0.05, totalled less than 0.33
  units. The old timer included both gaps. The pile check already uses half-unit bins.
  Stop timing at a pause of 0.3 s or more only if the remaining path fits within half
  a unit. Across 1,410 recorded paths from `134609` and `225502`, this resolves the
  two bucket timing findings. All 11 other findings remain, including the 23.5-unit
  jump. The stored solo ranges are unchanged.
- **Contact motion counted as shaking** (2026-12-21, `000658`). Item 7 of the guest's
  bucket carry reversed 34 times. The shorter leg of each reversal measured 0.107 units
  at the median and at most 0.355. None met the ragdoll check's half-unit threshold.
  Across 1,992 paths (the first 24 traces of this run and two earlier sets of 42),
  this was the only change in the shaking verdict. Keep the raw count, judge visible
  turns against the solo upper bound and catch short bursts of more than six visible
  turns within any second. A missing half of the new measurements is inconclusive.

### A guest's hand opens on an object held against an NPC

A guest carries a bucket at chest height and swings or rests it against Lydia (a restrained follower's copy). Its
hand opens by itself and the bucket falls: 1.2 s into the swing (`20261220-044108`, `guest-holds-into-npc`: "[guest]
keeps the bucket through the swing: failed frame 67 (1.18 s): holding broke"), 2.5 s into it (`20261220-114915`),
and 5.7 s and 7.4 s after the swing ended with the bucket resting against her (`20261220-114254`, both rounds). In
one swing of 2.7 s it stayed (`20261220-112518`). The host's own player kept its bucket against the owner for the
16 s measured (`20261220-114915`).

The let-go is Skyrim's own, in `PlayerCharacter::UpdateGrab` (40556) at `0x140754090`, read from the activation
stack (`SkyrimSE+0x754213 < +0x754095`): not the mod's release (40553), not the 96 unit stretch and not the
contact-mass rule. That site has four conditions (`docs/re/systems/physics.md`, "The first let-go"): the held
reference is gone, the grab spring is null, the spring's body or its wrapper is gone, or the player's controller
stands on the held body alone. Which one fires is not measured.

Every let-go now logs those four values: "Grab let go from <address>: held, springs, entity, wrapper, support" in the
plugin's log (`NativeProbes.cpp`). A line from `+0x754095` answers it; none has come yet (178 lines read 2026-12-22).

Agent task: read that line from the next run where the hand opens. Then the fake learns it and `GameTests` gets the
case (`body_hand_flows.cpp`, "A controller on a copy stops a plate in the local hand"), and the probe goes with its
types (`Trace::DestroySprings`, `PlayerCharacter::GrabSprings`).

Size: small. Needs: the duo (`guest-holds-into-npc`), then GameTests.

### The host claims a body that only jitters on its rest

`guest-push-mixed-like-vanilla` at 5da4ac3ab (16:18), host `carry_into_pile`, trace
`20261221-161239-collision-carry_into_pile`, object 3 (`64B3F`): on the host it stayed on its rest but woke and slept
about every 0.35 s (0.2 to 1.7 units/s, spin up to about 0.14 rad/s). Its rest had been dropped, so `PlanBody` read
`moved` with `InMotion` (2 units/s or 0.1 rad/s) and the host claimed a new flight every 1 to 2 s (36 actions). On the
guest each flight let the copy roll about 3 units, and each rest placed it back: a visible flip for 45 s, and the
round never rested. Milder in 20261221-045632 and 072048. Open: what wakes it each time, and whether a body woken on
its own rest must move off it (1 unit, 0.05 rad) before the host claims it (suite-two's task).

### A guest's hand opens on a copy the host claimed

`guest-push-mixed-like-vanilla` at 5da4ac3ab (16:05), guest `carry_into_pile`, trace
`20261221-155838-collision-carry_into_pile`: the guest's hand let go of the bucket at 2.771 s inside the pile. The
host's pile had woken at 1.759 s and the host claimed the kettle over a 0.2-unit settle (`Wake`, action 11343 at
1.828 s), so the guest's kettle copy held the host's pose against the guest's bucket until the guest's claim came
back at 2.874 s. Inferred: the touching-mass let-go (physics.md, "The hold each frame"); not measured. First seen in
the whole history. Likely the same cause as the entry above.

### The host's hand opens carrying a wheel off a pile

The host's player grabs the top wheel of a six-wheel pile and carries it forward across the pile
(`pile_carry_release`, host walks). The hand opened by itself 0.64 s in, about 60 ms after the player stopped
(`20261221-010746`, trace `20261221-011813-collision-pile_carry_release`: "carries FF00083C (back 0.4 s): failed
after 1 frames: holding broke: holds nothing"). This was one break in the 8 host carries on disk since 2026-12-20,
and in none of 20 solo rounds (one game with the plugin and no session).

The held wheel lagged the hand more than in any other carry. The estimated stretch (wheel against the player plus its
offset at the grab) was 64.7 units at 529 ms, against 36 to 49 in the seven carries that held. After the player
stopped, the wheel kept going at about 290 units/s; in the held rounds the spring brought it back. Not ours, as far
as read: the host's own pile rests landed 49 to 84 ms into the carry, but every Sleep was refused (all six wheels
stayed one awake island) and each PlaceAsleep moved its wheel at most 0.01 units. Skyrim's
`PlayerCharacter::UpdateGrab` (40556) lets go in three places (`docs/re/systems/physics.md`, "The hold each
frame"): the first let-go's four conditions, a stretch over 96 units, or a stretch over `fZKeyMaxContactDistance`
(10) while touching more than `fZKeyMaxContactMassRatio` (4) times the held mass. The estimated 64.7 is under 96, and
equal wheels give a ratio of 1, so which site fired is not measured. Open question: is the larger lag ours? Carried
paths run shorter in session than solo too (about 220 against 268 to 285, `carry_into_pile`); if so, the two may
share one cause.

Agent task: with the tracing from "A guest's hand opens on an object held against an NPC" (the spring's body and the
controller's support body), plus the stretch (`v48`) and the touching mass ratio (`v64`) at `0x140753b89`, carry a
wheel off the pile on the host until the hand opens, and read which site's return address fires (`activate_watch`).

Size: small. Needs: the duo (`guest-push-mixed-like-vanilla`'s `pile_carry_release` rounds); waits for the lag
question above.

### The console's delete of a placed item stays in one game

The host types `player.placeatme 747FB 1`, both games show the bucket; then `<ref>.disable` and
`<ref>.markfordelete` in the host's console remove the host's and leave the guest's lying (`20261220-112518`:
"created MISC 747FB at (-449, 2256, 6994) (FF000DBD on client): present client only", every round, also for a bucket
nobody grabbed). A guest could then try to take an item the host no longer has.

Read, not traced live: a console-placed item is an inventory drop (`HostInventory::Spawn`), whose record leaves only
through a pickup (`Consume`); the shared console edits accept file forms only (`rules/Console.cpp`, `ValidEdit`), so
the line runs in the typing game alone. A developer tool ([tools](requirements/features/tools.md) R6), so the
simplest behaviour that works is enough. The scenarios' clean-ups delete on each game for that reason.

Agent task: a `GameTests` flow beside "The host's console gives a new loose stack one shared identity"
(`world_object_flows.cpp`) that disables the host's stack and expects the guest's twin gone, then let `Disable` on a
created drop consume the host's record so that every game removes its twin.

Size: small. Needs: GameTests only.

### A settled body asleep off its rest loses a poll to moved

In `Code/sync/physics/rules/Watch.cpp:139`, when a settled viewer body rolled after its `kSettleMs` window ended and
then went to sleep off its rest (`drop_on_bottles`, `20261221-072551`, bottle 4 `FF000DC0`: `anchor` saved while
rolling at `f282`, rotated `0.0779 rad > 0.05 rad` by sleep at `f325`), `moved` is true on the next 1 s poll. The
`if (viewer && moved)` branch runs before `BodyTask::Repair` (line 143), calls `Present(aRepair=false)` ->
`BodyWrite::None` -> `Settled` (updating `anchor` without repairing), and delays `Repair` by another full 1 s poll.

Agent task: add a `UnitTests` case on `PlanBody` (`stage == Settled`, `!aRead.awake`, `moved == true`, off
`apTrack->latest`) expecting `BodyTask::Repair` on the first poll, and guard line 139 on `aRead.awake` (or check
`Repair` before `moved` when `!aRead.awake`).

Size: small. Needs: UnitTests and GameTests only.

### A warehouse pot lay asleep 6 units apart

After the traps of the warehouse one pot lay in another place on the guest and stayed there. Seen once, not reproduced.

Agent task: trace pot `78EF1` through the logs in `warehouse_traps_hurt_both` until it ends apart again, and read how
often the guest had put it back by then.

Size: small. Needs: the duo, then GameTests.

- **Measured** (2026-12-23, `20261223-133712-warehouse_traps_hurt_both`): `78EF1` (MSTT `3BC3E`) at (5675, -530, -121) on
  the host and (5671, -531, -125) on the guest, turned 8.6 degrees apart, asleep on both. It lay right in 4 traced rounds
  after that.
- Theory, not shown: logs still push the pot after its rest, and the guest runs out of tries: `kRestCorrections` (2)
  within the window, then `kRestRepairs` (3). After those it stays where it was left.
- Related: [a settled body asleep off its rest loses a poll to moved](#a-settled-body-asleep-off-its-rest-loses-a-poll-to-moved)
  is about the same repairs. It delays one, it does not use one up.

### A guest's grab or press leaves a soul gem's trap armed

A soul gem hangs over a magic trap. The host's player disarms the trap by grabbing or taking the gem. A guest who does
the same leaves it armed for everyone.

Measured in WarehouseTraps (2026-12-23, `20261223-162639-warehouse_traps_hurt_both`, a diagnosis run: one try each, one
gem each, script states read on the host before and 4 s after). Every gem began `inMagicTrap`, its trap `idle`:

- Arrow and Firebolt: gem and trap `disarmed` for the host's player (`E6073`, `E6075`) and the guest's (`E6079`,
  `E6078`), and the gem falls on both games.
- Grab: the host's (`E6074`) disarms, the gem leaves the hand at once. The guest's (`E607A`, trap `7E562`) does not: its
  log has "Grab let go ... held E607A", so its game did grab, but the host's gem stays `inMagicTrap`, its trap `idle`, and
  the gem hangs on both games.
- Press: the host's (`E6077`) disarms. The guest's (`E607B`, trap `7E533`) removes the gem from both games (deleted, its
  script unbound), and the host's trap stays `idle`.

Read in the scripts: `trapSoulGemController` in `inMagicTrap` goes to `disarmed` in `onGrab`, `onHit` and
`onMagicEffectApply`, and in `OnActivate` when the activator is `Game.GetPlayer()`. `disarmed` calls the trap's
`clearMySoulgem`. The guest's own gem script reads `waiting` throughout, where the first three do nothing, so only an
event on the host counts. No message for a grab or a press of a placed item raises one there that we found.

Not known:

- A sword. The guest's swing at `E6076` did nothing, but neither did the host's at `E606E`, which probably missed.
- Whether the trap still fires once a guest has taken its gem, and whose bag the gem went to in each case.

Agent task: where to start: `HostInventory::OnGrab` and the host's side of a guest's pickup (`HostPickup.cpp`), which
order the grip and the take without the reference's grab and activate events; and how `Game.GetPlayer()` is answered for
a guest's activation ([who the player is](requirements/party/who-the-player-is.md)). First try the sword again with a
swing that hits. Then a `GameTests` flow: a guest's grab and press of a placed item reach the host's script once each,
with the guest as the one who acted.

Size: small. Needs: GameTests, then the duo.

### An item the host's script disables stays on the guest

The host's player takes a soul gem out of its trap. It is gone on the host and still hangs or lies there for the guest.

Measured in the same run (`20261223-162639`), both gems the host's player took: `E6077` (one press) and `E6074` (grabbed,
which dropped it, then a press). At the end they were disabled without a 3D on the host (flags `0x400809`), and enabled
with one on the guest (`0x400009`), 2 of 2. The comparison names both.

The console's `disable` on the host does the same (`20261223-163526`): QASmoke's ladle `32B00` was disabled on the host
(`0x809`) and still lay on the guest's table (`0x9`) at the end.

Read, not traced: the gem's `OnActivate` calls `disable()` on itself and gives the player the item with `addItem`, so
Skyrim's own pickup does not run and nothing is deleted. Placed items are not world rows (`WorldRefs::Physical` leaves
item bases out), so their disabled flag is not sent. `HostInventory::Deleted` follows only a deleted placement
(`Native::DeletedPlacement`).

Agent task: where to start: `Changed` in `Code/plugin/Play/ObjectInput.cpp`, where the host already sees
`CHANGE_FORM_FLAGS` on a placed item. A disable, unlike a deletion, can be undone (the gem's `onReset` enables it), so it
must not consume the record for good: decide first how an enable brings the item back on every game. Then a `GameTests`
flow beside "A placed item the host's game deletes leaves every game" (`pickup_flows.cpp`), with the enable. The fix must
also cover the lost-item check (`lost_items` in `scripts/coop_harness/comparisons.py`): the gem gives itself to the
player by script, so no `NotifyTaken` names it, and once it is gone from both games the check calls it lost.

Related: [the console's delete of a placed item stays in one game](#the-consoles-delete-of-a-placed-item-stays-in-one-game).

Size: small. Needs: GameTests, then the duo.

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
  `EvaluatePackage` 37401) with a body trace (`film_riders`, native_mounts.py); read what 40725 / the mount package do to a seated rider.
- 2026-11-22, dev `aa723513`: 1 of 3 runs, "the host gets off: [client 14] jumped 50 units in 16 ms at 0.77 s"; the
  other two passed whole (their end comparisons too).
- 2026-11-28 (`agent/idle-clips-crash`, heap history and quarantine on): 1 of 1, at another step, "the guest gets
  on: [host FF000834] jumped 67 units in 31 ms at 1.67 s" (the host's game, its horse).
- 2026-12-07 (`agent/mount-flakes`): the same at get-on, "[host FF000E2D] jumped 67 units in 34 ms at 1.61 s", 1 of 4;
  once (1 of 4) its end comparison on another horse in the plains (`FF000F38`, not the shared one), 59 units apart.
- 2026-12-09 (`agent/keep-corpse-killmoves`): at get-on again, "[host FF000889] jumped 55 units in 32 ms at 1.93 s"
  and 59, 61 and 64 units in other runs, about 1 run in 5.

### A guest crashes loading the baseline after a failed ride

`party-shares-a-horse`, 3 of 3 times its get-on failed (2026-12-09, above): the guest's game crashed as the party
loaded the host's save to restore the baseline. Access violation at 42774+0x31 (`jmp [r9+0x80]`, r9 `0xDBDB...`: the
heap quarantine, a use after free) with an `AnimationStreamLoadGame`, the `BGSSaveLoadManager` and the guest's
`PlayerCharacter` on the stack, called through our plugin. The rest of that run's scenarios did not run. 42774 is
not read.

Agent task: read 42774 and its caller in IDA (an animation graph's load from a save), then what of the guest's
player, still seated or half on, the load reads freed.

Size: small. Needs: IDA, the duo (`party-shares-a-horse`, until its get-on fails), heap history.

### An arriving guest pushes the horse the host sits on

A guest arrives on the host's spot. The two players pass through one another until they part (`DecideOverlaps`), but the
host's horse does not, so the guest walks out of it and pushes it: 27 units on both games in `native-mounted-join`
(2026-12-22), 10 to 16 in earlier runs. [Arriving later](requirements/general/arriving-later.md) R4 says nobody is pushed.

Agent task: give an arriving player the pass a rider has after getting off (`PlayerOverlaps::landings`), for the horse of
a player on the same spot. Then `rides.beside` can ask for the exact distance again.

Size: small. Needs: GameTests, then the duo (`native-mounted-join`).

### A guest that came back stays travelling for the host

A guest quits to its main menu and joins again, twice within a minute. After the second join both games show it
standing on the host's place, yet for the 10 s read the host still counted it as travelling, so its conversations and
scripts left that player out (`20261220-122157`, `dialogue-guest-leaves-mid-line`: "judged_line for FF000855: the
selected character is unavailable: travelling"). Seen once. In that join the guest's game hitched: its cell's graph
states loaded twice 1.09 s apart, against 0.03 to 0.25 s in other runs.

The flag is `HostTravel::InTransit`, here the join's own `joining` with the recall that ends it. Ruled out:

- The guest was not elsewhere: the host's copy of it stood at (-720.48, 2033.21) and its own player at (-720.57,
  2032.99), in the host's cell.
- Coming back twice alone: `GameTests` "A guest that comes back twice in a row is with the party as soon as it stands
  by the host" passes 0, 0.5 and 40 units from the host. Stalled guest frames, an unreadable place, packets held each
  way, a slow native move, a queued move of the game's own and a walking host each cleared it within 3 frames of the
  stall's end.
- Twenty joins back to back on the duo with the host in a conversation (`20261220-132015`, a probe): each left
  travelling at most 0.05 s after the join returned.

Not confirmed: that the guest's arrival report was lost or dropped (`HostTravel::Arrive` drops a report for another
trip without a word) and the recall was ordered again only at the leash's 15 s deadline, after the test stopped reading.

The guest's half is logged now (`PlayerTravel`, debug): `Travel follow to space ... cell ...: <answer>` and `Travel
align ...`, one line when the answer changes. A normal join shows `follow ...: issued` and 0.08 s later `align ...:
issued`, about 2 s into it. The host's half, the order and the report it accepts, is not logged.

Shown again, 2026-12-20, in `native-mounted-join` (each run joins a session whose host sits on a horse): the guest
logged `follow ...: issued` and then no `align` line of any answer, so its move never counted as landed. Exactly 15 s
later, the leash's deadline, came a second `follow` and its `align ...: issued` 0.1 s after (13:30:02 in
`20261220-132953`, 14:32:07 in `20261220-143157`, 14:43:38 in `20261220-144331`; in `20261220-143607` a lone `follow`
and the run ended before the deadline). In `20261220-144331` the lone follow came 0.15 s after the load returned and
BEFORE "First character sheet packet"; in the runs that aligned at once it came after that line. Runs that aligned at
once: 12:58:24, 13:14:58, 14:14:41, 14:41:09.

What a player sees: the second follow moves the guest 15 s into play.

Corrected 2026-12-20 15:45: the thrown copy is NOT started by that second follow. In `20261220-132953` and
`20261220-144331` the host's copy on the guest's game was thrown 40 to 100 units every 0.1 s for 12 s in the driver's
exit (M4; 136 and 129 steps over the film's limit) while its reference stayed on the host's place. The throwing starts
2.8 s after the driver's key, when the copy's exit ends; the second follow came at +3.7 s and +5.4 s. From that moment
the copy reads sit state 0, capsule flag 0x8000 clear, and its bones still on layer 33, keyframed (`bodies_layer` in the
film's `trace.json`); in the runs without the throw the same row reads layer 0. `AIProcess::SetSitSleepState` (39912)
puts a sitter's bones back only when it is called with state 0 while the sit state is still nonzero (0x140724DA0), and
playback writes a copy's sit state directly (`GraphPlayback.cpp`, `SetInputs`). Not proven: that the direct write came
first here, and that the capsule (layer 30, its own group) is then pushed by its own bones (layer 33, the horse's
group). Both throw runs had the passenger's landing code (`3a406b498`, `27f68fa5d`); 3 other runs with it and 4
without show no throw. The lone follow shows in 4 of 5 joins with that code and 0 of 3 without; no code path from one
to the other was found.

In the lone-follow joins the `follow` line comes 5 to 8 ms BEFORE that join's first "Local character read took" line;
in the joins that align at once it comes after it. `Travel` waits for the gate's completion while `Landing::issued` is
set, and only `AfterTravel` (`Code/plugin/Play/TravelInput.cpp`) reports it, when the native move moved and
`GameInput::CanAct()` holds. Not proven which of the two failed. Debug lines for it are in the tree (the travel hook,
the copy's seat work, the saddle exit).

Agent task: when a run shows it again, read the guest's lines for that join. No line: the order never reached
`Travel::Follow`. `not ready`, `unavailable` or `elsewhere` repeating: the native move or the placement. `align ...:
issued` with the host still travelling: the report was lost on the way or dropped by the host. Then the case in
`arrival_flows.cpp` beside the guard, red first.

Size: small. Needs: a run that shows it (the sweep), then GameTests.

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

### A guard's arrest greeting sometimes never comes

`dialogue-mouse-picks-fine` and `-jail` (Ivarstead, guard 2123C): 3 of 48 arrests on 2026-12-20 timed out at "dialogue
with 0002123C opens" (043450, 063611, 065022). The guard ran his alarm package (type 21), stood about 260 units from the
host and faced it, for 20 s, without a word. 37 greeted at once, 8 after 0.5 to 4.8 s.

Read in IDA: the greeting (`AIProcess__ConfrontAlarmTarget` 40076) waits while 37762 answers false. 37762 reads the
fresh detection state's `Seen` byte (+0x15), not its level ([crime](re/systems/crime.md)). Measured with a probe on 5
greetings: `Seen` true with levels -8 and -9 at every one, the host invisible, so an unseen host is not shown to be the
cause. A patch that lets any player of the party count was written and parked (`GreetsParty`; it decided nothing).
Next: when it fails again, read the guard's state of the host (seen, level, request time) and 40076's other gates.

Size: small.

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
  - Start: `HostCombat::OnTrapHit`, `HoldService::OnHoldEnd`.
  - 2026-12-09: the wait is gone (the host's game takes the horse as its hold ends, `hold-parts.md`), so the window
    is at most the host's own `NotifyHoldEnd` on its in-process route. Check it still exists before fixing.

### The mace touched a guest and did not hurt them

WarehouseTraps' mace swung at a guest and took no health (`20261223-093740-warehouse_traps_hurt_both`, once; the other
25 stored rounds hit). The guest had walked there along the navmesh and stood 48 units beside the plane the mace swings
in, where it only grazes a player. Both games recorded two contacts of a trap with that guest and no hit on either.
Nothing traced the contacts' speed or which trap they were with (the tripwire is one too).

Likely Skyrim's own: `PhysicsTrapHit` ignores a contact whose velocity squared is under 6 (`docs/re/systems/traps.md`, "A physics
trap's hit is the contact's speed"), and a graze is slow. Not shown, so a hit the guest's game lost is not ruled out.
The scenario now runs the guest into the middle of the swing, where every round has hit, so it no longer meets this.

Agent task: if a mace or another swinging trap spares a player it touched, trace that game's trap contacts with their
speed (`TESTrapHitEvent`): over the threshold and no hit is our bug, under it is Skyrim's.

Size: small. Needs: the duo.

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
- 2026-12-06, agent/world-state-flakes: `guest-picks-character-at-join` passes 4 of 4 since every snapped animation
  ends at its end key with its 3D updated (`OpenPose`, form-state.md "A snapped door"); its check covers the plates.
  Not measured: the plates' world turn read directly, and the host's quit and load.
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

`kill_move_table` (now `kill-moves-every`; host attacker, 2026-11-25): trolls pair, but every giant, sabre cat and bear row swings plainly. The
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

### A kill move held past its blow

`kill-moves-by-weapon`, 2 of 3 on open floor (2026-12-05). Its ragdoll rows all right since 2026-12-04 (the copy put
at its owner's rest and slept in one update, `physics.md`, "A dead ragdoll's powered joints"); the host's `2HMSlash`
rows were the check's (that clip sends no `KillActor` in vanilla either, its victim dies at `KillMoveEnd`,
`kill-moves.md`, "A clip without `KillActor`"); the host's swing on the wolf that started no kill move stood 40
degrees off the wolf's front at the stage's edge (the table now runs on open floor).

Fixed 2026-12-05: the guest's `pa_KillMoveI` and `pa_KillMove2HM3Slash` on a bandit held on the host, its victim
standing 1.79 s past its `KillActor` on the guest (once each; the guest's `pa_KillMove2HWB` of 2026-12-04 had the same
marks). The host's copy of the taken victim loaded its owner's in-pair variables (`bIsSynced`) with a replayed action
before the attacker's pair, which was then refused on it (`kill-moves.md`, "The taken victim before its pair on the
host"). Not seen since 2026-12-05 and left from before: the host's
`pa_KillMoveH2HBodySlam` gave no `KillActor`, and once the guest's copy's 18 bodies were still awake at the end.

2026-12-08, `feature/ownership` `219264185` and PR #249 alternated (base, #249, base, #249; 3 runs each, load 5 to 8):
both symptoms are back, on both builds alike.
- The dead victim's ragdoll awake (all its bodies, both games): base 4 of 6 runs failed (`H2HKneeThrow`, `H2HBodySlam`,
  `1HMWolfA`), #249 1 of 6 (`H2HKneeThrow`); the base once started no kill move on the wolf.
- Late death on the guest (the victim standing past its clip's `KillActor`, the guest attacking): not in these 166
  moves (the guest's blow to death at most 0.35 s base, 0.19 s #249). Earlier the same day, at load 10 to 13: about
  8 of 98 moves on #249 over 0.5 s (`ShortA` 0.69 s, `ShortC` 1.44 s, `2HWB` 1.78 s), 0 of about 70 on the base (at
  most 0.46 s), not alternated. At the lower load neither build shows it.

Agent task: read whether `H2HBodySlam` sends a `KillActor` in vanilla (`AnimTrace` on a kill in one game with no session); then why a
dead victim's ragdoll stays awake (`RagdollTrace` on `H2HKneeThrow`), and whether a loaded machine delays the guest's
death past its `KillActor`.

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
- `guest-sets-down-item` (now `guest-throw-lands-where-thrown`): "[host] shows it where it rests" timed out after 5 s.
- `guest-bump-moves-host`: "[host] 1 objects back where they were" timed out after 30 s.
- `world-changes-reach-guest`: "the client's world does not follow the host's". Second sighting 2026-11-27 (the
  cleanup branch `20a4acde`, 1 of 8 runs that night): the `open` step, the host saw `lock_changed` and `open`, the
  guest only `lock_changed`; the next 4 runs passed.
- `guest-steals-created-item` (now `guest-theft-bounty-message`) (scene, one run): "the party's bounty is {'host': {}, 'guest': {}}, expected at least 1".
- `object-rests-beside-orgnar` (scene, one run): "[guest] cheese has the host's rest" timed out after 2 s.
- `guest-rejoins-while-joined` and `guest_shows_only_hosts_npcs` (scenes): see [Headtracking on copies](#headtracking-on-copies)

- `guest-weather-own-region` (2026-11-23, every step passed): its end comparison found a Snow Fox (`107C2B`, Winterhold)
  at `weapon_state` 0 on the host and its copy on the guest at 3 (Drawn). The reverse of
  [A copy at Sheathed while its owner draws](#a-copy-at-sheathed-while-its-owner-draws); not read whether its copy
  missed a sheathe.
  Second sighting 2026-11-28, dev `087613325`: the same fox's copy idle (animation action, event and idle 0) against its owner's
  `moveStop`.
- `guest-mounts-bought-horse` (now `party-buys-horse-host`) (2026-11-23, every step passed): its end comparison found Ria (`1A6D8`, QASmoke) at
  `values.stamina_regen.delay` 1.17 on the host and 0.0 on its copy. A new readout (the stamina-regen gates, same
  day); not read whether a copy's delay should follow its owner's at all.
- `party-buys-horse-host` (2026-12-06, `agent/mount-flakes`, 1 of 3): the host's `activate 1A69C` (the stable's
  seller) opened no menu in 10 s ("the menu opens on 0001A69C"), before any horse; the other runs passed. Not read.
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

### Seen once in the run of 2026-11-28

Each failed once and passed in a rerun, or ran once. Agent task: when one shows again, give it its own entry.

Size: small. Needs: the duo.

- `kill-moves-every`, 40 minutes in: the guest crashed in d3d11 as `BSTriShape::LoadBinary` loaded a water mesh
  (`Water2048`, `Ripples02`).
- `knockdown-front-and-back`: the copy's visible skeleton up to 17.6 units from its owner's.
- `dive-client-player`: the guest's player at `swimStop` and its copy on the host at `SwimStart`.
- `party-item-moves-host` and `-guest`: both players' copies carried the house key and neither player did, at the start.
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
- `party-travel-mounted-guest` (2026-12-07, `agent/mount-flakes`, 2 of 4): every step passed, then its cleanup: "host:
  player in combat" (the baseline reloaded). Not read what it fought.

## Found by the audit of 2026-12-01

The full default run (463 flows) on `agent/test-suite-audit`, then each of its 49 failures 3 more times in one boot:
"2 of 3" counts those reruns. Logs: `build/coop-test/audit/` in that worktree.

### A guest read freed memory in the head update

Stands alone: one crash.

Agent task: Find the freed memory the guest's head update read in `guest-weather-own-region` (deleted 2026-12-02:
recreate through the MCP).

Size: small. Needs: the duo.

- **Once, in the third rerun** of `guest-weather-own-region`: the guest crashed in our plugin, reading `0xDBDB...`
  (freed memory, inferred from the fill pattern; no allocation history was taken) on a job thread, in the `ActorHeadUpdateEvent` handler (`RunnerService`). On the stack: a
  `BSDynamicTriShape` "MaleHeadNord", its facegen material, and Character `FF000DFA`. Its other two reruns failed
  differently: an NPC's facing (Enthir, 23 degrees) and 18 banner poses at the end, then the guest stopped answering.
  The crash log: the guest's `SKSE/crash-2026-12-01-15-58-37.log`. PR #190 changed the head hook.
- The `0x388` reads of `party-panel` and `hands-survive-reload-host-player` (no World in a cog swap) were fixed
  2026-12-04 (`re/systems/copy-face-tints.md`, "Off the main thread, and the cog swap"). This one is not shown to be
  the same: `~World` nulls the pointer before its memory goes, and nothing showed a swap in progress.

### A guest publishes a ragdoll bone another player holds

Size: small. Needs: a GameTests flow.

`GuestBodies::Ragdoll` sends every awake bone of its player's ragdoll, whether or not `Touch` took it. A bone another
player holds goes out stamped as that player's (`Author` other, its numbers, `Held`); the host's `Accept` refuses it.
Wasted traffic every frame of a drag, no wrong state seen. Found reading the code (ownership phase 6), not in play.

### `MovementService` compares a form id with a session id

Size: small. Needs: a GameTests flow.

`MovementService.cpp` (near line 140) compares an actor's form id with `MountService::RiddenMount()`, which is a
session id and always was. Found reading the code (ownership phase 4); what it lets through in play is not known.

### `party-buys-horse-host` depends on where the stable's horse stands

Size: small. Needs: the duo.

Run after run in one session it fails three ways, on `feature/ownership` with and without phase 4 (2026-12-07, five
sessions): "no way out 300 units clear from the horse" (every run after the first starts with the horse back in its
stall, package 3EAB9), "rides 300 units out" stopped at 59 to 213 with `synced=False` (a horse still walking when
bought, package 98454, walks into the stall area), and then "still shows NPC copies ['00068D74']" (the failed run left
the guest mounted). The claim lines are the same in passing and failing runs. Fix: stage the horse in the open paddock
and wait for it to stand before the get-on.

### Seen in the ownership runs of 2026-12-07

Size: unknown. Needs: the duo, on dev first (not yet run there as a whole).

The 24 physics scenarios in one session, on `feature/ownership` with and without phase 6 (three sessions), fail 4 to 6
each, never the same set; alone, each passes but `guest-push-mixed-like-vanilla` (below, on dev too):

- `guest-drags-dead-host` 3 of 3: the copy's body off its ragdoll (3 bones, 16 units) or bones a degree off.
- `guest-bucket-trick` 2 of 3: the host's bucket does not come to rest after the let go.
- `knockdown-front-and-back` 2 of 3: the copy's skeleton up to 94 units from its owner's.
- `host-drags-dead-guest` 2 of 3: no trunk bone under the crosshair; or the drag moved its copy 3 units.
- Once each: `guest-swing-moves-host` (the host's copy of the guest wears a sword its owner does not),
  `guest_drops_on_bottles_like_vanilla` (turns 10, vanilla up to 5), `guest-throw-lands-where-thrown` (staging: no
  clear bearing).
- `World::Get() off the game's thread` logged 2 to 4 times a session. 2026-12-09: one caller, by its return address
  the `Actor::Kill` hook (37896) in `Code/hooks/ActorHooks/Item.cpp` asking `World::Get().GetTransport().IsOnline()`.

### Seen in the audit of 2026-12-01

Size: small. Needs: the duo.

- `guest-push-mixed-like-vanilla`, 2 of 3: the host's object peaks at 339.7 and 333.3, under vanilla's 340.8
  (Physics, above): the guest's push is slower than vanilla's.
- `follower-guest-recruits` 2 of 3 and `follower-travels-with-anchor` 3 of 3: "desync before removing" the follower,
  on wildlife (an elk or a stump 90 to 120 units apart) and once Hilde's `sit_sleep` (host 3, guest 0).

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
- `kill-moves-cross-frozen-copy` (now `kill-moves-cross`) (0, 1): "the two swings did not start a pair on each game: nothing crossed".

Once in run 1, not in run 2 (still in the gate):

- `guest-guard-arrest-fine`: "the guest follows the host's weather and calendar" timed out after 5 s.
- `ragdoll-lies-as-host`: the copy's body 14 turned back 7 times within a second, its owner's once.
- Four flows "left behind: calendar hour 12.08": the harness skipped the world's reset on a status read from before a
  load; fixed (the reset is unconditional again), none in run 2.

## Found fixing the full run's flows (2026-12-02)

`agent/full-run-fix`: the audit's FIX flows, their staging fixed, each run two or three times on the duo.

Seen once: `guest-murder-party-alarm` passed its steps and failed its comparison on two lock-order inversions on the
host, ours on the stack (`SkyrimSE.exe+0x8185a5 > +0x11d4493` against `+0x11d394e > +0x818c83`); 1 of 2 passed
after its staging fix. Read 2026-12-05: the engine's own path arbiter / combat group pair, `[ours]` only through the
pass-through `HookUpdateCombatGroup`, now listed (`re/systems/lock-order.md`).

### A guest's drag of the dead host

`guest-drags-dead-host` and `host-drags-dead-guest`, 12 of 12 since the fixes (2026-12-05). Fixed: the kept weapon
anchored a dead player's corpse (its bodies now leave collision while dead), a pelvis grab pulled sideways pivots the
body, and an arm lying across the trunk (bone 14 or 16) took the crosshair: the harness aims at the spine from both
sides, standing then crouched, then from the head and the feet; every drag moved the body 6 to 58 units and the
owner's body followed (`physics.md`, "Dragging a corpse"). Left, seen twice in 6 runs before and not in the 12 since:
the copy lay apart from its owner after the drag, one bone 3 to 6 degrees off at the same place (bones 8, 13, 14, 16
in different runs), past the check's 0.05 rad; once the owner's own bones had moved since its rest too.

Agent task: read what turns one bone of a copy put at its owner's rest a few degrees (the joint motors, `physics.md`,
"A dead ragdoll's powered joints").

Size: small. Needs: the duo.

### The host's copy of a guest off the floor after a knockdown

`knockdown-front-and-back` 2 of 4 (the full run's audit, 2026-12-01): the host's copy of the guest's player sunk 32
units, or floating 34, in the check before Lydia is removed, while its owner stands. Cause not read. 2026-12-09
(`agent/keep-corpse-killmoves`): 2 of 8 with action replay removed and 3 of 8 before that (`371233f93`), 35.8 units.

Agent task: trace the guest's player and its copy on the host through the get-up (`RagdollTrace`), and read which
game's pose the copy keeps once its owner stands.

Size: small. Needs: the duo, then GameTests `physics_flows.cpp` (the knockdown cases).

## Found by the timed run of 2026-12-03

`agent/duo-timed-run` on `33f1a121a`: the full run once, shuffled, then 20 flows 5x shuffled
([the run](audit/timed-run-2026-12-03.md)). One run each unless counted.

### The host crashes disabling a staged wolf

`guest-drags-dead-host` once of many (2026-12-04, after `guest-angers-ally-party-enemy`): in `hold_respawn` the host's
`FF000DDC.disable` of its staged wolf, right after `stopcombat`, crashed the host. Access violation at 29798+0x20 reading
`0xDBDB...` (heap quarantine: a use after free), under the wolf's own update: 37347 -> 39108 -> 39637 -> 39578 ->
29575 -> 29798, `HookStartCombat Character FF000DDC` in its heap history. Crash log kept in the run's
`crash-2026-12-04-15-42-04.log` (host prefix).

Agent task: read 29798 and 39578 in IDA (what 39578 reads from the combat state that a disable frees), then repro with
heap history (`duo_start heap_history`) on a wolf disabled while it starts combat.

Size: medium. Needs: IDA, then the duo.

### A guest's console line on its own player

A guest's `player.unequipall` does nothing: the engine's table marks `UnequipAll` no reference function, so the guest
sends it to the host with its `player.` prefix stripped, and the host runs it on no reference (`console.md`, "A guest's
`player.unequipall`", measured 2026-12-04). Other non-reference functions whose handler acts on the line's reference
likely do the same. The prefix alone cannot decide where it runs (`player.setstage` changes a quest). The
engine's `PC` commands (`ModPCMiscStat`, `AdvancePCSkill`) run on the guest's own game since 2026-12-04 (`console.md`).

Agent task: find which non-reference functions' handlers act on their reference (the handler's code, as player natives
are decided), run those locally for the local player; a `ConsoleCommandRules` unit case and a GameTests console flow.

Size: medium. Needs: IDA, then no duo until the check.

### A leave's last record over Steam or an instant rejoin

A guest's leave sends its record, and since PR #211 `Net::Client::Close` disconnects only once it is delivered
(`player-save-state.md`, "Hands"). Two paths still lose it (Codex review of #211):
- A Steam guest: `SteamService::Leave` pumps the loopback once and closes the tunnel at once (Steam's unreliable mode:
  no resend), and the host's `CloseTunnel` kicks the player before its network update reads what came.
- An immediate direct rejoin: `Connect` ends the pending disconnect (`DropLeaving`), dropping a record not yet acked.

Agent task: keep the tunnel and the host's player until the leave's packets are acked (bounded), and a rejoin waits
for the drain; a GameTests flow through a Steam invite that equips and leaves at once.

Size: medium. Needs: no duo (GameTests' Steam fake).

### A load's stack misses a late or moved guest

From the review of PR #220 (read in the code, not measured): a load's arrival stack (`TravelService::OnGameLoaded`)
takes a player's copy only inside the arrival window, so a guest reconnecting more than 5 s after the host's load can
shove the host off its saved spot. Guests whose own saved place is elsewhere in the host's cell move there by
`JoinBridge::ApplyPlayer`'s queued `MoveTo` (56626) in the same cell, which makes no new stack, so two of them saved
together can shove each other. `player-travel.md`, "A load stacks the party".

Agent task: a GameTests flow for each (an asymmetric reconnect; two guests with a queued move), then stack on the
expected returning players and on each saved placement's end.

Size: small. Needs: nothing.

### Seen once in the timed run of 2026-12-03

Each failed in its only run. Agent task: when one shows again, give it its own entry.

- `follower-travels-with-anchor` (2026-12-05, agent/copy-combat-ai, 1 of 5 runs since): "the follower's native
  pathing target is the requested member" timed out (15 s).
- `host-quickloads-party`: a created potion `64B33` with flag `0x100` on the host only, after the load.
- `guest-picks-character-at-join` (2026-12-06, agent/world-state-flakes): fails once the guest's own character store
  (its prefix's `SkyrimCoop/characters`) has piled up records from earlier runs (each restart of the guest leaves one).
  With 21 records the save's row lies beyond the nine rows the picker's number keys reach (1 of 1). Measured with 6 to 8:
  3 of 3. With 17 to 18 it also hit the rejoin race #222 fixed.
- `names-in-every-case` (2026-12-06, agent/world-state-flakes, 1 of 7 runs, its third pass after
  `client-beast-form-stays-client`): "desync before removing FF0009DD": Mikael (`1A671`) played `IdleLuteStart` (idle
  `618381`) on the host while his copy on the guest showed `CyclicFreeze` and idle 0.
- `guest-player-in-switched-combat`: the guest's `1A695` did not follow the host's (deleted on the host). Passed 5 of 5
  on 2026-12-05 (agent/copy-combat-ai, alone and after other combat flows).
- `dialogue-guest-placed-barter-reopens`: "the merchant offers its barter line" timed out (30 s); the host left in
  combat. 2026-12-04 (agent/party-items-barter): both Belethor flows pass alone (3 of 3 each) and fail only back to back
  in one boot: `dialogue-guest-placed-barter-reopens` after `journey-town-visit` at the same step (no combat), and
  `journey-town-visit` after it at "[host] Belethor runs the party conversation". The first one leaves Belethor's state.
  2026-12-06 (agent/barter-gate-flake): `dialogue-guest-barter-return-accepts-choice` failed 1 of 10 at the same step,
  its third run in one boot: the guest's activate opened no conversation in either game (no "asking the host" line). Both
  games' `MenuTopicManager` read `close_in_progress` with no speaker 30 s later. The plugin logs were unflushed, so the
  failing run is not in them.
- `copy-strafes-with-host`, failed 1 of 5: one copy frame off its owner's speed by a third (-353 against -487).
- `guest-murder-party-alarm`, failed 3 of 5: the Prisoner lying or kneeling on the host (its owner) while its copy on
  the guest stands (pelvis 25 against 71, heads 50 units apart), at the end comparison. Not seen in 22 runs on
  2026-12-05; its other two failures are fixed (crime-flows: the inversion is the engine's, Orgnar now faces the host).
  Twice in those 22: "the host makes no noise (a bump's is over)" timed out (8 s) after the fresh witness was placed
  at the first one's spot, 100 units before the host; the step now explains itself with the witness's `sight` readout
  (distance, noise and its timer).
- `guest-guard-arrest-fine`, failed 1 of 10 on 2026-12-05 after passing every crime step: "the guest follows the host's
  weather and calendar" timed out (5 s) in the end comparison, after the fine's tether travel and `coc QASmoke` (both
  games on weather `10A241`, the hours 0.02 apart at the failure). The comparison now says what differed.
- `dialogue-lucan-claw-under-stress`, failed 1 of 5: Lucan's line said twice on the host, not on the guest's copy.
- `guest-ivarstead-jail-mouse`, failed 1 of 5: "[client] shows server actor D" timed out (15 s), the guest never showing
  the enabled Ivarstead guard's copy. Not seen in 14 runs on 2026-12-05 (its blind guard placement fixed then).

## Test tools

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
fixed 1/60), then write a flow that measures what crept, and check it fails with `SKYRIMCOOP_DISABLE_HOOKS=FrameGuards`.

Size: small. Needs: the duo.

- 2026-12-02: its failures (2 of 5 shuffled) were Orgnar's: the bar's seven woke through his body 13486 at either step
  (physics.md, "Woken still"); with the inn's NPCs frozen it passed 5 of 5 shuffled. But with `HavokStepFix` left out
  it passes too, frozen (0 awake at 0.04) or not (15 against 15 awake, nothing moved over 1 unit in either window).
  With the hook in, `setini fMaxTime` is overwritten each frame (`HookUpdatePhysicsTimes`), so its two windows run
  the same step. Dropped.

### dropped-item-handed-back fails staging on the ownership branch

Seen 2026-12-08 on `feature/ownership` with and without #249: `dropped-item-handed-back` times out at "[host] NPC on
the stage", with a lock-order report of ours in the log (an actor's reference lock held for write at
`SkyrimSE.exe+0x172a5b`, asking at `+0x187881`, against `+0x187a10` then `+0x165490`). Not read in IDA, and not run on
`dev`.

### An arrow sticks in a player's copy's inventory

A player's arrow that hits another player can end up in that player's copy's inventory on the shooter's game, though
its owner (the victim's game) has no such arrow: the copy carries one more than its owner. Seen 2026-12-08 in 1 of 3
runs of `friendly-fire-guest-lands-once` (its arrow step: `left behind: client: its copy carries 0001397D 24
(baseline 23)`); the victim's own count was taken back. The engine puts a hitting arrow in its target's inventory
with a chance (the projectile's impact), on the shooter's game too, where the target is a copy.

Agent task: find where a projectile's impact adds the arrow to its target (IDA), and keep a copy's inventory its
owner's (the add dropped on a copy, the owner's own add relayed as usual). The flow above is the test (repeat 3+).

Size: small. Needs: the duo.

### A guest's own script explosion stays on its game

A script's explosion (`PlaceAtMe(explosion)`, 56203 -> 13723's EXPL branch) reaches the other games only when the host
places it (`NotifyScriptBlast`, `docs/re/systems/traps.md`, "The blast on every game"). A guest's game places one
when the script runs there: an effect on the guest's own player or on an actor that guest owns (the target's owner
applies spell effects, so its `OnEffectStart` runs on that game only). Its `WorldInput::Blast` posts nothing on a guest,
so the explosion stands and hits on that guest's game alone: the host's NPCs and the other players beside it are not
hit, and nobody else sees it. Read in the code, not seen in a run; which vanilla effect scripts place explosions on
their target was not listed.

Agent task: list the vanilla effect scripts that `PlaceAtMe` an explosion (Data/Source/Scripts), stage one on a
guest's player, and relay the guest's report through the host (a request the host checks and broadcasts, the guest
not placing it twice). A GameTests flow first: the guest's `Blast` reaches the host and the other guest once.

Size: small. Needs: the duo for the staging.

### A dragon a guest kills in the air is the host's kill

A guest deals the last blow to a dragon in flight. Skyrim puts the death off until the dragon lands, then queues it for
the host's player (`ActorProcess::EndDeferredKill` 40036 passes `g_thePlayer`), so the kill would count as the host's.
Read in IDA (`docs/re/systems/actor-state.md`, "Flying, and a kill in the air"), not seen in a run.

Agent task: show it outdoors, where the dragon can land: a guest kills a flying dragon and the host reads its recorded
killer (`Actor+0x108`) after the landing. Then teach the fake the deferred kill, with a GameTests flow that fails, and
keep the killer who dealt the blow.

Size: small. Needs: the duo.
