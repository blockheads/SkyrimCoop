# The race menu (RaceSex Menu)

How the character creator takes a race change and the mouse, read in IDA 1.7.104 (2026-11-28) and measured on the
duo. The menu's movie is `racesex_menu` (`reference/plugins/skyrimui/src/racesex_menu/RaceSexPanels.as`).

## A race change

1. The race list's highlight moves (an Up or Down): `RaceSexPanels.onNarrowListMove*` starts a 600 ms interval, then
   30 ms more (`PrepForCallCode`, the loading icon shown), then calls the engine's `ChangeRace`.
2. `RaceSexMenu::ChangeRaceCallback` (52351, read): `Actor::SwitchRace` on the player at once (the harness's identity
   race changes here), `PrecacheCharGenClear` (52381, the same call as `Game.PrecacheCharGenClear`) and
   `PrecacheCharGen` (52369, the call Engine Fixes' `disable_chargen_precache` patches) queue every head part of the
   new race and sex, and it sets `menu+0x1A3` (a reload pending).
3. `RaceSexMenu::AdvanceMovie` (52346, read): while `+0x1A3` is set it waits until all three precache arrays have
   loaded, then loads the sliders, resets the player's 3D (52391: `DoReset3D`), calls `HideLoadingIcon` and clears
   the flag. Measured: in some rounds the icon was still up when the race was on, in others the reload was done by
   the next read.

`SetRaceList` (52408, which puts the category back on Race and the highlight on the worn race) is sent only by the
menu's constructor (52344), never after a race change (read).

## The sliders at open

Read from the unpacked 1.7.104 executable's disassembly on 2026-12-20. **Not journaled: IDA closed.**

- The constructor (52344, the write at `0x140967A37`) sets `menu+0x19E`: the sliders are still to be filled. It
  clears `+0x1A0`.
- `RaceSexMenu::ProcessMessage` (52345, `0x140968010`) fills them from a kUpdate (type 0), at `0x14096868F`: when
  `+0x19E` is set, `+0x1A0` is clear and `35406(1)` is false, it calls `LoadSliders` (52409, which sends the movie
  `SetOptionSliders`) and `ResetPlayer3D` (52391), then clears `+0x19E`. The call of 35406 is at `0x1409686B0`
  (+0x6A0).
- 35406 with 1 answers whether the job manager's mode is 1, the mode of a running, unpaused game
  ([lockpicking](lockpicking.md#who-sends-kupdate-on-which-thread)). The menu pauses in Skyrim, so there the mode is
  not 1 by the first kUpdate.
- `+0x1A0` is set at `0x14096B8E1` beside a camera move and cleared by a kUpdate that carries data. What it means was
  not read. While it is set a kUpdate sets `+0x19E` again, so the sliders are filled once more after it clears.
- `AdvanceMovie` (52346) does not ask 35406: after a race or sex change (`+0x1A3`, `+0x1A4`) it fills the sliders
  on whichever thread advances the movies.

In a session the menu does not pause (time R2, `SessionFlags`), the mode stays 1, and the menu listed its races and
categories but no slider on host and guest (20261220-051121, and the host's menu read through the MCP; a game with
the plugin and no session listed 47). `dc4d621a2` kept this menu pausing. Now `Time::Menus` sends a live race menu
whose sliders are pending one kUpdate between frames, on the main thread, and the call at +0x6A0 answers false for
that update only (`LiveMenus.cpp`, `FillSliders`). The frame's jobs are not running then. It is the same step a live
lockpicking or stats menu gets. Of the menus' five calls of 35406 (`0x140906441`, `0x14092CD5E`, `0x1409686B0`,
`0x1409783AF`, `0x14099D02D`), this was the one left with Skyrim's answer besides the last, which was not read.

## The mouse

- Every input event goes to each handler registered with `MenuControls`, in registration order
  (`MenuControls::ProcessEvent` 52200, read), that is enabled (`+0xC`; skipped while `UI.modal` +0x17C is set and its
  `+0xD` is clear) and whose `CanProcess` takes it. The last handler's result says whether the event was taken; an event none took goes on to
  "Top Menu" as a GFx event (a mouse move at `MenuCursor`'s place).
- The Cursor Menu registers a handler while shown (51496); its `ProcessMouseMove` (51498, read) moves `MenuCursor`
  (its update 82539), sends the move to the Cursor Menu's own movie ("Cursor Menu", `InterfaceStrings`+0xB8) and returns 1.
- The race menu registers its handler when it opens (constructor 52344). Its `CanProcess` (52384) takes every mouse
  move unless the gamepad is in use, and its `ProcessMouseMove` (52387) turns the player's head while dragging and
  always returns 1 (read). Its `ProcessButton` (52386) only tracks that drag and returns 0.
- A click is `ClickHandler::ProcessButton` (52243, read): a GFx mouse down or up carrying `MenuCursor`'s position,
  queued to "Top Menu" (`SendScaleformEvent` 82182).

So no mouse move reaches the race menu's movie through `MenuControls`. Its pointer (`_root._xmouse`, `_ymouse`,
readable with the harness's `menu_var`) still followed the cursor most times on the duo; which path brings it there
is not read (not `IMenu::AdvanceMovie` 82307, read).

Measured on the duo, it can stay where the last click was while the cursor moves on: in one of four rounds of
the same steps (back to Race with the previous arrow, a race change, then the next arrow), the pointer stayed on the
back arrow (257, 36) while the cursor sat 0.16 s on the next arrow (782, 36); what decides it is not known. A press
away from the pointer only brings it (measured in that reproduction; inferred for the original Body timeouts, which
did not recur in nine rounds before the fix): the CLIK arrow under the cursor gets no `onPress` (its `state` stays "up" or "out", measured), and the release
only rolls it "over" (`Button.as`: `handleMousePress` sets "down" and takes focus, `handleMouseRelease` fires the
click). The press goes to whatever was under the old pointer, which then holds the focus: the race list's next key
press was lost that way (measured). A second click lands. A press held 30 frames was lost the same way, so holding
the button does not help.

The harness clicks the category arrows with `clicks_race_tab`: press, wait for the movie's pointer on the arrow, read
the arrow's CLIK `state`, release; when the press only brought the pointer ("down" not reached) or did not even do that
(once, 2026-12-30: the pointer stayed at 0, 0 for 5 s), it clicks again, three times at most. Scenario `race-menu-tab-after-race-change`; fast test `RaceTab`
(`scripts/coop_harness/test_commands.py`).
