#include <BSGraphics/BSGraphicsRenderer.h>
#include <BSInput/InputEvent.h>

#include <Ui/UiInput.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

struct BSInputDeviceManager;

namespace
{
Hooks::TrampolineOf<68617> BSInputDeviceManager_PollInputDevices;

void Hook_BSInputDeviceManager_PollInputDevices(BSInputDeviceManager* inputDeviceMgr, float afDelta)
{
    if (!BSGraphics::GetMainWindow()->IsForeground())
        return;

    BSInputDeviceManager_PollInputDevices(inputDeviceMgr, afDelta);
}

// BSTEventSource<InputEvent*>::SendEvent (68655): the frame's input chain to every sink (MenuControls,
// PlayerControls, ...); its source is BSInputDeviceManager.
// While the chat line is open it takes the keys, and the game gets no input.
Hooks::TrampolineOf<68655> InputEventSource_SendEvent;

void Hook_InputEventSource_SendEvent(void* apSource, InputEvent* const* appChain)
{
    if (appChain && UiInput::Take(*appChain))
        return;
    InputEventSource_SendEvent(apSource, appChain);
}

Hooks::Initializer s_initInputDeviceManager(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID_IMMEDIATE(68617, BSInputDeviceManager_PollInputDevices, &Hook_BSInputDeviceManager_PollInputDevices);
        HOOK_ID_IMMEDIATE(68655, InputEventSource_SendEvent, &Hook_InputEventSource_SendEvent);
    });
} // namespace
