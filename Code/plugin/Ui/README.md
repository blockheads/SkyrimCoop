# In-game UI and native workbench

RmlUi 6.2 draws the documents in `assets/`. The game uses `UiRenderer` (D3D11); `UiWorkbench`
loads the same files on Linux with fixtures and the stock GLFW/GL3 backend. No Skyrim is needed.

| Location | Responsibility |
|---|---|
| `Code/ui_models` / `UiModels` | Engine-free models, shared player colors, party activity/fade policy and RmlUi bindings |
| `UiSnapshot.h` | Plain values for the plugin, input callbacks and UI |
| `UiService` | Published view, intent queue, document bindings, party order and chat expiry |
| `UiInput` | Input capture, chat editing, picker keys, mouse buttons and spectator controls |
| `assets/join.rml`, `join.rcss` | Monochrome connection box, loading bar and refusal/end details |
| `assets/chat.rml`, `chat.rcss` | Compact transparent chat: AOL-style text and individually colored names |
| `assets/party.rml`, `party.rcss` | RCT-style health faces next to player names and levels |
| `assets/moods` | Seven downloaded guest mood PNGs, a new dead skull, sources and generation prompt |
| `assets/death.rml`, `death.rcss` | The spectating banner, and the soft leash's warning band with its countdown (`leash_seconds`) |
| `assets/aol-text.rcss` | 17dp chat typography and readable shadow |
| `assets/fonts` | Oswald and Liberation Sans (regular, bold, bold italic), with their licenses |
| `Code/ui_workbench` | Fixtures, native input, asset reload, PNG loading, screenshot/check modes |

## Running

```bash
scripts/check-ui.sh             # build + smoke checks at 720p, 1080p, 1440p
scripts/check-ui.sh --no-build  # assets-only iteration
scripts/check-ui.sh --shots     # also write review PNGs to build/ui-previews
scripts/xmake-linux.sh build -j8 UiWorkbench
build/linux/x86_64/debug/UiWorkbench
build/linux/x86_64/debug/UiWorkbench --fixture chat-open
build/linux/x86_64/debug/UiWorkbench --fixture party-mood-dead
build/linux/x86_64/debug/UiWorkbench --shot join-receiving-world build/connecting.png
build/linux/x86_64/debug/UiWorkbench --shot chat-open build/chat.png --size 1280x720
build/linux/x86_64/debug/UiWorkbench --check
```

F6/F7 select the next/previous JSON fixture; F5 reloads; F9 cycles 1080p, 720p and 1440p.
The title names the selected fixture. Changes under `assets/` reload within one second and restore
that fixture's data. `SKYRIMCOOP_UI_DIR` overrides the assets path; otherwise the binary uses the
checkout recorded at build time. Both wrappers select this checkout explicitly for worktree builds.

Sizes are in dp, with density `framebuffer height / 1080` in both the game and workbench.
Screenshot/check modes start a private Xvfb display, use software GL and freeze animation time;
install Xvfb and a Mesa OpenGL runtime. They do not need a desktop. `--shot` accepts a fixture name,
JSON filename or path. Its output parent must exist. Missing assets, malformed fixtures, render
errors and PNG write failures return nonzero. RmlUi warnings also fail `--check`.

The gate (`scripts/check.sh`) builds the workbench and checks every document with every fixture.
It checks Copy/Back, document reload, removal of manual connection controls and live health-to-image
binding at every threshold, including zero and unavailable health. The eight `party-mood-*` fixtures
show the complete health scale. Other fixtures cover party sizes, low/absent health, open/closed chat,
connection steps and every refusal/end reason.
Presentation checks also cover distinct/stable colors, matching party/chat colors after roster changes,
activity expiry/fading, health jitter, death/revival, native-HUD suppression, queued activity and disconnect.
`party-hidden`, `party-fading` and `party-last-left` are static inspection fixtures. Other party fixtures
stay visible for inspection; the game runs the activity clock, and `--check` tests it with synthetic time.

## Presentation

The connection overlay is a simple black box with a thin white border and the same 17dp Liberation
Sans text already used by chat, with bold error headings. It uses the existing bundled fonts.
Hyphen-prefixed details and bracketed Copy/Back buttons give it an ASCII-like presentation.
There is no title bar, shell prompt, command text or cursor. An activity bar shows unknown progress,
and a measured bar/percentage shows known progress. Refusals/end states show a bold heading and
details; Copy retains the reason code. Buttons invert to black-on-white on hover/focus. Only the
box has a backdrop; the game outside it stays visible.
Idle says “Waiting for a Steam invite.” There is no address form, marketing copy, step rail or
manual Join/Host action in this panel. The UI follows state supplied by the session; it performs no
Steam or network work. Character creation is owned by the game: the old creation fixture is removed
and the overlay is suppressed during the bundled `creating_character` flow.

Chat uses a 500dp-wide transparent text area, with no title bar, beveled frame, message background,
Send visual or extra hints. Names are bold and individually colored; normal text
is light and shadowed so it stays readable over the game. `aol-text.rcss` defines chat's typography.
Chat uses 1.1 line height with no extra line gap and a 4dp entry gap to keep it short.
Chat shows six recent lines while closed and twelve while open. Enter opens the line or submits it.
Escape cancels. Typing follows the keyboard layout and Backspace removes a UTF-8 character.
`OnlineHost:` labels system lines. The plugin supplies history and handles submitted lines, including
commands. The UI displays only the supplied lines, with their original receipt times.

## Player colors and party visibility

One `PlayerColors` registry supplies both party rows and chat lines. Each display name keeps its color
through message expiry, roster reordering, departures/rejoins and document reload. A bright palette
avoids duplicate assignments; longer sessions generate additional light colors. `OnlineHost` stays
neutral gray. The protocol identifies chat authors by display name, so identical display names share
a color. Levels remain gold, and unavailable characters remain dimmed.

The party panel shows for eight seconds after someone joins/leaves, dies/revives, becomes available,
or their health changes, then fades out over 400ms. A 0.1%-of-max-health threshold accumulates changes
against the previous significant sample to ignore float jitter; death/revival always trigger, even
below that threshold. Steady low health, level updates and row reordering do not keep the panel awake.
Chat announces arrivals, departures and deaths. Disconnect clears activity.

The plugin supplies `hudVisible` from `Ui::HudVisibility::AllowsParty()` in `Code/ui_models/HudVisibility.h`.
The observations include the menu-system flag, HUD and blocking menus, and the HUD root and clip visibility.
`HUDMenu.ShowElements` controls the health clip's `_visible` from HUD modes. Its full-health fade happens
inside that clip. This lets another player's health wake the party panel when the local player is healthy.
See the [HUD mode implementation](https://github.com/Mardoxx/skyrimui/blob/master/src/hudmenu/HUDMenu.as).
A replacement HUD missing those clips falls back to engine/menu visibility. Activity while the HUD
is hidden is shown when it returns; merely opening a menu does not wake an inactive panel.

`PartyModel.Visible` and `Opacity` bind as `visible` and `opacity`. Party and chat rows expose `color`.
The workbench checks timing and bindings. Suppression through Skyrim's HUD still needs in-game
validation after integration.

## Health faces

`Member.Health` is still the game's normalized health, with -1 for an absent character. Its derived
`face` binding chooses a PNG; no new game service state is needed. Names and levels remain text.
Levels are bright gold (`#ffd700`); Loading stays gray.

| Health | Face |
|---|---|
| 90–100% | Very Happy |
| 75–<90% | Really Happy |
| 60–<75% | Happy |
| 45–<60% | Neutral |
| 30–<45% | Sad |
| 15–<30% | Tired |
| >0–<15% | Very Tired |
| 0% | Dead skull |
| unavailable | Dim neutral face, “Loading” |

This is a health scale, not a separate mood/tiredness statistic. The seven downloaded PNGs are
unchanged; see [their provenance](assets/moods/README.md). The skull is a new transparent imagegen
asset with a bare cranium, hollow sockets and a distinct toothy jaw. It draws at 48 by 50dp, centered
in the living faces' 54 by 50dp space, with the name column kept aligned. Its exact prompt is
[saved beside it](assets/moods/dead-prompt.txt). No health bar is drawn.

## Join presentation contract

`Ui::JoinModel` binds the `join` model. Keep model objects in stable storage while bound documents
use them. Bind once per context; dirty changed fields using `Handle`, or `Handle.DirtyAllVariables()`.
Document reload keeps the bound models alive. The library depends only on RmlUi and the standard library.

| Field / binding | Meaning |
|---|---|
| `Visible` / `visible` | Show the connection box; default false |
| `State` / `state` | idle, connecting, checking, receiving_world, choosing_character, creating_character, loading, reconnecting, joined, hosting, refused, ended |
| `Step` / `step` | Current stage 0..6; retained as state data, no numbered stage list is drawn |
| `Completed` / `completed` | Count of completed stages 0..6; retained for the session producer |
| `Progress` / `progress` | Measured transfer fraction 0..1; -1 uses an activity bar, with no invented percentage |
| `Address` / `address` | Retained for source compatibility; no manual address input is drawn |
| `Reason` / `reason` | Stable refusal/end code supplied by the session and included in copied details |
| `Message` / `message` | Final status or refusal sentence supplied by the plugin |
| `Details` / `details` | Ordered plain-text error/difference lines |
| `Characters` / `characters` | Numbered rows in the order supplied by the plugin |
| `Selected` / `selected` | Local highlight shared by keyboard and pointer |
| `Handle` | RmlUi dirty notifications |

The join preview handles the Copy and Back example actions. Copy includes the stable reason,
message and every detail. Back restores the waiting-for-invite preview. It does not run a session.
Existing stage/refusal fixtures remain useful for exercising status text and loading/error states.

## Preview limits and game hookup

WorkbenchRenderer uses the same default no-ops as the game's renderer for clip masks, layers,
filters, saved layers/masks and box-shadow, and accepts the same linear/radial/conic gradient families
(up to 16 stops). Avoid styling with those omitted features.

The workbench now loads PNGs through stb_image with premultiplied RGBA, so the same mood PNGs work
in the game through WIC. The stock loader remains available for uncompressed 24/32-bit TGA. JPEG,
BMP and other WIC codecs are still game-only. GL3/D3D11 rasterization, texture filtering and FreeType
platform hinting can differ slightly. Workbench MSAA is off; Skyrim owns its render target. The
preview has a flat background; Skyrim supplies its actual world/menu background. Screenshot time
is frozen; normal interactive and game clocks run normally. Fonts and image files reload as assets.

## Plugin interface

Build `UiService.cpp`, `UiInput.cpp` and `UiRenderer.cpp` with the plugin and link `UiModels`.
Keep one `UiService` alive until input and draw callbacks have stopped. Its RmlUi context uses
`Data/SKSE/Plugins/SkyrimCoop/ui` or `SKYRIMCOOP_UI_DIR`.

1. On the serial update, call `Publish(Ui::Snapshot)` with a complete view. The UI pins one immutable
   version per draw. All native observations belong on the plugin side.
   - Supply the other players in `party`, with health in 0..1 or -1 while absent. Set `connected`
     for party activity and chat. Set `onlyHudOpen` when gameplay owns the keyboard. This differs
     from `hudVisible`, which controls party visibility.
   - Keep the last twelve `chat` entries oldest first, including the original steady-clock `at`.
     The UI expires closed lines after ten seconds. The producer owns any longer history.
   - Supply the join panel's visibility, state, progress, final wording and ordered choice labels.
     Provide `cursor` in back-buffer pixels only while the menu pointer is up. Supply the death
     banner, leash countdown and `spectating` flag separately.
   - Change `revision` when the session, actionable panel or choice list is replaced, even if
     replacement choices have identical labels. Keep it stable during ordinary frame updates.
2. For each input chain, pass the keyboard and mouse buttons in order to `TakeInput`. Each
   `Ui::Button` has a device, DirectInput code and press/release flags. Include held buttons with
   both flags false. Pass an empty span for chains without buttons. A true result consumes the
   entire chain so typing also blocks movement and actions.
3. Serialize `Create(swapChain)`, `Render()` and any explicit `Reload()`. Render once per frame
   [under the menu cursor or at frame end](../../../docs/re/systems/ui-rendering.md), including
   [loading frames](../../../docs/re/systems/main-loop-and-papyrus-vm.md). Drawing handles
   hit testing, scrolling and Copy. It never calls back into gameplay.
4. On the serial update, call `Drain()`. Check each intent against the current revision and
   allowed actions before applying it, including after an earlier intent changed the session.

| Intent | Plugin input |
|---|---|
| `Ui::SubmitChat` | Raw `text`, including slash commands. The plugin routes commands, help and ordinary chat. |
| `Ui::PickCharacter` | Zero-based `row` in the published choice list. Keys 1–9, arrows and Enter, or a click select a row. |
| `Ui::Back` | Back or Escape. The plugin decides whether to withdraw or dismiss a notice. |
| `Ui::CycleSpectator` | `direction` of +1 for right arrow or left click, -1 for left arrow or right click. |

## Character picker

The session owns which characters are offered and what happens after choosing or backing out.
For `choosing_character`, pass each `Choice.name` as the full display label, including the level
from the [entry preview](../../../docs/requirements/features/session.md). `Choice.source` is the second
line. The UI numbers the rows in order. Hover and Up/Down share one highlight. Arrow keys scroll
long lists, so Enter works past the ninth row. Hide the panel while Skyrim runs its native creator.

## Checks

`scripts/check-ui.sh` builds the native workbench and checks every party/chat/join fixture at 720p,
1080p and 1440p. It uses private Xvfb displays and never starts, deploys, connects to, or stops Skyrim.
Checks cover asset loading, RmlUi warnings, Copy/Back and reload, health-face bindings, stable player
colors, party activity/fade timing, and native HUD visibility policy. Logs are in `build/check-ui`;
`--no-build` skips compilation and `--shots` writes review PNGs to `build/ui-previews`.

The normal `scripts/check.sh` also runs the workbench checks at its default viewport and builds the
Windows plugin. Native HUD/renderer behavior and the session's Steam join/character flow still need
Skyrim validation when game testing is available.
