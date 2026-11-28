#include <Hooks/DInputHook.h>

#define CINTERFACE

#include <dinput.h>

#include <Hooks/FunctionHook.h>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unordered_set>

namespace Hooks
{
    struct StubIDirectInputDevice8A final
    {
        StubIDirectInputDevice8A(IDirectInputDevice8A* apDevice) : m_pDevice(apDevice) {}

        virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* ppvObj) PURE { return IDirectInputDevice8_QueryInterface(m_pDevice, riid, ppvObj); }
        virtual ULONG STDMETHODCALLTYPE AddRef() PURE { return IDirectInputDevice8_AddRef(m_pDevice); }
        virtual ULONG STDMETHODCALLTYPE Release() PURE;

        /*** IDirectInputDevice8A methods ***/
        virtual HRESULT STDMETHODCALLTYPE GetCapabilities(LPDIDEVCAPS a) PURE { return IDirectInputDevice8_GetCapabilities(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA a, LPVOID b, DWORD c) PURE { return IDirectInputDevice8_EnumObjects(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE GetProperty(REFGUID a, LPDIPROPHEADER b) PURE { return IDirectInputDevice8_GetProperty(m_pDevice, a, b); }
        virtual HRESULT STDMETHODCALLTYPE SetProperty(REFGUID a, LPCDIPROPHEADER b) PURE { return IDirectInputDevice8_SetProperty(m_pDevice, a, b); }
        virtual HRESULT STDMETHODCALLTYPE Acquire() PURE { return IDirectInputDevice8_Acquire(m_pDevice); }
        virtual HRESULT STDMETHODCALLTYPE Unacquire() PURE { return IDirectInputDevice8_Unacquire(m_pDevice); }
        virtual HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD a, LPVOID b) PURE;
        virtual HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD a, LPDIDEVICEOBJECTDATA b, LPDWORD c, DWORD d) PURE;
        virtual HRESULT STDMETHODCALLTYPE SetDataFormat(LPCDIDATAFORMAT a) PURE { return IDirectInputDevice8_SetDataFormat(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE SetEventNotification(HANDLE a) PURE { return IDirectInputDevice8_SetEventNotification(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND a, DWORD b) PURE { return IDirectInputDevice8_SetCooperativeLevel(m_pDevice, a, b); }
        virtual HRESULT STDMETHODCALLTYPE GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA a, DWORD b, DWORD c) PURE { return IDirectInputDevice8_GetObjectInfo(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE GetDeviceInfo(LPDIDEVICEINSTANCEA a) PURE { return IDirectInputDevice8_GetDeviceInfo(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE RunControlPanel(HWND a, DWORD b) PURE { return IDirectInputDevice8_RunControlPanel(m_pDevice, a, b); }
        virtual HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE a, DWORD b, REFGUID c) PURE { return IDirectInputDevice8_Initialize(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE CreateEffect(REFGUID a, LPCDIEFFECT b, LPDIRECTINPUTEFFECT* c, LPUNKNOWN d) PURE { return IDirectInputDevice8_CreateEffect(m_pDevice, a, b, c, d); }
        virtual HRESULT STDMETHODCALLTYPE EnumEffects(LPDIENUMEFFECTSCALLBACKA a, LPVOID b, DWORD c) PURE { return IDirectInputDevice8_EnumEffects(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE GetEffectInfo(LPDIEFFECTINFOA a, REFGUID b) PURE { return IDirectInputDevice8_GetEffectInfo(m_pDevice, a, b); }
        virtual HRESULT STDMETHODCALLTYPE GetForceFeedbackState(LPDWORD a) PURE { return IDirectInputDevice8_GetForceFeedbackState(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE SendForceFeedbackCommand(DWORD a) PURE { return IDirectInputDevice8_SendForceFeedbackCommand(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE EnumCreatedEffectObjects(LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a, LPVOID b, DWORD c) PURE { return IDirectInputDevice8_EnumCreatedEffectObjects(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE Escape(LPDIEFFESCAPE a) PURE { return IDirectInputDevice8_Escape(m_pDevice, a); }
        virtual HRESULT STDMETHODCALLTYPE Poll() PURE { return IDirectInputDevice8_Poll(m_pDevice); }
        virtual HRESULT STDMETHODCALLTYPE SendDeviceData(DWORD a, LPCDIDEVICEOBJECTDATA b, LPDWORD c, DWORD d) PURE { return IDirectInputDevice8_SendDeviceData(m_pDevice, a, b, c, d); }
        virtual HRESULT STDMETHODCALLTYPE EnumEffectsInFile(LPCSTR a, LPDIENUMEFFECTSINFILECALLBACK b, LPVOID c, DWORD d) PURE { return IDirectInputDevice8_EnumEffectsInFile(m_pDevice, a, b, c, d); }
        virtual HRESULT STDMETHODCALLTYPE WriteEffectToFile(LPCSTR a, DWORD b, LPDIFILEEFFECT c, DWORD d) PURE { return IDirectInputDevice8_WriteEffectToFile(m_pDevice, a, b, c, d); }
        virtual HRESULT STDMETHODCALLTYPE BuildActionMap(LPDIACTIONFORMATA a, LPCSTR b, DWORD c) PURE { return IDirectInputDevice8_BuildActionMap(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE SetActionMap(LPDIACTIONFORMATA a, LPCSTR b, DWORD c) PURE { return IDirectInputDevice8_SetActionMap(m_pDevice, a, b, c); }
        virtual HRESULT STDMETHODCALLTYPE GetImageInfo(LPDIDEVICEIMAGEINFOHEADERA a) PURE { return IDirectInputDevice8_GetImageInfo(m_pDevice, a); }

    private:
        IDirectInputDevice8A* m_pDevice;
    };

    using TIDirectInputA_CreateDevice = HRESULT(*)(IDirectInput8A * pDirectInput, REFGUID typeGuid, LPDIRECTINPUTDEVICE8A * apDevice, LPUNKNOWN unused);
    using TDirectInput8Create = HRESULT(*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

    static TIDirectInputA_CreateDevice RealIDirectInputA_CreateDevice = nullptr;
    static TDirectInput8Create RealDirectInput8Create = nullptr;

    constexpr size_t kDirectInput8CreatePrologueSize = 16;
    static std::array<uint8_t, kDirectInput8CreatePrologueSize> s_realDirectInput8CreatePrologue{}; 

    static std::unordered_set<StubIDirectInputDevice8A*> s_devices;

#if COOP_TEST_HARNESS
    // A test game ignores the desktop's keyboard and mouse (SKYRIMCOOP_IGNORE_DEVICES=1, set by the Windows harness):
    // its windows share the user's desktop, and the harness's input goes through the engine's dispatch instead.
    static bool s_ignoreDevices = false;
#else
    static constexpr bool s_ignoreDevices = false;
#endif

    HRESULT WINAPI StubIDirectInputDevice8A::GetDeviceState(DWORD outDataLen, LPVOID outData)
    {
        const auto result = IDirectInputDevice8_GetDeviceState(m_pDevice, outDataLen, outData);
        if (s_ignoreDevices && SUCCEEDED(result) && outData)
            std::memset(outData, 0, outDataLen); // nothing pressed, no movement
        return result;
    }

    HRESULT WINAPI StubIDirectInputDevice8A::GetDeviceData(DWORD dataSize, LPDIDEVICEOBJECTDATA outData, LPDWORD outDataLen, DWORD flags)
    {
        const auto result = IDirectInputDevice8_GetDeviceData(m_pDevice, dataSize, outData, outDataLen, flags);
        if (s_ignoreDevices && SUCCEEDED(result) && outData && outDataLen)
            *outDataLen = 0; // the buffered events are read and dropped
        return result;
    }

    ULONG WINAPI StubIDirectInputDevice8A::Release()
    {
        const auto result = IDirectInputDevice8_Release(m_pDevice);
        if (result == 0)
        {
            s_devices.erase(this);

            delete this;
        }

        return result;
    }

    HRESULT WINAPI HookIDirectInputA_CreateDevice(IDirectInput8A* pDirectInput, REFGUID typeGuid, LPDIRECTINPUTDEVICE8A* apDevice, LPUNKNOWN unused)
    {
        const auto result = RealIDirectInputA_CreateDevice(pDirectInput, typeGuid, apDevice, unused);

        if (result == DI_OK)
        {
            auto pStub = new StubIDirectInputDevice8A(*apDevice);

            s_devices.insert(pStub);

            *apDevice = reinterpret_cast<LPDIRECTINPUTDEVICE8A>(pStub);
        }

        return result;
    }

    static uint8_t* GetOriginalFunctionPrologue() noexcept
    {
        return reinterpret_cast<uint8_t*>(RealDirectInput8Create);
    }

    static void EnforceOriginalFunctionPrologue() noexcept
    {
        if (std::all_of(s_realDirectInput8CreatePrologue.begin(), s_realDirectInput8CreatePrologue.end(), [](uint8_t i) { return i == 0; }))
            return;

        const vp::ScopedContext prologueMemory(RealDirectInput8Create, kDirectInput8CreatePrologueSize);

        bool hasOriginalPrologue = RtlEqualMemory(GetOriginalFunctionPrologue(), s_realDirectInput8CreatePrologue.data(), kDirectInput8CreatePrologueSize);
        if (!hasOriginalPrologue)
        {
            Hooks::Put(RealDirectInput8Create, s_realDirectInput8CreatePrologue);
        }
    }

    static HRESULT WINAPI HookDirectInput8Create(HINSTANCE instance, DWORD version, REFIID iid, LPVOID* out, LPUNKNOWN outer)
    {
        EnforceOriginalFunctionPrologue();

        IDirectInput8A* pDirectInput = nullptr;
        const auto result = RealDirectInput8Create(instance, version, iid, reinterpret_cast<LPVOID*>(&pDirectInput), outer);

        *out = static_cast<LPVOID>(pDirectInput);

        if (result == DI_OK && RealIDirectInputA_CreateDevice == nullptr)
        {
            RealIDirectInputA_CreateDevice = pDirectInput->lpVtbl->CreateDevice;
            HOOK_IMMEDIATE(&RealIDirectInputA_CreateDevice, HookIDirectInputA_CreateDevice);
        }

        return result;
    }

    void DInputHook::Install() noexcept
    {
#if COOP_TEST_HARNESS
        const char* pIgnore = std::getenv("SKYRIMCOOP_IGNORE_DEVICES");
        s_ignoreDevices = pIgnore && *pIgnore && *pIgnore != '0';
#endif
        HOOK_IAT(DirectInput8Create, "dinput8.dll");
        // Store original prologue to restore later
        std::memcpy(s_realDirectInput8CreatePrologue.data(), GetOriginalFunctionPrologue(), kDirectInput8CreatePrologueSize);
    }

}
