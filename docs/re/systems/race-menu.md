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
the arrow's CLIK `state`, release; when the press only brought the pointer ("down" not reached), it clicks once more
and fails if that press is not taken either. Scenario `race-menu-tab-after-race-change`; fast test `RaceTab`
(`scripts/test_coop_harness.py`).
