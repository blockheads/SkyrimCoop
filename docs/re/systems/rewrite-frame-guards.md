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

After a graph change, first verify the entry's vtable against 238263. Reuse 76119 and 76117 in
that order, update the graph slot and use 76116 to clear the root. The next camera refresh
repopulates the list. This replaces the direct reference-count loop in the previous hook.

## Sound and time

The audio follow update at 0x140CCCD26 (67707) passes the node's translation at +0xA0
through slot 15 (68007). Snapshot all three coordinates before checking for non-finite data.
See [audio](audio.md) for the original mixer failure and [physics](physics.md) for 77850 and
the short-lived setting override.

The observations above are static. At integration, change from an interior to an exterior
and back, check the renderer and audio after a physics fall, and inspect resting small objects
above 60 fps. The step unit cases only prove the interval calculation.
