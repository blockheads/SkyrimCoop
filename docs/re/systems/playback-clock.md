# Loading screen delay and graph time

Steam 1.7.104, guest-guard-arrest-fine, 2026-12-17 10:58:13. The guest stopped
updating for 2935 ms during travel to Whiterun. Its first frame drained a movement
sample for 1A66A that was 2896 ms old. That put the whole party at the 400 ms
playback delay cap. The next three frames saw ages of 60, 115 and 79 ms.

At 10:58:43.223, a graph **run** for 1A67B had writer tick 313297451. The last
playback tick was 313297040. Treating that delayed tick as the local receipt put
the writer 411 ms ahead, beyond ObserveStamp's 400 ms bound. The origin changed
from 313294317/313294240 to 313297040/313297451. The same frame then measured a
movement sample at 438 ms. Removing the 411 ms mapping error leaves 27 ms. The
refreshed graph point only arrived at 43.296. A point can trigger it too. At 43.296
the host player had a point at tick 313297517 against playback tick 313297112.
At 54.646 the player's sample still measured 434 ms, including that 405 ms offset.
This outlasted the three-second window because every new movement sample renewed it.

A graph-only snapshot uses the presentation clock until the writer supplies a live
movement sample. Only movement receipts can set the origin used for sample ages. A graph
report can neither shift that origin nor pass its initial estimate to the first sample.
This also prevents the feedback loop after a genuine spike on an active connection.

On the first frame after a local gap over 1000 ms the game cannot distinguish the time
spent waiting in the local queue from time spent on the line. Apply those samples but
omit that frame from jitter history. Preserve earlier observations until the usual
three-second expiry because the gap does not invalidate measured line latency. Count
subsequent frames normally. In this run it was the graph update backlog that spanned
multiple frames. The later apparent 400+ ms movement ages came from the shifted origin.

## A stationary actor

A NotifyMotionState can inherit the actor's last position. The time since that actor
moved can be much longer than the time since the owner sent the next idle. Using a
ten-second-old state as the graph origin delayed that idle by ten seconds when no
movement sample followed. The arrival clock test covers 20, 300, 2000, 10000 and
60000 ms of inactivity at both equal and offset clock epochs.

Until a live sample arrives, movement and graph each keep their own estimate.
If the first graph point is already due on the position timeline, use that estimate
to preserve elapsed time. The horse handoff test has a position at 800 received
at 1150, followed by the same graph tick at presentation time 1306. Starting
at 1306 would postpone the owner's next point at 850 until 1356, past the
handoff at 1338. If the first point would instead wait on a stale position,
start the graph estimate from presentation time.
Motion::OnNotice stores point.tick once in local time. PlaceOnReceipt decides whether
to place it immediately from the writer and resting state. A graph update cannot
change either decision. A subsequent stop from the same writer uses the motion
timeline, and a different writer has a separate clock. The first live sample uses
ObserveStamp to correct a stale motion estimate and establishes the common timeline.

## First measurement before separating inherited positions

At 11:27:34 the guest had a 3547 ms gap. Its first update ended at 315058009
with playback at 315057949, a 60 ms delay. Subsequent ages included 129 and
118 ms. A later 344 ms frame produced a genuine 348 ms observation, followed by
403 ms. At 11:28:16 the last three observed ages were 56, 21 and 38 ms.

The clock change cannot drain a graph queue. All 23 late copies in that trace
were already executing updates and still had 98–258 inputs queued. Heimskr's
IdleHDRight and IdlePray had taken 474 and 219 ms before that. 10EBAF bound its
one clip in 206 ms and was still 1572 ms behind the required pose at reveal.

## Clock alone with the stationary actor correction

At 11:45:37 a 2437 ms gap ended at 316137443 with playback at 316137383.
All 17 late copies were replaying queued updates, with 76–216 inputs left,
no pending clip tickets and no initial point still awaiting execution.
Heimskr had spent 422 ms and 114 ms loading two clips and was 1970 ms behind
the required pose. 10EBAF spent 60 ms on one clip and was 173 ms behind.
The three uninstrumented runs had 14, 20 and 8 late copies. The graph backlog
survives correcting both the playback delay and the inherited position.

## Stale samples drained after a loading screen

At 11:51:14, with hidden-copy refresh and orphan clip reuse active, `guest-guard-arrest-fine`
still had 16 late copies. The guest had a 2203 ms loading gap ending at tick `316473828`.
All 16 late copies had stale per-actor `movement` origins (+455 to +2278 ms), while all
16 copies that revealed on time had origins within the 400 ms identity window (the host
player `100000001` already had +26 ms from before travel, and walking NPCs such as `1A676`
had +48 ms on the first frame after the gap).

Fifteen late copies (`1A66A`..`38258`) received a queued pre-rest `NotifyActorSample`
(`RecordMovement` emits one identical sample before `MotionChange::Rest`) on the post-stall
drain frame `316473828`. `PlaybackClock::Observe` skipped jitter recording on `PlaybackGap`,
but still marked `WriterClock::sampled = true` from the stale packet. Once the actor rested,
no further movement sample arrived to rebase `movement`, so `WriterClock::Graph` ignored
fresh 60 Hz graph updates and `DecideReplay` held the refreshed point in `ReplayStep::Wait`
for 1.4–2.3 s. Guard `3706A` similarly settled at +455 ms (`316474094/316473639`) from the
reliable backlog three frames later.

Every actor written by the same `PlayerId` shares that game's single monotonic clock.
`PlaybackClock` now keeps one live origin per writer (`m_writers`), updated only by live
non-gap movement samples (`aSample && !PlaybackGap`) via `ObserveStamp`. Old snapshots and
post-stall drains stay per actor until a live sample establishes the writer's clock, and a
stall-drained sample never sets `sampled = true`.

On two machines with different clock epochs, a first live sample that arrived 150–390 ms
late could pin the shared writer origin up to 400 ms late for the rest of the session when
`ObserveStamp` required a >400 ms overshoot before rebasing. `ObserveStamp` now moves the
origin whenever `mapped > aReceipt` (smallest latency seen is the truth). `Motion::Track::Append`
preserves the current rendered `Target(aTick)` into `predicted` before clearing queued points
on a tightened timestamp so copies blend smoothly forward without stepping back, and
`Bodies::OnNotice` keeps queued body samples strictly increasing in local time. Graph inputs
stay ordered in writer ticks and never skip or repeat when the origin tightens.

## Held items (measured 2026-12-20)

In the mixed push run (`20261220-135131`, drop_on_pile) the host's copy of a bucket the guest grabbed sat at
rest, then moved 23.5 units in one frame and followed about 50 ms behind. Two causes:

- The holding game may only send a held pose once the host has granted the grip (`NextSample`). During the
  grant's round trip (about 50 ms) its hand had already lifted the bucket twice, and those poses were never sent.
- The copy placed each newest pose as it arrived, so the first one jumped from rest, and any late or lost pose
  became a hop too.

Now:

- A held pose's tick is the writer's frame time in milliseconds, the clock of its body samples:
  `NextSample` gives `max(last + 1, now)`. A grant resets the grip's tick to 0 (`HostInventory::ClearPose`),
  and a new grip has a new action, so ticks stay ordered within one grip and need no other field.
- From its grab press, the holding game keeps its hand's poses for that claim (`EarlyHold`, at most 64,
  a second's frames). A refusal of that very press (`RefusesEarly`: object and claim number), a release or a
  new claim drops them, and so does a world switch (a new `Live`). On the grant it sends them in order under
  the granted action, ahead of the live ones. `SendMotion` sends every pose of a drain in tick order.
- A hand that moves after a still spell first sends its last pose again at the previous frame (`StillUntil`).
  Otherwise the copy blends the start of the motion from the last refresh, up to 250 ms earlier.
- The copy's record (`InventoryView::objects`) keeps the newest pose and the reliable rest. It maps each pose
  onto the writer's clock (`PlaybackClock::Observe` with `aSample = false`: an early pose is late by design and
  must not slow that writer's other copies; with no writer origin yet, the item's own origin is set by its
  first pose). In `PublishFrame`, after the clock advances, it shows the pose between the two around the
  presentation tick (`ShowHeld`) in `InventoryView::held`, at most 64 points a hold. Inventory places that
  pose as held, and Bodies supports it (`SupportHold`).
- On a release of the same grip, the rest becomes the last point. The copy stays held through the played
  steps, then places the record's rest once as a free body. A forced drop (a fresh action) or a new grip ends
  the playback at once.
- Nothing places the record's pose while a hold still has unplayed points, so a release that arrives before
  the first pose is due cannot put the item at its rest and then rewind. A released tail ends at its rest or
  500 ms after the release arrives (the `ReleasedAway` watch), so a writer time far ahead cannot keep the
  copy held.
Limit: the clock never rewinds. If a grant takes longer than the copy's playback delay (at least 60 ms),
the earliest poses are already behind the presentation tick when they arrive, and the copy starts partway
along: one step covering the hand's motion during the excess.
