# Player interactions on Steam 1.7.104

Read 2026-12-12 in the unpacked executable, image base `0x140000000`.
[Read journal](../journal/1.7.104/rewrite-interactions.tsv). Addresses below are virtual addresses.
The runtime consequences are inferred from these reads and the rewrite source. No new game measurements here.

## A tap, a prompt and a held grab (between-players R4, R6)

* **Read.** ActivateHandler (42420) sets pending at `0x1407B269C`. A hold calls StartGrabObject (40552)
  at `0x1407B275D`, release has its own path at `0x1407B2810`, and a tap calls 40548 at `0x1407B2835`.
  40548 reads the crosshair handle at `0x1407515A1`. Its call at `0x140751663` (+E3, E8 38 91 01 00)
  passes a handle pointer to 41003. This applies perk entry 14 at `0x14076A821` and can construct the
  activation choice menu at `0x14076AA9B`. True branches at `0x14075166A` to handled at `0x140751696`,
  past ActivateRef and clear of the failure sound at `0x140751755`.
* The ordinary 19796 call at `0x14075168D` (+10D) dispatches the event at `0x1402F15E4`, processes
  ExtraAction at `0x1402F16BA` and child activations at `0x1402F1843` before the base virtual +1B8 at
  `0x1402F186A`. TESNPC::Activate (24715) can open loot at `0x1403C09A7` or pickpocket at `0x1403C0C7B`.
  Its text (24716) selects Search at `0x1403C126B`, Pickpocket at `0x1403C12FE` or checks Talk at `0x1403C1327`.
* **Consequence.** A refusal in 24715 alone leaves two earlier effects. Handle a player's tap on another
  player at the choice call and the direct press, with 24715 covering direct base activation. This leaves
  scripted ActivateRef events outside the physical press alone. Text is suppressed for live players and
  offers only dragging for dead ones. The native hold still runs.
* **Read.** 40552 enters 40555 at `0x14075199A`. The latter checks actor death through +4C8 at
  `0x14075270A` unless the override at `0x1420B7200` applies. Mass (26020) enters spring creation at
  `0x140753022`, `0x1407534D2` and the hold update (40556) at `0x140753CE0`.
* **Earlier measurements.** [Dragging a corpse](physics.md) found that keeping a weapon in hand both
  weakened the pull and pinned the body. Zeroing all mass lost the hold. PlayerDeath counts ragdoll
  mass and disables held collision after 37896. NPCs keep native mass and gear. Simulation::Groups
  assigns held gear the bones' group but preserves the low seven layer bits. A group override must
  leave layer 15 to the native filter even opposite a different moving group or a played body.
  HostBodies grants the dragger authority, then the reliable rest carries the final bones. FollowBody
  also updates the root, including on the dead player's game.

## Bumping and passing through (R5)

**Read.** 40447 asks 78291 for the bumped character body at `0x140745568`. Its reference lookup
19750 at `0x14074558B` (+38B, E8 50 97 BA FF) may return null. Null skips the retain and release,
the actor check and the branch at `0x1407455C5` goes to `0x1407455EF`. For an actor the teammate
test is bit 26 at `0x1407455CA` through `0x1407455D5`, followed by the timer and 37711 at `0x1407455EA`.

**Consequence.** Hide the other player only from this lookup. The ordinary capsule and faction flags stay
intact. The arrival exception at 78553 already uses registered capsule pairs and expires on separation.
Compare the earlier [noise measurements](stealth.md) with an NPC bump as a positive control.

## Riders, pairs and disintegration (R2)

**Read.** 38628 calls collector 25931 at `0x1406CDAFC` and tests AL at `0x1406CDB01`. The cone in
47272 calls 47297 at `0x14086630F`, `0x14086647C` and `0x140866527`. Projectile 44204 tests the hit
count at `0x140800A1C` and takes the empty branch to `0x140800C1C`. The rewrite already filters the
sweep, candidate checks and projectile hits. Removing only co-riders lets later contacts through.
Host ride checks use the shared ride for the driver and passengers. A pair also needs both actors free.

37615 writes Actor+F0 at `0x1406939E0`. End stages 2 and 4 in 37616 clear the 3D at `0x140693AA2`.
54655 posts the ash pile at `0x1409FFD54`. SetAlpha (54746) clamps at `0x140A02218` through
`0x140A02236`, adding 2 only for a non-instant change. Instant zero reaches the process at
`0x140A02239` and the actor virtual +700 at `0x140A02249`.

**Inferred timing.** [The ash script](death-disintegrate.md) waits and calls SetAlpha(0, true)
before its end stage. The end can arrive after revival. Refuse pile and destructive stages for all
players and consume the local end mark on the game thread even when already alive, repairing zero
alpha. The timing of a late script on the rewrite still needs a live check.

## Attack credit and healing practice (R3)

**Read.** 38627 calls the attacker's skill virtual +7B8 at `0x1406CD5C2` (bash branch at
`0x1406CD57B`) and the victim's at `0x1406CD750`. The sneak call in 38586 is at `0x1406CA9EC`.
40488 tests for a positive amount in XMM2 and calls 41561 at `0x140749A05`. The kill statistics
sink 37011 checks victim +8 at `0x14066CFAB`, killer +0 at `0x14066CFBC` and the local player at
`0x14066CFC8`. It can increment a statistic through 16360 at `0x14066D16B` and returns zero at
`0x14066D170`. It has no player-copy exception.

**Consequence.** Scope the skill exclusion to the physical hit, including the queued ProcessHit.
Skip only the statistics listener for a player killing another player, returning zero so dispatch
continues. The killer remains available to death, scripts and party announcements. NPCs, including
summons, still take the normal credit path.

**Read.** An accepted fire-and-forget effect in 34526 reads usage through +300 and calls +7B8 at
`0x1405D201F` for usage awarded at cast. The other path is per effect. Archetype flags based at
`0x142076028` are 9A for value and dual value modifiers. 34100 tests bit 80, checks the caster
handle +34, channel or once flag (+7C bit 80000) and the +B8 predicate. It reads usage at
`0x1405BDA0C`, scales concentration by the time step at `0x1405BDA41` and calls +C0 at
`0x1405BDA50` (FF 90 C0 00 00 00, return 34100+166). It multiplies by that fraction and calls the
caster's +7B8 at `0x1405BDAB2`.

* 35086 stores the actual change at +94 for the primary value at +90 (`0x1405E7935` through
  `0x1405E793D`). 35088 computes the absolute change over effective magnitude, clamped to [0,1],
  with a near-zero case (`0x1405E7A13` through `0x1405E7A62`). Value, dual and peak share this slot.
* SpellItem +300 at `0x1417E5D08` points to 11495. It takes the effect item at +0 and fills skill
  +8, cost times multiplier +C and by-effect flag +10 at `0x1401555DC` through `0x140155616`.
* Character +7B8 at `0x141923A10` points to the empty return in 37647 (`0x1406990E0`).
  PlayerCharacter's slot at `0x141929E78` points to 40488.

**Inferred consequence and limits.** On the recipient the remote caster is a Character. Its advance
is lost. Observe the scale only at the verified call after a positive health change. The host requires
the recipient's report for an accepted landing with both current lives and matching spell, entry and
effect. The caster computes the amount locally for a non-hostile static Restoration healing spell.
One landing permits one report within five seconds, with at most 256 pending. Additional ticks per
landing or a late report could undercount. Check Healing Hands and Heal Other at full and partial
health against NPCs and players, including whether the native remote channel reaches 34100.
