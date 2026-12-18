# Party clock and sleep on Steam 1.7.104

Read in the unpacked 1.7.104 executable on 2026-12-12. See the
[read journal](../journal/1.7.104/rewrite-time.tsv). The addresses below are VAs.

## A whole party rests

- 524025 checks for a pending hide, then uses the menu at args +0x18, the number at
  [args +0x28] +0x10, and the sleep bit at menu +0x50. It calls 40414 at 0x140975329
  or 40415 at 0x140975341, sets active (+0x51), and clears the timer (+0x30).
  52489 queues a hide. The sleep path also fades out.
- 40414 sets the player's remaining seconds at +0x8F4 (0x1407413B9), applies the
  occupied furniture's spell if present (0x1407413FE–0x14074141B) and sends the
  sleep event at 0x140741471. It permits a missing bed. 40415 instead sends the
  wait event at 0x140741528 and clears the sleep selector at 0x140741541. Both
  starts have a conditional 35732 save request. Keep the existing save gates.
- 52486 steps at 0x140974FE4 when active and the timer reaches one second. It
  rounds remaining seconds **up** to slider hours at 0x14097503B and resets the
  timer when the slider changes. At zero it clears active before queuing hide
  (0x14097506E, 0x14097508D). Hiding while active calls 0x140741580 at
  0x140974E79. This is the cancel wrapper identified as 40416 in the calendar
  notes. It sets the interrupted latch and tail calls 40417 with DL = 1.
- 40485 reads the step size from 0x1420A0EE0 at 0x140749583, interrupts casting,
  advances the process clock by step / timescale, updates the calendar, world,
  sky and player's magic/regen, then subtracts from +0x8F4 or calls 40417 with
  DL = 1 (0x14074970C–0x140749725). Only the driver runs this. Followers use
  actual remaining seconds and advance just the player's effects. 40417 zeroes
  remaining seconds (0x1407415B0), has a Survival branch (0x1407415E0), and
  normally resets health and limbs for sleep and sends the sleep or wait stop
  with the interrupted latch (0x140741635–0x140741690).
- 36291 advances GameHour by seconds times TimeScale / 3600 (0x140645D98).
  The rollover is strictly above 24. The date can advance several days, yet
  midnightsPassed, the day event and rawDaysPassed advance once in this call
  (0x140645E67–0x140645EA0). Split long trip advances. Guests install the
  authoritative whole day plus hour / 24 for GameDaysPassed.
- 68245 stores the requested global rate at 0x140CE3974 (388443, CommonLibSSE-NG
  `QGlobalTimeMultiplierTarget`), and 68246 ramps the current one (388442) toward
  it each frame outside menus. While paused, +0x3A, it only updates the current value if forced.
  Otherwise it rescales the frame delta at +0x18. The player's separate rate
  is outside this call.
- 388441 is a static object's vtable pointer. Until 2026-12-18 the adapter read it
  as the requested rate when a session began: 0x41A21BB0, 20.2635 as a float. The
  first time another player's slowed clock ended (here the guest's death, 0.8 from
  `VATS::SetMagicTimeSlowdown` for 2.6 s), the game was given that as its own rate
  and ran 20 times too fast until its engine next set one. Physics steps grow with
  the rate (77850 multiplies its longest step by 388442).
- A load asks for a rate while no session is playing. Measured 2026-12-18 (save-load-gate): the
  death camera (50714) asks 0.8 through 44300. The party's load closes our input, then 44300 asks 1,
  and a second later we release the old world, which writes this game's noted rate back. The 1 was
  not noted, so both games stayed at 0.8 through every later load. `AnswerRate` now notes every request.

### A movie is unavailable

After a short opening window, a missing movie or an OK declined for a queued hide
uses 40414/40415 directly. The host calls 40485 between frames, at most once per
frame, waiting a second at the start and each time ceiling(seconds / 3600)
falls. The follower never calls 40485. The fallback owns one UI pause count until
the same native stop or a world change. It does not set Main::freezeTime. This
timing follows the read of 52486 above. Driving 40485 between frames while the
host is in dialogue still needs a live check.

## Live menus

82082 calls its stack search at 0x14116A3A2 (+0x682), before kShow and the stack
push. Adjust a new menu before its flags enter the UI counts. For a menu already
on the stack pair a changed pause bit with its corresponding count. Favorites
51538 and stats 52518 call 35406 at 0x14092CD5E and 0x1409783AF. Keep the
original answer outside play. 52510 tests the utility's thread at 0x14097729E
and sets flag 0x20 at 0x140977460. Run a live update between frames there and
for an unbuilt lock. 36581 tests the player's virtual model call at 0x140659F1A.
53112 calls 0x140CE3AB0 at 0x14099E702 when showing the local map. See
[lockpicking](lockpicking.md) for the other menu sites and [weather](weather.md)
for the region selection and override lifetime.

These are static findings. Live checks remain for Survival and modded sleep effects,
bed-specific bonuses, a follower with its menu obstructed, third-party menu movies,
map rendering and input, and rest during a load or a rapid departure.

### Who owns the menu stack

Read in 1.7.104 on December 12. ProcessMessages (82082) takes the recursive lock at UI + 0x158
at RVA 0x1169e82, before accessing the stack or the pause count. A close subtracts at 0x116a0d1,
an open adds at 0x116a559 and the unlock is at 0x116a907 or 0x116a90e. This also brackets the
insert callback at 82082 + 0x682. AdvanceMovies (82083) uses the same lock at 0x116aa44 and
releases it at 0x116ac4f or 0x116ac57. Both calls run on Job_UI. Message processing can also run
on a loading thread. The frame callback does not assume either is finished.

The frame tries this lock once before reading the stack or changing its pause count. A busy UI
defers the edit to a later frame, including a pending restore after leaving. The manual rest owns
one pause while it has no movie. The harness reports the native pause total and the number of
pausing menus under one lock. Compare these when no console command or manual rest owns a pause.
