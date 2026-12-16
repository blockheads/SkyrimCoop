# Guest effect and power timers on Steam 1.7.104

Offline disassembly of the unpacked executable, 2026-12-12. Addresses are RVAs.
See the [read journal](../journal/1.7.104/rewrite-actor-time.tsv),
[personal state](player-save-state.md) and [shared rest](rewrite-time.md).

## Seconds charged by Skyrim

- The process-list job 39069 reaches 36580. The pause byte and Main +0x16 guard
  its call to 41296 (0x659E54–0x659E6A). At 0x77B5B9–0x77B5DA the job adds
  frame seconds to the float at 0x324EA18 and resets it above 100000.
  41337 reads this clock. The setter 41338 has the same reset at 0x780ED5.
- For an ordinary zero-delta update, 38785 reads 41337 and subtracts the
  actor's last reading at +0x260 (0x6D78C6–0x6D78E6). It applies the player's
  own multiplier 44301 at 0x6D78FA and handles a backward clock at 0x6D7917.
  The same XMM6 goes to active effects (34527 at 0x6D79B8) and is subtracted
  from each power's remaining seconds (list +0x188, node +8 at 0x6D7AD9).
- 40485 adds the wait step divided by TimeScale to the clock at
  0x7495AA–0x7495BD and passes that delta explicitly to 38785 at 0x7496F8.
  A follower's `Time::Follow` uses the same units. Count a step once, even if
  the setter resets the clock. A calendar adjustment alone gives no such delta.
- 40445 passes XMM8 to both calendar advance 36291 at 0x744868 and 38785 at
  0x74489D. The map leader reports the suppressed calendar advance in hours.
  Only the accepted guest leader gets those seconds back at the shared scale.
  Followers use a queued move.

## Save boundary and limits

The host samples 41337 between frames. Admission and changed full sheets start
at that frame's sample. A practice update or repeated sheet keeps the baseline.
An ordinary save pins elapsed seconds with each guest's position, keyed by
character, account and actor life. A timer can advance without a position.
Only the copy for the save, carry or departure is aged. The cached bytes stay
at the report and an offline character stays at its departure values.

This estimates time since receipt on the shared clock. A guest's private
multiplier, loading stalls and network delay can differ. Missing or backward
samples earn no ordinary time. A known wait step can still cross a clock reset.
A trip needs an established calendar scale. A newly cast or dispelled effect
requires a guest report. Papyrus update timers and elapsed-day fields keep
their reported values. Live pause, wait and fast-travel checks remain outstanding.
