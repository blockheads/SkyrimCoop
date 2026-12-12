#pragma once

#include <windows.h>

namespace BSGraphics
{
struct Renderer;
struct RendererInitOSData;
} // namespace BSGraphics
struct InputEvent;

namespace Hooks
{
// Install once before the hooks run. Skyrim can also draw and poll on its loading thread.
struct UiCallbacks
{
    bool (*requestClose)(HWND){};
    void (*prepare)(BSGraphics::RendererInitOSData&){};
    void (*created)(const BSGraphics::Renderer&){};
    void (*cursorDisplay)(){};
    void (*render)(){};
    bool (*pollDevices)(){};
    bool (*takeInput)(const InputEvent*){};
};
void SetUiCallbacks(UiCallbacks aCallbacks) noexcept;

#if COOP_TEST_HARNESS
struct InputProbe
{
    bool pollDevices;
    void (*sent)(const InputEvent*, bool aTaken);
};
void SetInputProbe(const InputProbe* apProbe) noexcept;
#endif
} // namespace Hooks
