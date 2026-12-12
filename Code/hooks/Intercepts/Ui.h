#pragma once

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
    void (*prepare)(BSGraphics::RendererInitOSData&){};
    void (*created)(BSGraphics::Renderer&){};
    void (*cursorDisplay)(){};
    void (*render)(){};
    bool (*takeInput)(const InputEvent*){};
};
void SetUiCallbacks(UiCallbacks aCallbacks) noexcept;
} // namespace Hooks
