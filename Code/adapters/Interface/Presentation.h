#pragma once

#include <cstdint>
#include <optional>
#include <windows.h>

namespace BSGraphics
{
struct Renderer;
struct RendererInitOSData;
} // namespace BSGraphics
struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): Windows COM interface
struct InputEvent;

namespace Coop::Native::Presentation
{
void Prepare(BSGraphics::RendererInitOSData& aOS) noexcept;

struct Window
{
    HWND handle{};
    IDXGISwapChain* chain{}; // Borrowed during renderer creation or plugin attachment.
};

[[nodiscard]] Window Created(const BSGraphics::Renderer& acRenderer) noexcept;
[[nodiscard]] Window ExistingWindow() noexcept;
[[nodiscard]] bool PollDevices(HWND aGameWindow) noexcept;
[[nodiscard]] bool RequestClose(HWND aGameWindow, HWND aClosing) noexcept;

struct Button
{
    bool mouse;
    uint32_t code;
    bool press, release;
};

// Advance the borrowed input chain to the next keyboard or mouse button.
[[nodiscard]] std::optional<Button> NextButton(const InputEvent*& apEvent) noexcept;

struct Cursor
{
    int x, y;
};

struct Menus
{
    bool menuSystemVisible{}, hudOpen{}, movieReady{}, blockingMenu{}, blocksJoin{}, onlyHudOpen{};
    std::optional<bool> rootVisible, hudClipVisible, healthClipVisible;
    std::optional<Cursor> cursor;
};

// Main loop between frames. No menu, movie or managed Scaleform value escapes this call.
[[nodiscard]] Menus ReadMenus(bool aReadCursor) noexcept;
} // namespace Coop::Native::Presentation
