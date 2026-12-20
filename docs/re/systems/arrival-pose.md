# Whiterun copies behind their first pose

Steam 1.7.104, 2026-12-17. `Job_Actor_animation` (39054) calls `41370`. At RVA `0x7837C1`,
`41466` takes the high process handles at `ProcessLists +0x30` before `41453` is queued at
`+0x783828`. A mid-high actor cannot rely on that job. In the instrumented `guest-guard-arrest-fine`
run at 10:24:26, all 34 late copies were high (`process = 0`) at the deadline and had executed
a graph job. The earlier 09:32:55 and 09:34:23 guest logs also showed restoration before all
28 warnings.

Times below are ms from the model wait on the guest. Ticks are on the writer's clock.
The camera arrived after the host had already played several seconds of city activity.

* `1A66A` had its point at -77 and executed it at 137. At 205 the guest received the
  update that fixed the first pose target at `311271612`. From `311268707` that meant
  2905 ms to replay. At 1032 the guest had reached `311271308` without any clip wait.
* Heimskr (`1A682`) got the same point at 0, executed at 138 and received the same
  target at 205. His first subsequent clip blocked replay until 779 and his next
  until 935. At 1032 he had reached `311269124`. A clip request and the next graph job
  can each take multiple frames. Even an immediately available graph takes at most
  four updates per job (`DueInputs`, `kUpdatesPerJob = 4`).

The 33 NPCs had 2905–3844 ms from point to target. The player's copy changed graphs
and received a new point during the wait.

## Why the point was old, and what a refresh costs

`guest-guard-arrest-fine` at 10:36:54. During the guest's load there were 2945 ms between
`Game` updates. The host was already in the new area. It took Heimskr's point at 10:37:19.300,
sent it with 20 others at .328 and continued playing. The guest resumed at 10:37:22.125,
received that point at .167 and drained runs up to tick `312016604` by .391. There is no
pre-travel snapshot to replace. A peer already playing in that area still needs those runs.

An unbounded request on arrival made the host take 32 points at tick `312016683`.
Combined worker time was 11,195 microseconds from capture start through reading props,
including debug logging. The longest took 1,668 microseconds. Work overlaps on different
workers. The following frame interval was 34 ms, after 39 and 40 ms. One update at tick
`312016734` took 8,521 microseconds and broadcast 118,298 encoded point bytes to the guest
before transport overhead. The next interval was 33 ms. Spreading requests over four guest
updates delayed the last captures by about 200 ms at 10:43:29. Requests stay unthrottled
and unspread.

## Rule and derived thresholds

A hidden copy (`Copies::WaitingToShow`) requests a fresh sync point (`RequestGraphRefresh`,
rate-limited by the existing `RetryPoint` 2000 ms retry window) only when `NeedsArrivalPoint`
holds:

1. **Time span ≥ 1000 ms** (`aLatest - first >= 1000`): matches the existing one-second
   first-pose reveal window (`HoldFirstFrame` in `Copies`). Any backlog shorter than one
   second can still finish inside the reveal window without asking the host for a new capture.
2. **Queued `GraphOperation::Update` count > 4** (`kUpdatesPerJob = 4`): matches `DueInputs`'s
   existing per-job update bound. A sparse stream with at most four updates can drain in a
   single graph job, and a short burst with many events/generates has few updates.

Playback continues while the refresh request is in flight so a quiet owner that never steps
again can still finish from queued inputs. Visible copies (`!aHidden`) never request an
arrival refresh and never jump to a requested point on an active stream.

When the refreshed `NotifyGraphPoint` arrives on a hidden copy, `Animation::OnPoint` accepts
a point at the same received stream cursor only if it passes `AcceptPoint` (generation,
operation, update and monotonic tick checks), has a pending retry, and its tick is strictly
ahead of `old->played`, any pending `old->point`, and any in-flight `old->job` (so a
duplicate point never wipes in-flight clip loads or queued inputs). Nothing is applied to
a graph before `DecideReplay` confirms `frame.Due({point->tick})`.

Early clip loading before `frame.Due` was tested and proved unnecessary once the post-stall
clock pinning ([playback-clock.md](playback-clock.md)) and orphaned identical clip-reader
reuse ([animation-file-loads.md](animation-file-loads.md)) were in place: `guest-guard-arrest-fine`
passed 3/3 without early clip loading.

## One long frame after a load (2026-12-20)

`dialogue-mouse-picks-fine`, run `060231`: the host player's copy was checked as it was placed and next 1133 ms later,
past its second, before anything could build it. A probe run (`061349`) logged every frame over 100 ms on both games. The
frames that ended in the guest's five loads took 926 to 1684 ms, of which our once-per-frame work took 6 to 10 ms. The
longest frame of all took 3703 ms, ours 56 ms. Our hooks inside Skyrim's frame are not in that figure, and the 1133 ms
frame itself did not come back in the probe run.

A copy's second therefore counts the game's running time, with one frame counted for 100 ms at most (`RunFirstFrame`).

## A copy stood itself up (2026-12-20)

`FE00B880` kneels, which Skyrim counts as sneaking. In `dialogue-mouse-picks-fine` its copy was often shown past its
second, waiting for "state": the owner sneaked and the copy did not. With a probe on `ActorState::RemoveMovementFlags`
(38984), run `071308`: our write set the flag, and 7 to 11 ms later `Actor::Update` (37348, return `+0x67ADBF`) performed
the sneak action on the copy, whose handler cleared it (`0x6E26D2`). Both writes went that way.

37348 asks whether the actor has its own reason to sneak ([the upkeep table](actor-ai-and-copies.md)). A copy has none,
so the action must be refused, as it was before the rewrite. `Pairs::Action` (38949) now does (`RefusesOwnAction`).
Read in the executable, not journaled yet.
