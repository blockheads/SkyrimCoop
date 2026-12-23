# Input

How a key press becomes a player action, and how to inject one the way real input arrives
(for test scenarios: the other game must see exactly what a player's cast or swing produces).

## The path (1.6.1170, verified in IDA 2026-10-11)

| Step | ID | What |
|---|---|---|
| `Main::Update` → `BSInputDeviceManager::PollInputDevices` | 68617 | Once a frame. **We hook it** (`Code/hooks/BSInput/BSInputDeviceManager.cpp`) and skip it entirely while the game window is not in the foreground, so off-screen test games get no device input at all. |
| devices `Poll` (vfunc 2 of each of the 4 devices at `+0x60`) | | Keyboard, mouse, gamepad, virtual keyboard fill `BSInputEventQueue` (singleton 407374). |
| `ControlMap::MapUserEvents` | 68542 | Gives each queued event with an **empty** `userEvent` the user event mapped to its (device, idCode) in the active input contexts; disabled controls get "Skip", then "". Events that already carry a `userEvent` keep it. |
| `BSTEventSource<InputEvent*>::SendEvent` | 68655 | Sends the chain (`BSInputEventQueue+0x380` = head) to every sink of `BSInputDeviceManager` (singleton 402776; the event source is at offset 0). CommonLib inlines this template, so no community ID. |
| `PlayerControls::ProcessEvent_InputEvent` | 42338 | Bails while a menu, VATS, a dialogue etc. is up. For each event: `handler->CanProcess` (vfunc 1), then by type `ProcessButton` (vfunc 4) / `ProcessMouseMove` (3) / `ProcessThumbstick` (2) with `PlayerControlsData*` = `this+0x24`; held handlers also get `UpdateHeldStateActive` (vfunc 5). |
| `AttackBlockHandler::CanProcess` / `ProcessButton` | 42454 / 42421 | Accepts `UserEvents::leftAttack` (+0x40) and `rightAttack` (+0x48); also handles `forceRelease` (+0x58) and `dualAttack` (+0x50). Value 1 with held 0 is the press; value 0 with held > 0 the release. A spell in hand charges on press and is cast on release (through `ActorMagicCaster::SpellCast` 34144, which we hook as `HookSpellCast`). |
| `ReadyWeaponHandler::ProcessButton` | 42428 | Draw/sheathe toggle on press (value != 0, held == 0). |

## Layouts (AE; check CommonLibSSE-NG before trusting powerof3's)

- `InputEvent`: vtable `+0x00`, `device` `+0x08` (keyboard 0, mouse 1, gamepad 2, virtual keyboard 3;
  the engine's own synthetic events use 5), `eventType` `+0x0C` (button 0, mouse move 1, char 2,
  thumbstick 3, device connect 4), `next` `+0x10`.
- `IDEvent`: `userEvent` (`BSFixedString`) `+0x18`, `idCode` `+0x20`.
- `ButtonEvent`: `value` `+0x28`, `heldDownSecs` `+0x2C`; **size 0x30**. vtable ID 208708.
  CommonLibSSE-NG PR #347: code that assumed `sizeof(ButtonEvent) == 0x18` overwrote fields and
  crashed in `BSStringPool::Entry::release8`.
- `UserEvents` singleton 402638: `BSFixedString` members from `+0x08` (`forward`); see
  `reference/CommonLibSSE/include/RE/U/UserEvents.h`. The strings are interned, so they compare by pointer.
- `PlayerControls` singleton 400864: `PlayerControlsData` at **`+0x24`** (0x20 on SE), handlers
  `BSTArray` at `+0x58`, `readyWeaponHandler` `+0x188`, `attackBlockHandler` `+0x1B8`.

## Injecting input

What mods do (no hook needed): build a `ButtonEvent` and send it through `BSInputDeviceManager`'s
event source, so every sink sees it exactly as it would see a device event.

- [DualCastHotkey](https://github.com/Shikis01/DualCastHotkey) (`plugin.cpp`): press = `ButtonEvent::Create(kMouse,
  ue->rightAttack, button, 1.0f, 0.0f)` → `BSInputDeviceManager::SendEvent`; release = the same with
  value 0 and the measured held time. It sends no per-frame "still held" events; the handler's held
  state covers the hold.
- [KeyLogicExpansion](https://github.com/Acook1e/KeyLogicExpansion) (`src/lib/hook.cpp`): hooks
  `AttackBlockHandler::ProcessButton` and rewrites `userEvent` to `rightAttack` before calling the
  original.

Ours: `TestHarness::EngineCalls::SendKey` (the harness's `key` command) maps the key first, as the poll
does: `ControlMap::MapUserEvents` (68542, `(ControlMap* 400863, InputEvent* chainHead)`; verified in IDA
2026-10-13) with an empty `userEvent`, so menus get their own events (the map's P is
`PlacePlayerMarker`). Then `SendEvent`. The empty one is the pooled `""`, not null: for Enter and the arrows with no
user event, 52220 (`0x14095FF86`) compares the pointer with 12340's `""` and passes the key to the menu's movie only then
(read; the console took no Enter from a null one, measured on 1.7.104). Its `mouse` command does the same with a mouse button or a
`MouseMoveEvent` (vtable 236703, idCode 0xA "Cursor", deltas `mouseInputX/Y` at `+0x28/+0x2C`), which moves
the menu cursor (`MenuCursor` 403551, `cursorPosX/Y` at `+0x4/+0x8`, window pixels).
`TestHarness::EngineCalls::SendPlayerButton` (`Code/harness/TestHarness/EngineCalls.cpp`; the harness's `input` command, test builds only; `scripts/coop_test.py` press/release/tap).
What it took to drive a player like this (verified 2026-10-11):

- **A held button is sent every frame**, value 1 with the time held so far, as devices do (`TestHarness::PlayerInput::Poll`).
  Spells charge without it (the magic caster drives the charge), but a melee swing only starts from
  those updates: a press and release with nothing between does nothing.
- **Presses during an animation are ignored**, a player's too. Wait for the game, not for time:
  - draw/sheathe: graph `IsEquipping` / `IsUnequipping`. A spell reads "drawn" (weapon state 3) on the
    press itself while its animation still plays, and the flag only rises a frame later, so the
    harness waits for the plugin's per-frame count of these animations to go up, then for them to end.
    Equipping a new item with the hands up plays one too (`MagicForceEquipRight`).
  - casting again: caster state back to 0 **and** graph `IsCastingRight` false (the release
    animation, about a second).
- `MagicCaster::State` (right hand, Firebolt): 2 while charging, 3 charged (release now), 4 just
  after the release, 0.
- **A move with `SetPosition` leaves the character controller in the air** for a few frames
  (`hkpCharacterContext::currentState`, `bhkCharacterController+0x1E0+0x20`: 0 ground, 2 air). A
  draw or charge started then is cut short on landing (`MRh_SpellReady_Event` refused, then
  `SpellCast(false)` and an interrupt). The controller notices the move a frame later.

Notes for us:
- Call `SendEvent` (68655) on the main thread, outside `PollInputDevices`. It is not gated by our
  foreground check, so it works for off-screen test games.
- Allocate the event ourselves (0x30 bytes, vtable 208708). Copy `UserEvents` strings by pointer only
  if the event is never destroyed through its vtable (the destructor releases `userEvent`).
- `PlayerControls` ignores input while menus are open, the same as for a real player.
- `ActorMediator::PerformAction` (with `TESActionData`) skips all of this. It starts the animation, but
  no cast (`SpellCast` never runs) and, from our client, nothing our animation sync sees (it calls the
  original past our hook on 38949).

### Menus without a world: the main menu, the race menu (2026-10-24)

The harness's `key` and `mouse` work at the main menu (they no longer wait for the world). What a key does there is
the control map's, as in game menus:

- `ControlMap::MapUserEvents` (68542) walks the context stack (`ControlMap+0x108`, the top last; the main menu's is
  gameplay, menu mode, cursor) and drops a keyboard event when text entry is on (`+0x128`, the name box) or a gamepad
  took over (`+0x129`); `input_state` reads these. In menus W/S/A/D/E map to Up/Down/Left/Right/Accept; the arrow
  keys and Enter map to nothing, so the harness's arrows and Enter do nothing (a real keyboard's reach Flash raw).
- Typed text goes as `CharEvent`s (vtable 236705; constructor 68634 sets device 5, type 2, the character at
  `+0x18`), through the same `SendEvent`: the harness's `char`. While the name box is open Enter is unmapped:
  click its Accept.
- Vanilla message boxes take only the mouse (`move_cursor`, `click`).
- The menus' state is readable with `menu_var`, numbers or strings (`reference/plugins/skyrimui`): the main menu's
  `_root.MenuHolder.Menu_mc.MainList.selectedEntry.index` (NEW is 1) and `strCurrentState` ("MainConfirm"), the
  race menu's `_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance` `_CategoriesList`, `_SubList1` (races),
  `_SubList2` (sliders). The race menu's movie sees no cursor moves of its own, so its category arrows take a click
  only with its pointer on them: [race-menu.md](race-menu.md).

## Input while joining on Steam 1.7.104

The [two reads](../journal/1.7.104/rewrite-input.tsv) confirm the typed intercepts in
[Ui.cpp](../../../Code/hooks/Intercepts/Ui.cpp). CommonLibSSE-NG declares the input manager as a
`BSTEventSource<InputEvent*>`. Its `SendEvent` takes a pointer to a const event and calls sink slot 1.

* 68617 receives the manager in RCX and the frame delta in XMM1. It walks six device slots
  starting at +0x60. It reads the head at queue +0x558 for mapping and again at 0x140cf965c,
  copies the pointer into a local slot and passes its address to 68655 at 0x140cf966b.
  Queue cleanup follows at 0x140cf9677. The earlier queue layout above is specific to that build.
* 68655 saves the source in RDI and the address of the head in R12. At 0x140cfa7d5 it calls
  `ProcessEvent(sink, chain, source)` synchronously. A stop result ends the walk. The poller
  ignores the return register.

The [join rule](../../../Code/sync/join/rules/JoinPanel.cpp) protects an admitted guest's old
world while the host prepares the replacement. A single poll can contain both a new press and
the release of an earlier key. In this state the hook forwards the button releases together
and restores every borrowed link before the poller clears the queue. Check held controls across
a pick and cancellation in game. This read cannot establish how a third-party sink retains events.

## Taking input (the chat line)

We hook `BSTEventSource<InputEvent*>::SendEvent` (68655; verified in IDA 2026-10-13: `(source, InputEvent* const*
chain)`, each sink's `ProcessEvent` is vfunc 1 with `(sink, chain, source)`; its one caller is
`PollInputDevices`). `UiInput::Take` (`Code/plugin/Ui/UiInput.cpp`) sees every chain first:

- Chat closed: an Enter press (scan code 0x1C, or 0x9C on the numpad) while only the HUD is up opens it;
  nothing else is touched.
- Chat takes the keyboard presses, including Escape. Skyrim still receives button releases from
  that poll. The same filter applies to picker keys and guest transitions, so letting go of W
  while typing can end the walk started before Enter. A menu opening or the session ending closes chat.
  The `native-tools` scenario checks the character comes to rest and stays there after Escape.
- Text: scan code → virtual key → `ToUnicodeEx` with the thread's keyboard layout, shift from the events
  and Caps Lock from Windows, as skymp's `InputConverter` does (`reference/plugins/skymp`). No dead keys
  or IME.

The harness's injected keys (`SendKey`, `{"cmd": "key"}`) call the same function, so they go through the
hook like a keyboard's: `chat-reaches-everyone` types with them.

## Deaf to the desktop (Windows test games, 1.7.104, read in IDA 2026-11-28)

The keyboard and mouse read DirectInput in one place each:

- **Keyboard:** `BSWin32KeyboardDevice::Process` (68782) calls `BSDirectInputManager::GetDeviceData` (68678). That
  calls Acquire (`IDirectInputDevice8` slot 7), then Poll (slot 25), then `GetDeviceData` (slot 10), taking up to
  10 buffered events a poll.
- **Mouse:** `BSWin32MouseDevice::Process` (68802) calls `BSDirectInputManager::GetDeviceState` (68677), which makes
  the same Acquire and Poll calls, then `GetDeviceState` (slot 9) into a 20-byte `DIMOUSESTATE2`.
- **A failed Acquire** (above 1): both managers zero the result themselves.

A focused window still gets its device input through `PollInputDevices` (68617) above, so on Windows the visible test
games would take the user's keyboard. `harness/TestHarness/DeafDevices.cpp` hooks dinput8's own slot 9 and 10 code
when `SKYRIMCOOP_IGNORE_DEVICES=1`: the state comes back zeroed and the event count 0. The harness's `key`, `input`
and `mouse` commands never pass there: they are sent through `SendEvent` (68655, above). Linux's xdotool actions
(`key_on`, `mouse_on`) are real keys through Wine's DirectInput, so they do pass there.

Measured on the Windows duo (2026-11-28, commit 8985f4fd1) with the first version, which filtered the same two
reads in our device stubs (`DInputHook`):
- A real keypress to the focused game was dropped, and was logged with the variable off.
- `player-equipment-host` passed.

Measured under Wine on the Linux duo (2026-11-28), with the harness hook and the variable set:
- Both games logged `DeafDevices: this game ignores...`.
- `player-equipment-host` and `death-spectate-host` (dispatch input) passed.
- `input-keyboard-draw` and `input-mouse-cast` (xdotool keys) timed out on the key's effect, and passed again with
  the variable unset.

The harness hook has not yet run on Windows itself.

## The input trace (test builds)

`harness/TestHarness/InputTrace.cpp` logs each key or button press and release as the game dispatched it, one line each
into the log trail, so a failed scenario's digest shows what happened to its presses:

```
Input: keyboard 0x13 'XButton' press; menus ContainerMenu (ContainerMenu lists 5); ConsoleHotkeyManager continue,
       MenuControls continue, PlayerControls continue, a sink of skse64_1_6_1170.dll continue, BGSMoviePlayer continue
```

- It reads `BSInputDeviceManager`'s sinks (`InputEventSource`, `engine/BSInput/InputEvent.h`: the sinks array
  at `+0x00`, count at `+0x10`, lock `+0x48`, `notifying` `+0x50`; IDA 2026-10-21) once a second and wraps each sink
  class's `ProcessEvent` (vtable slot 1). `SendEvent` stops at the first sink returning 1. The production hook on
  `SendEvent` (the chat) is left alone; `Stop` puts the slots back before a hot reload.
- The sinks on 1.6.1170, in order: `ConsoleHotkeyManager`, `MenuControls`, `PlayerControls`, one of SKSE's,
  `BGSMoviePlayer`. Names from RTTI (`engine/RttiClassName.h`); another module's sink by its module.
- An item menu (container, inventory, barter, gift) drops keys while its lists slide in:
  `InventoryLists_mc.currentState` (`InventoryLists.as`) 1 or 2 shown, 3-5 sliding. Every sink passes the key on
  either way: the drop is in the menu's Flash. Seen 2026-10-21: R (Take All) at state 5 took nothing.


## A key's press and release in one frame (2026-10-29)

The harness sends each key event when its command arrives, so a scenario's release could follow its press within
the same frame (2 ms apart). Every input sink passes both on, but a menu's movie does not take such a press:
`first-time-join-breton` (now `guest-makes-character-then-joins`) lost about one Up in three in the RaceSex menu's race list (`press_until`'s "the menu takes
the press"); every press that worked was held about 16 ms. A real key is held for frames, so `tap_key` and `press_key`
now let a key go only after the game draws a frame (`held_a_frame`). One more Up later went unconfirmed while held 84 ms: the RaceSex menu takes the press at once, but the engine puts
the new race on later (it loads the body behind the fade), so `selects_race` waits for the list's highlight and then the race.
