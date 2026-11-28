// dinput8's GetDeviceState and GetDeviceData (IDirectInputDevice8A vtable slots 9 and 10) hooked where their code is,
// so every keyboard and mouse device, created before or after, reads nothing pressed and no buffered events.
#include "TestHarness/DeafDevices.h"

#include <windows.h>

#define CINTERFACE
#include <dinput.h>

#include <MinHook.h>

#include <array>
#include <cstdlib>
#include <cstring>

namespace TestHarness::DeafDevices
{
namespace
{
using TGetDeviceState = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPVOID);
using TGetDeviceData = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8A*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);

// One per distinct implementation (the keyboard's and the mouse's may differ).
std::array<TGetDeviceState, 2> s_realState{};
std::array<TGetDeviceData, 2> s_realData{};

template <size_t I> HRESULT STDMETHODCALLTYPE HookGetDeviceState(IDirectInputDevice8A* apDevice, DWORD aSize, LPVOID apState)
{
    const HRESULT cResult = s_realState[I](apDevice, aSize, apState);
    if (SUCCEEDED(cResult) && apState)
        std::memset(apState, 0, aSize); // nothing pressed, no movement
    return cResult;
}

template <size_t I>
HRESULT STDMETHODCALLTYPE HookGetDeviceData(IDirectInputDevice8A* apDevice, DWORD aSize, LPDIDEVICEOBJECTDATA apData, LPDWORD apCount,
                                            DWORD aFlags)
{
    const HRESULT cResult = s_realData[I](apDevice, aSize, apData, apCount, aFlags);
    if (SUCCEEDED(cResult) && apData && apCount)
        *apCount = 0; // the buffered events are read and dropped
    return cResult;
}

const std::array<void*, 2> cStateHooks{reinterpret_cast<void*>(&HookGetDeviceState<0>), reinterpret_cast<void*>(&HookGetDeviceState<1>)};
const std::array<void*, 2> cDataHooks{reinterpret_cast<void*>(&HookGetDeviceData<0>), reinterpret_cast<void*>(&HookGetDeviceData<1>)};

// Hooks pCode once, into the next free slot of aReal; false when it could not.
template <class T> bool Hook(void* apCode, std::array<T, 2>& aReal, const std::array<void*, 2>& acHooks, std::array<void*, 2>& aDone)
{
    for (size_t i = 0; i < aDone.size(); ++i)
    {
        if (aDone[i] == apCode)
            return true;
        if (!aDone[i])
        {
            if (MH_CreateHook(apCode, acHooks[i], reinterpret_cast<void**>(&aReal[i])) != MH_OK || MH_QueueEnableHook(apCode) != MH_OK)
                return false;
            aDone[i] = apCode;
            return true;
        }
    }
    return false;
}
} // namespace

void Install() noexcept
{
    const char* pSetting = std::getenv("SKYRIMCOOP_IGNORE_DEVICES");
    if (!pSetting || !*pSetting || std::strcmp(pSetting, "0") == 0)
        return;
    IDirectInput8A* pInput = nullptr;
    if (FAILED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A, reinterpret_cast<void**>(&pInput), nullptr)))
    {
        spdlog::warn("DeafDevices: no DirectInput; the desktop's input still reaches this game");
        return;
    }
    std::array<void*, 2> stateDone{}, dataDone{};
    bool hooked = true;
    for (const GUID& acDevice : {GUID_SysKeyboard, GUID_SysMouse})
    {
        IDirectInputDevice8A* pDevice = nullptr;
        if (FAILED(IDirectInput8_CreateDevice(pInput, acDevice, &pDevice, nullptr)))
        {
            hooked = false;
            continue;
        }
        hooked = Hook(reinterpret_cast<void*>(pDevice->lpVtbl->GetDeviceState), s_realState, cStateHooks, stateDone) && hooked;
        hooked = Hook(reinterpret_cast<void*>(pDevice->lpVtbl->GetDeviceData), s_realData, cDataHooks, dataDone) && hooked;
        IDirectInputDevice8_Release(pDevice);
    }
    IDirectInput8_Release(pInput);
    if (!hooked || MH_ApplyQueued() != MH_OK)
    {
        spdlog::warn("DeafDevices: could not hook every device read; the desktop's input may reach this game");
        return;
    }
    spdlog::info("DeafDevices: this game ignores the desktop's keyboard and mouse (SKYRIMCOOP_IGNORE_DEVICES)");
}
} // namespace TestHarness::DeafDevices
