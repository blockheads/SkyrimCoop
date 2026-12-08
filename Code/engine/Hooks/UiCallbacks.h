#pragma once

struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): a COM interface, as Windows declares it
struct InputEvent;

// The plugin's in-game UI as our frame and input hooks drive it (BSGraphicsRenderer.cpp, BSInputDeviceManager.cpp):
// set at start-up, before any hook is installed (Plugin::InstallHooks). Unset, the hooks draw and take nothing.
namespace UiCallbacks
{
struct Callbacks
{
    // The game made its device, or a swapped-in plugin found it made (aArrangeWindows: tile the test games' windows).
    // False while the plugin has no renderer.
    bool (*AttachRenderer)(IDXGISwapChain* apSwapChain, bool aArrangeWindows) = nullptr;
    void (*Render)() = nullptr;
    // The Cursor Menu is about to draw: the UI goes under it, and not again this frame.
    void (*CursorDisplay)() = nullptr;
    // One frame's input chain: true when the UI took it (the game then gets none of it).
    bool (*TakeInput)(const InputEvent* apChain) = nullptr;
};

void Set(const Callbacks& acCallbacks) noexcept;
[[nodiscard]] const Callbacks& Get() noexcept;
} // namespace UiCallbacks
