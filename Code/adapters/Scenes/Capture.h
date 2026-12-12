#pragma once
#include <Functions/Screen.h>
#include <scenes/SceneCallbacks.h>
#include <scripts/ScriptCallbacks.h>

namespace Coop::Native
{
class ScriptArguments;

enum class ScreenPath : uint8_t
{
    Original,
    Posted,
    Format
};

// The 55255 sinks run inside the original 104651. All borrowed values expire when it returns.
struct ScreenCapture
{
    const ScriptGate& gate;
    SceneCallbacks& inbox;
    SceneSource source;
    WaitingStack stack;
    bool modal{}, refused{};

    [[nodiscard]] static bool IsMessage(uint32_t aCallback)
    {
        return aCallback == 55255 || aCallback == 55376 || aCallback == 55377;
    }
    [[nodiscard]] ScreenPath Read(uint32_t aCallback, const ScriptView& aView, ScriptArguments& aArgs, uint32_t aSelf);
    bool Box(const MessageText* apText, const IMessageBoxCallback* apCallback, const MessageButtons* apButtons);
    bool Notice(const char* apText);
};
} // namespace Coop::Native
