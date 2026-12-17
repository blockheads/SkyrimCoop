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

A graph-only snapshot uses the presentation clock until the writer supplies a position
timestamp. Only real receipt time can set the origin used for sample ages. A graph
report can neither shift that origin nor pass its initial estimate to the first sample.
This also prevents the feedback loop after a genuine spike on an active connection.

On the first frame after a local gap over 1000 ms the game cannot distinguish the time
spent waiting in the local queue from time spent on the line. Apply those samples but
omit that frame from jitter history. Preserve earlier observations until the usual
three-second expiry because the gap does not invalidate measured line latency. Count
subsequent frames normally. In this run it was the graph update backlog that spanned
multiple frames. The later apparent 400+ ms movement ages came from the shifted origin.

## Clock alone

At 11:27:34 the guest had a 3547 ms gap. Its first update ended at 315058009
with playback at 315057949, a 60 ms delay. Subsequent ages included 129 and
118 ms. A later 344 ms frame produced a genuine 348 ms observation, followed by
403 ms. At 11:28:16 the last three observed ages were 56, 21 and 38 ms.

The clock change cannot drain a graph queue. All 23 late copies in that trace
were already executing updates and still had 98–258 inputs queued. Heimskr's
IdleHDRight and IdlePray had taken 474 and 219 ms before that. 10EBAF bound its
one clip in 206 ms and was still 1572 ms behind the required pose at reveal.
