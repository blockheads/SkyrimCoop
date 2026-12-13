#pragma once

#include <cstdint>
#include <windows.h>

namespace BSGraphics
{
struct Renderer;
struct RendererInitOSData;
} // namespace BSGraphics
struct InputEvent;

namespace Hooks
{
enum class InputRoute : uint8_t
{
    Forward,
    Overlay,
    Releases
};

// Install once before the hooks run. Skyrim can also draw and poll on its loading thread.
struct UiCallbacks
{
    bool (*requestClose)(HWND){};
    void (*prepare)(BSGraphics::RendererInitOSData&){};
    void (*created)(const BSGraphics::Renderer&){};
    void (*cursorDisplay)(){};
    void (*render)(){};
    bool (*pollDevices)(){};
    InputRoute (*takeInput)(const InputEvent*){};
};
UiCallbacks SetUiCallbacks(UiCallbacks aCallbacks) noexcept;
} // namespace Hooks
