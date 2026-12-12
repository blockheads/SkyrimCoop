# Stealth and head tracking in the rewrite

Steam 1.7.104, 2026-12-12. [Read-only IDA journal](../journal/1.7.104/rewrite-stealth.tsv).
The addresses below are virtual addresses in the executable at image base `0x140000000`.

## What the executable does

### The eye and Sneak use

**Read.** The award for moving in sneak comes from the player's meter update, 40593 at
`0x140756950`. A detection job supplies an input to that update.

| Site | Read in 1.7.104 |
| --- | --- |
| `0x1407569B7` | Outside combat, 41408 returns the highest signed level in EAX and writes a count. Positive levels become 100. Negative levels survive until the skill calculation even though the HUD clamps them to zero. Standing still suppresses the use. |
| `0x140786449` | 41408 asks 37758 at priority 3 per eligible high actor. The count uses the state byte at +0x15 (`Seen`). Its level at +0x10 is a separate question. This permits a count above zero and a negative level together. |
| `0x1407569A0` | In combat, the input is 100 minus the truncated lowest stealth points from 46877. The count starts at one and the movement test is skipped on this path. |
| `0x140756A2A`–`0x140756A5E` | Requires actor-state bit 0x200, clear 0x400 and no mount, a nonzero count and no standing-still veto. |
| `0x140756A65` | 26491 at `0x140421800` returns zero for 0, -1000 or a signed level at or above setting 375756. Otherwise it returns the float at 375759. The **file image** holds 100 and 0.5 respectively. These are settings, so their live values can differ. |
| `0x140756A6A`–`0x140756A83` | The rate is multiplied by the incoming XMM1 saved in XMM6. EDX receives 15 (Sneak), XMM2 the product. Player vtable 208040, slot 0xF7 at `0x141929E78`, points to 40488 at `0x1407499E0`. Positive use goes to 41561. See [skill progression](experience.md) for modifiers and perks. |

**Inference for the guest.** A moving, unmounted guest in sneak outside combat can gain skill use while
a nearby witness has `Seen` set and the highest level is negative and above -1000. A detected guest
gets input 100 and zero use at the stock cutoff. An empty room also gives zero. Both 41408 outputs
and the 46877 reading come from the host. The guest's native 40593 and 40488 run once on its own
character. The fake models the input before skill multipliers. No XP award is sent over the network.

### The witnesses and the strike

**Read.** 37765 can reuse an existing state, set its level to 100 and call 42705 at
`0x1406A264D`. The normal job uses 42704, which clears the request stamp at `0x1407C4005`.
42705 leaves it queued. Both can notify listeners. The rewrite installs a hidden result for a
player judging another player or a copy judging the local player, preserving the native queue work.
41408 applies its extra meter exclusions for its own player only. The host repeats them for each guest.
An excluded NPC's individual detection still matters to an attack against that NPC.

**Read.** The comparisons at `0x1406A351F` (37774) and `0x1406A2ABD` (37768) test R14 against the
player for range and ray selection respectively. 37774 reads light through 39509 at `0x1406A35C1`
and truncates to integer at `0x1406A35C6`. It reads clamped Sneak through 27284 at `0x1406A37D1`,
invisibility AV 54 at `0x1406A37E5` and movement noise AV 92 at `0x1406A3886`. 26365 scales the
target's skill for the real player only at `0x14041CE12`–`0x14041CE1C` before entry point 57.
The copy uses the skill already installed by player training and the same multiplier 371401 and
offset 371398 at the detection call. 37711 writes the actor's transient action noise.

**Read.** Both hit paths 44001 and 44002 reach 44016 at `0x1407F17C0`. It checks the local striker,
victim and native sneak eligibility. The combat target check 38571 at `0x1407F19F7` can skip the
bonus before the priority 3 detection call at `0x1407F1B24`. One branch also asks at priority 1
at `0x1407F1A27`. Treating combat membership alone as inconclusive reaches the final check. For
a guest that check uses this victim's detection of this striker. A positive witness without a
registered life temporarily blocks the bonus only on its host subject. The next reading replaces
that with the exact life. An unknown victim or missing first reading cannot earn a bonus.
Skyrim supplies the multiplier at hit +0x70, applies entry point 18 at `0x1407F1B6E`, multiplies
the damage and sets flag 0x800 above one at `0x1407F1B93`.

**Read.** 34369 at `0x1405C90A0` sets alpha to one and applies refraction interpolated from 11412
to 11413 by the clamped remaining strength times 0.01. 34370 at `0x1405C9180` reevaluates strength
after the modifier ends. Only zero clears refraction and updates alpha. Character vtable slots C3,
E0 and E1 resolve to 38714, 38721 and 38722. Copies present the owner's remaining strength.

### Who drops a look

**Read.** 38009 at `0x1406B3F20` chooses a handle in EBX. This can be the scene's turn
between the script and default slots or the highest slot from 39484. The following branch is
why swapping just the call to 37758 cannot fix a look held on a guest.

| Site in 38009 | Read in 1.7.104 |
| --- | --- |
| `0x1406B41A7` | Compare EBX with player handle 403520. A different handle takes `75 66` (JNE) at `0x1406B41AD` to `0x1406B4215`. |
| `0x1406B41AF`–`0x1406B41BF` | Priority 3, target player 403521, observer RSI. Call 37758. |
| `0x1406B41C4`–`0x1406B41CD` | After `test rax, rax`, a null state takes `74 4C` (JZ) at `0x1406B41C7` to `0x1406B4215`. A signed level above zero also keeps the look. |
| `0x1406B41D6`–`0x1406B41F0` | Talking to the player (39347), running package type 2 (39155 earlier at `0x1406B4194`) or greeting (39353) also keeps it. |
| `0x1406B41FB`–`0x1406B420B` | 39467 clears the default slot. 39484 reads the winner again. |
| `0x1406B42B9` | 12331 resolves the selected handle when the actor reaches this part of the animation update. |
| `0x1406B4381`, `0x1406B43A9` | 39479 tests the ambient timer and slots 1, 3, 4, 5. 38012 picks a target using 37919 and scoring through 38008. |
| `0x1406B4617` | 37851 can supply a path look position. Animation also controls head tracking through 42840. |

**Implementation.** Match both player globals, both short branches including their displacements,
the arguments, call destination and return test. For an NPC looking at another NPC, including
in solo, returning null reaches the same `mov rcx, rsi` at `0x1406B4215` as the original
handle mismatch. The call to Get3D follows at `0x1406B4218`. If either branch changes,
leave the block intact.
On a simulated NPC's turn, let 37758 ask about the selected player, then rejoin
at `0x1406B41C4`. A copy answers no state, leaving the decision with its owner. The actor job
itself owns any clear. On a copy that job installs the owner's winning slot through 39783 before
38009 and skips a local ambient pick. The existing dialogue path supplies the partner and body turn.
The scene lookup records just the selected handle for the next observation of this binding.

**Read.** 37919 at `0x1406ACDC0` calls 39856 for the observer at `0x1406ACE0B`. The next
instruction at `0x1406ACE10` saves the result. A null controller skips its distance check.
The player comparison at `0x1406AD1AE` is on the close target path.

**Approximation.** An idle NPC near a guest can be outside the host's animation range. For that
projected pick only, 37919 sees no controller for the observer. It still tests the target and
the picker requires positive detection through 37764. First person asks 38012 for a look on
the owner and falls back to the displayed player's eye ray through 37851. Both projections
use 1.25 s between picks, approximating the ordinary randomized interval. A lost target can
trigger an earlier pick. Neither forces the graph on. A loaded actor with no tracking update
may not turn. Only shared actor lives and placed non-actor references can travel as targets.

## Evidence and remaining checks

Earlier game observations of queued passes, bump noise and head turns are in
[stealth](stealth.md) and [actor AI and copies](actor-ai-and-copies.md). This pass read the
Steam executable and source only. No new live timings or skill deltas were measured.

- Host reads coalesce per guest at a 100 ms minimum interval, with a 500 ms idle refresh.
  A hit uses the last private reading and can race a newer detection. Scene turns shorter
  than the 100 ms observation interval can be missed. Changes to or from either special
  Sneak input (0 and -1000) bypass the ordinary five-point threshold.
- Light changes ride upstream movement samples. After 100 ms with the same pose,
  `RecordMovement` sends one reliable `Rest`. Further unchanged poses send nothing, and
  `AcceptSample` rejects samples while resting. A light can still change or the last moving
  sample can be lost. The guest therefore sends the latest changed light reliably at most
  once a second on its own. Life, action noise and movement noise changes send immediately
  at the next reading. The host compares guest ticks so a delayed packet on either channel
  cannot roll light back.
  The detection skill read assumes the integrated training path has applied the guest's
  current skills to its copy. Check that value on the host after a rebind.
- The harness request `{"cmd":"senses","eye":true}` exposes the local eye and local Sneak
  progress. Compare a moving guest near an unaware witness with nonzero count and negative
  level, the same guest motionless, and the same guest detected. Check within one skill
  level. Supplying local form numbers for `actor` and `target` also reads existing detection
  and head slots. `process_light` is the raw process reading. Asking for the local eye on
  the host can queue detection.
- With actor timings armed, `actor_calls.witnesses` counts and times complete scans per
  guest and `actor_calls.head_observation` counts and times observations per source. The
  crowded-city run with two guests remains a live check.

### Limits at the magic boundary

These are integration observations from the December 12 magic review. They were not measured
in this pass. The strike decision above only controls the native sneak multiplier. If the host
ignores a hit spell from an NPC against a guest and that NPC's copy has no perks, neither game
applies that hit spell. Separately, retaining a guest enchantment for later native reads keeps
each distinct recipe in the host's created-object list and hence in its saves until a load
without those recipes.
