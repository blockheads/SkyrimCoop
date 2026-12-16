# The player's two roots and the camera

The player has a third-person 3D root (`Get3D1(false)`, vfunc 0x6F) and a first-person one (`Get3D1(true)`). Each
root's `kHidden` (`NiAVObject+0xF4` bit 0) says which one draws. Read in IDA on 1.7.104 (2026-12-03) unless marked.

## Who switches them

`PlayerCharacter::ShowFirstPersonRoot` (40476; player, first person):

```text
off the main thread (39033)                    -> queued as task 75
either root missing                            -> nothing
first person and the player dead (vfunc 0x99)  -> nothing
the bits equal, or the root to show hidden     -> third.kHidden = first person, first.kHidden = !first person
```

So with both roots present, `ShowFirstPersonRoot(false)` leaves the third-person root shown.

- `ThirdPersonState::OnEnterState` (50894) sets its `+0xDE`. `ThirdPersonState::Update` (50896) then calls 40476(false)
  once and clears it, even if a root was missing and nothing changed.
- `FirstPersonState::OnEnterState` (50722) calls 40476(true).
- `Main::ResetGameForLoad` (36601, our name) and `PlayerCharacter::Revert` (40543) call 40476(true) before a save loads.
  `PlayerCharacter::LoadGame` (40540) sets the saved view. `PlayerCharacter::FinishLoadGame` (40542) sets the camera's
  again, only if there is a first-person skeleton.
- A player dead of a refused ash or goo stage stays hidden by our hook of 40476
  ([death-disintegrate.md](death-disintegrate.md)).

## What else keeps a body from drawing

With the third-person root present and its `kHidden` clear:

- the culler set `kNotVisible` (`1 << 20`), for instance by a world bound left somewhere else;
- its parents do not reach the scene the camera draws;
- its world position is away from the reference's;
- no geometry under it is shown, or a node above it is hidden;
- its fade node's `currentFade` (`+0x130`) is 0. `+0x100` is only the target ([actor-state.md](actor-state.md)).

Measured on the duo in third person (2026-12-04): a body that draws is not culled, is in the scene at offset 0, has its
bound's centre 64 units from its position (radius 82) and shows 13 of 15 shapes.

`Actor::DoReset3D(true)` (40255) on the player takes every worn part off both bipeds. Outside menu mode it then rebuilds
the 3D at once, on the calling thread. Call it on the main thread: elsewhere the parts go while the main thread draws.
That such a race could leave a root with nothing to draw is a hypothesis, not reproduced.

## Open

The host's body was invisible in a playtest of 2026-12-02 and no cause is known
([bugs.md](../../bugs.md#the-hosts-own-body-invisible-in-third-person)).
