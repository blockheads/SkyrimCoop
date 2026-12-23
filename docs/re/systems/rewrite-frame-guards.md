# Frame guards on Steam 1.7.104

These guards run from startup, including in a solo world. The intercepts forward to
`Code/adapters/World/FrameGuards.cpp`. To bisect them as a group, disable `FrameGuards`.

## Portal rooms

[The original renderer failure](../crashes/2026-10-11-qasmoke-exit-portal-graph.md) can happen
between Update and Draw in a single frame. In 106385 (0x141511980), changing the graph replaces
ShadowSceneNode+0x228. Main::Update reads the current accumulating culler through 415022 before
calling 13408 at 0x140659241. The latter uses culler+0x30190, clears visibility (76119), then
releases the previous rooms (76117). This second routine decrements the retained room references,
resets the count at +0x28, and retains the allocation. 76118 fills the list. 76116 owns the
strong assignment of the root room at +0x30. 76115 destroys the entry itself.

Five direct callers of 106385 exist at 0x1401A2C1C (13316), 0x1401A3118 (13317),
0x1402BD030 (18976), 0x1402CB0FD (19170) and 0x14030FA43 (20515). This includes teardown
during unload and destruction. The call sites do not prove a single calling thread.

Check at Draw instead. The Update path calls 36555, then 36558 invokes 36559 at 0x140656E2D
with Main, a 32-bit render argument and a flag in R8B. The culling job is queued later in
36559 at 0x140656FAF. Before entering Draw, verify the camera entry's vtable against 238263
and compare the graph that 13408 recorded with the current one. The latter is read exactly as
at 0x1401A9824, from the first scene node at 390951 and its +0x228 slot. Only if it changed,
call 76119 and 76117 in order, then 76120 to assign the graph and release the old root. Never
dereference the previous graph. This avoids touching the camera on an arbitrary cell thread.

The mode and menu arguments do not select a different portal graph. 36555 passes 14 at
0x140656834 and 0 at 0x140656A78. 36557 passes 14 at 0x140656CC8. The third argument of
36559 comes from the Main Menu query at 0x140656E1F (InterfaceStrings+0xA8). Draw uses it
for a player visibility decision. Before either the map query at 0x1406571D2 or the use of
the mode at 0x1406578D1, Draw sets each culler's camera to world root+0x128 at 0x140656F0B.
It queues the same 36643 job in all these cases. That job reads culler+0x30190 at 0x14065E679,
the scene's graph at 0x14065EA64, and checks its pointer and generation via 76144. A mismatch
can clear visibility and the old root while leaving the room list intact. That is the list the
guard releases before the job starts. Skipping it on a menu transition would expose the same
stale-room path. The map and loading screens still need a live transition check.

This comparison depends on the old and new graph having distinct addresses. Reuse of the
same address before the next camera refresh is a residual risk to check in rapid interior
changes. There is no assertion here that a loader can safely change a graph during a draw.

## Sound and time

The audio follow update at 0x140CCCD26 (67707) passes the node's translation at +0xA0
through slot 15 (68007). 67746 on BSAudioManagerThread calls 67727 at 0x140CD109C. It calls
67707 at 0x140CCF860. Snapshot all three coordinates before checking for non-finite data.
The audio, frame step and draw intercepts bypass the per-call crash recorder. See
[audio](audio.md) for the mixer failure and [physics](physics.md) for all the step readers.

The observations above are static. At integration, change from an interior to an exterior
and back, check the renderer and audio after a physics fall, and inspect resting small objects
above 60 fps. The step unit cases only prove the interval calculation.

## Idles that wait to replay

20122 walks an actor's list of replay delays in the animation job, while the clip file job can add to it under the
actor's `animationLock`. The guard takes that lock around the walk
([the host crash](../crashes/2026-12-23-idle-replay-list-race.md)). It has no fast test: the fake has no engine jobs.
