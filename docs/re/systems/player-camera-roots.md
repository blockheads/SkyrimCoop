# The player's two roots and the camera

The player has two 3D roots: third person (`Get3D1(false)`, vfunc 0x6F) and first person (`Get3D1(true)`). Which one
draws is each root's `kHidden` bit (NiAVObject +0xF4 bit 0). Read in IDA (1.7.104) unless marked.

## Who switches them

`PlayerCharacter::ShowFirstPersonRoot` (40476, player, firstPerson):

```
off the main thread (39033 ShouldUseTaskQueue) -> queued as task 75, runs later
either root missing                            -> nothing
firstPerson and IsDead (vfunc 0x99)            -> nothing (a dead player stays third person)
apply when the bits are equal, or the root to show is hidden:
    third.kHidden = firstPerson; first.kHidden = !firstPerson
```

So with both roots present, `ShowFirstPersonRoot(false)` always clears the third-person root's bit.

Callers:

- `ThirdPersonState::OnEnterState` (50894) sets +0xDE; `ThirdPersonState::Update` (50896) then calls 40476(false) once
  and clears +0xDE even if 40476 changed nothing (a root missing).
- `FirstPersonState::OnEnterState` (50722): 40476(true).
- Before a save loads, `Main::ResetGameForLoad` (36601, our name) and `PlayerCharacter::Revert` (40543): 40476(true),
  which hides the third-person root. `PlayerCharacter::LoadGame` (40540) sets the saved view, and
  `PlayerCharacter::FinishLoadGame` (40542) sets the camera's view again, but only if a first-person skeleton exists.
- Bleedout camera, furniture camera (50813), auto vanity, iron sights, VATS, RaceSexMenu.

## What we write

- `engine/CriticalStage.cpp`: re-hides the third-person root after each 40476 call, only while the player lies dead
  from a refused ash or goo stage ([death-disintegrate.md](death-disintegrate.md)); dropped once alive.
- `engine/Interface/LiveMenuHooks.cpp` (`UpdatePlayer`): hides the first-person root during frames of the live map and
  puts its bit back on the next player update. It never touches the third-person root.

## The invisible host (2026-12-03, not reproduced)

Measured on the duo (vanilla, then with USSEP and Alternate Start): coc, door travel with F pressed at 0.3 to 2 s,
death and respawn, and a save load all left the roots right (harness `camera` -> `player_body`, MCP `look`). A POV key
press during a load's fade is dropped. Since 40476 always clears the third-person bit on entering third person, a body
that stays invisible through POV toggles is not this bit. It would have to be a root missing (40476 then does
nothing), the fade node's current fade (+0x130, read by 19384), the actor's alpha, or a mod. That is inferred, not
measured.

Reported by the user: it happened on the 4-plugin playtest pack, and toggling POV back and forth never brought the body
back. So it is not the third-person root's `kHidden` while both roots exist. The `/bug` snapshot's `body_hidden` reads
only that bit, and no playtest report caught it.

## What can hide a body that is not hidden

A root that exists with `kHidden` clear still draws nothing if:

- the renderer culled it (`kNotVisible`, 1 << 20, set each frame by the culler: what `Actor::ModifyAnimationUpdateData`
  38054 tests), for instance because its world bound was left somewhere else;
- its parents do not reach the scene the camera draws (a root still under an old cell's node after a cell change);
- its world position is away from the reference's (its transforms not updated);
- no geometry under it is shown (its parts removed, or every one hidden on the way down);
- a node above it is hidden;
- its fade node's `currentFade` (+0x130, what `BSFadeNode::UpdateFade` 105486 reached) is 0. `fadeAmount` (+0x100) is
  only the target, over 1.5 for an instant snap ([actor-state.md](actor-state.md), "Actor alpha").

`EngineReads::GetBody` reads each of these for both roots, with the camera's state. A report's snapshot carries it as
`player_body`, apart from the loaded actors (they leave out a player without its third-person root), and takes the
snapshot on the main thread between frames (`MainLoopTasks`), not in our update: a guest's report arrives there, on
the VM job, while the main thread can be detaching the parts the walk reads. The harness's `camera` returns it as
`player_body`; the `camera_body` verb lists what rules drawing out as `why_unseen` and what only may (displaced,
partly faded) as `suspects`.

On the duo (USSEP and Alternate Start, Bleak Falls Barrow, 2026-12-04), none of them was ever set in third person: 21
coc rounds between interiors and exteriors (most from first person, F after arriving), a party follow, 29 respawns
(17 from first person, one on a tether arrival). A visible third-person root reads: not culled, in the scene, offset
0, bound center 64 from the position (radius 82), 13 of 15 shapes shown.

The user's report came from the 4-plugin pack's playtest (2026-12-02, host crimpus), in Bleak Falls Barrow, while
travelling or after a coc. Its logs and its one report show nothing about the body; the next `/bug` taken while the
body is invisible will.

## The playtest's barrow respawn (2026-11-22, report 2026-11-22-2010-8ea)

The host died in Bleak Falls Barrow and respawned at 20:10:55; the user pressed `/bug` 60 ms later. The snapshot: third
root present, not hidden, alpha 1. The breadcrumbs: `RevivePlayer` and `Resurrect` ran on thread 548, the Papyrus VM
job (our update, `HookVMUpdate`), not the main thread 508 (`ShowFirstPersonRoot`, `MoveTo`).

`Actor::DoReset3D(true)` (40255) on the player removes every worn part from both bipeds (`RemoveAllParts`), then, outside
menu mode, rebuilds the 3D inline (`AIProcess::Update3DModel_Impl`) on the calling thread. `PlayerCharacter::Revive`
calls it from our update, so the player's parts come off and go back on while the main thread draws and updates.
Hypothesis (not yet reproduced): the race leaves the skeleton without its parts, a root that exists and is not hidden
but has nothing to draw, which a POV toggle cannot fix.
