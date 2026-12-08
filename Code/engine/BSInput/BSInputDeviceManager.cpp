#include <BSGraphics/BSGraphicsRenderer.h>
#include <BSInput/InputEvent.h>

#include <Hooks/UiCallbacks.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

struct BSInputDeviceManager;

namespace
{
struct BSInputDeviceManager_PollInputDevices : Hooks::Detour<68617>
{
    static void Hook(BSInputDeviceManager* inputDeviceMgr, float afDelta)
    {
        if (!BSGraphics::GetMainWindow()->IsForeground())
            return;

        Real(inputDeviceMgr, afDelta);
    }
};

// BSTEventSource<InputEvent*>::SendEvent (68655): the frame's input chain to every sink (MenuControls,
// PlayerControls, ...); its source is BSInputDeviceManager.
// While the chat line is open it takes the keys, and the game gets no input.
struct InputEventSource_SendEvent : Hooks::Detour<68655>
{
    static void Hook(void* apSource, InputEvent* const* appChain)
    {
        const auto cTake = UiCallbacks::Get().TakeInput;
        if (appChain && cTake && cTake(*appChain))
            return;
        Real(apSource, appChain);
    }
};

Hooks::Initializer s_initInputDeviceManager(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::InstallImmediate<BSInputDeviceManager_PollInputDevices>();
        Hooks::InstallImmediate<InputEventSource_SendEvent>();
    });
} // namespace
