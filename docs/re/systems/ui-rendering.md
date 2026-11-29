# UI rendering: where our UI draws (1.7.104, read in IDA 2026-11-29)

Our RmlUi documents (`Code/plugin/Ui`) draw into whatever render target is bound when `UiService::Render` runs.
By default that is at the end of the frame, in `BSGraphics::Renderer::End`'s `StopTimer` call (77246 +9), after
every Scaleform menu. That put the join panel over Skyrim's mouse cursor.

## The engine's menu draw

- `UI::RenderMenus` (0x14116AC80) runs once a frame while UI+0x1C0 is set. It binds the UI's render targets and
  walks `menuStack` (UI+0x110, count at +0x120). It starts at the top and goes back to the topmost menu with flag
  0x200, then calls `PostDisplay` (vtable +0x30) on each menu from there up to the top, in stack order. The stack
  is kept in depth order.
- `IMenu::PostDisplay` (33632, slot 6) only calls `uiMovie->Display()` (GFxMovieView +0x130).
- `CursorMenu` keeps that base slot. Its depth priority is 20, the highest, so its movie draws last.
- `UI::PreDisplayMenus` (0x14116B080) calls `PreDisplay` (+0x38) on menus with flag 0x1000
  (kRendersOffscreenTargets).

## What we do

`CursorMenu`'s vtable (215246) slot 6 is patched (`BSGraphicsRenderer.cpp`). Before the cursor's movie draws,
`RenderSystemD3D11::OnCursorDisplay` draws our UI. This puts it above every other menu and under the cursor. That
frame's end-of-frame draw is then skipped. Without a Cursor Menu up (gameplay, the HUD, the chat), the UI still
draws at the end of the frame. ImGui's debug views always draw at the end of the frame, on top.

PhotoMode does the same on `HUDMenu`'s slot 6 (`reference/plugins/PhotoMode/src/ImGui/Renderer.cpp`).
