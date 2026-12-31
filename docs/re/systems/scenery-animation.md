# Scenery that moves on each game's own clock

Trees and the cairn banners move their bones in every game. None of that motion is sent between the games, so the
end world comparison does not compare their bone poses. A banner's loop is in each game's own save (`kAnimation`,
below). It still compares their placement, flags, 3D and bodies
(`comparisons.reference_differences`). Read in IDA on 1.7.104 and measured on 2026-12-17.

## Trees (TREE): wind sway, posed only on camera

- `BSTreeNode::OnVisible` (105604) runs from the culling pass, only for a tree that is drawn. That it is what lets a
  tree animate is inferred from the measurement below, not read.
- `BSTreeManager::UpdateTreeAnimations` (`0x14043f640`) runs every frame:
  - it copies the wind direction (`BSTreeManager+0x70`);
  - for each queued tree, it adds the frame's time to `BSLeafAnimNode::runningTime` (+0x164) and calls
    `BSTreeNode::ComputeTreeLODBlend` (27110).
  - It stops for the frame once a `QueryPerformanceCounter` budget is spent.
- `ComputeTreeLODBlend` writes each branch bone's local rotation (`NiAVObject+0x48`) from the wind and the bone's
  swing data. It works on a round-robin window of bones, sized by the tree's LOD.
- Measured in one game with no session (LateOutsideHelgen):
  - On camera, tree 5C197's branch bones change by up to 0.069 in a rotation entry within about a second. In
    golden-claw's end comparison, the two games differed by 0.04 to 0.06.
  - Off camera, every tree bone holds still: the pose freezes at whatever phase it was last drawn in.

## Cairn banners (MSTT B6336, B6337): a looping keyframe idle

- `RockCairnBanner01.nif` and `02.nif` have no Havok bodies. Six bones are driven by a `NiControllerManager` with one
  `NiControllerSequence`, `SpecialIdle`.
- `NiControllerSequence::Update` (72460) sets the sequence's offset to `-time` at its first update. So the loop's phase
  is set by when that game first updated it, and from then on it runs on that game's own clock.
- Measured in one game with no session (LateAfterElderKnowledge):
  - Near the player, the banner bones move 16 to 150 units between readings about a second apart, whichever way the
    camera faces. In elder-scroll's end comparison, the two games differed by 30 to 45 units.
  - About 8,000 units away, the bones do not move at all, so each game freezes the loop at its own phase.
- The reference carries change flag 0x10000000, `TESObjectREFR::ChangeFlags::kAnimation` in CommonLib, which the
  comparison already treats as each game's own (`CHANGES_OWN`).

## Lights (LIGH): a flicker that moves the light

A light's record gives how far its flicker moves it: 12 units for `LightCampFire01` (AF8BA, movement amplitude in
`DATA`). In `faendal-letter` on 2026-12-30 the two games had the light of AF8BB 6 units apart. That each game picks its
own movement is inferred.

## What the comparison can still see

The comparison reads each game again over a second and skips nodes that moved. A frozen loop does not move, so that
skip cannot catch it, and these kinds are left out by type and base. Placement, the enabled flag, 3D presence and
bodies are still compared (`scripts/test_world_diff.py`, `NarrowAmbientFilters`).

Live, a one-sided difference on a tree could not be made in a session:

- the engine refuses to move a tree ("cannot be moved");
- a guest's `disable` is sent to the host, so both games read it disabled;
- the harness's `disconnect` sends the guest to the main menu.
