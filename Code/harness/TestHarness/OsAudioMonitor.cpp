#include "TestHarness/OsAudioMonitor.h"

#include <windows.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <atomic>
#include <mutex>
#include <string>

namespace TestHarness::AudioWatch::OsAudioMonitor
{
namespace
{
// Avoid linking propsys.lib: PKEY_Device_FriendlyName = {A45C254E-DF1C-4EFD-8020-67D146A850E0}, 14.
constexpr PROPERTYKEY kDeviceFriendlyNameKey{
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

std::mutex s_mutex;
std::atomic<EventCallback> s_callback{};
std::atomic<uint32_t> s_eventSeq{};
std::atomic<uint32_t> s_lastDisconnectReason{};

void EmitEvent(uint32_t aCode, uint32_t aParam, float aValue) noexcept
{
    s_eventSeq.fetch_add(1, std::memory_order_relaxed);
    if (const EventCallback cCb = s_callback.load(std::memory_order_relaxed))
        cCb(aCode, aParam, aValue);
}

std::string WideToUtf8(const wchar_t* apWide)
{
    if (!apWide || !*apWide)
        return {};
    const int cLen = WideCharToMultiByte(CP_UTF8, 0, apWide, -1, nullptr, 0, nullptr, nullptr);
    if (cLen <= 1)
        return {};
    std::string out(static_cast<size_t>(cLen - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, apWide, -1, out.data(), cLen, nullptr, nullptr);
    return out;
}

class NotificationClient final : public IMMNotificationClient
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID aIid, void** appOut) override
    {
        if (!appOut)
            return E_POINTER;
        if (aIid == __uuidof(IUnknown) || aIid == __uuidof(IMMNotificationClient))
        {
            *appOut = this;
            AddRef();
            return S_OK;
        }
        *appOut = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return m_refs.fetch_add(1, std::memory_order_relaxed) + 1; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG cNext = m_refs.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (cNext == 0)
            delete this;
        return cNext;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD aNewState) override
    {
        EmitEvent(1, static_cast<uint32_t>(aNewState), 0.0f);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override
    {
        EmitEvent(2, 0, 0.0f);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override
    {
        EmitEvent(3, 0, 0.0f);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow aFlow, ERole aRole, LPCWSTR) override
    {
        if (aFlow == eRender)
            EmitEvent(4, static_cast<uint32_t>(aRole), 0.0f);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    std::atomic<ULONG> m_refs{1};
};

class SessionEvents final : public IAudioSessionEvents
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID aIid, void** appOut) override
    {
        if (!appOut)
            return E_POINTER;
        if (aIid == __uuidof(IUnknown) || aIid == __uuidof(IAudioSessionEvents))
        {
            *appOut = this;
            AddRef();
            return S_OK;
        }
        *appOut = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return m_refs.fetch_add(1, std::memory_order_relaxed) + 1; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG cNext = m_refs.fetch_sub(1, std::memory_order_relaxed) - 1;
        if (cNext == 0)
            delete this;
        return cNext;
    }

    HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float aNewVolume, BOOL aNewMute, LPCGUID) override
    {
        EmitEvent(5, aNewMute ? 1u : 0u, aNewVolume);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float[], DWORD, LPCGUID) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState aNewState) override
    {
        EmitEvent(6, static_cast<uint32_t>(aNewState), 0.0f);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason aReason) override
    {
        s_lastDisconnectReason.store(static_cast<uint32_t>(aReason), std::memory_order_relaxed);
        EmitEvent(7, static_cast<uint32_t>(aReason), 0.0f);
        return S_OK;
    }

private:
    std::atomic<ULONG> m_refs{1};
};

IMMDeviceEnumerator* s_enumerator{};
NotificationClient* s_notifyClient{};
IAudioSessionControl* s_sessionControl{};
SessionEvents* s_sessionEvents{};
bool s_started{};

struct ComScope
{
    bool NeedsUninit{};
    ComScope() noexcept
    {
        const HRESULT cHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        NeedsUninit = (cHr == S_OK || cHr == S_FALSE);
    }
    ~ComScope() noexcept
    {
        if (NeedsUninit)
            CoUninitialize();
    }
};

IAudioSessionControl* FindProcessSession(IMMDevice* apDevice) noexcept
{
    IAudioSessionManager2* pMgr = nullptr;
    if (FAILED(apDevice->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&pMgr))) || !pMgr)
        return nullptr;

    IAudioSessionEnumerator* pEnum = nullptr;
    IAudioSessionControl* pFound = nullptr;
    if (SUCCEEDED(pMgr->GetSessionEnumerator(&pEnum)) && pEnum)
    {
        int count = 0;
        if (SUCCEEDED(pEnum->GetCount(&count)))
        {
            const DWORD cPid = GetCurrentProcessId();
            for (int i = 0; i < count; ++i)
            {
                IAudioSessionControl* pCtrl = nullptr;
                if (FAILED(pEnum->GetSession(i, &pCtrl)) || !pCtrl)
                    continue;
                IAudioSessionControl2* pCtrl2 = nullptr;
                DWORD pid = 0;
                if (SUCCEEDED(pCtrl->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&pCtrl2))) && pCtrl2)
                {
                    if (SUCCEEDED(pCtrl2->GetProcessId(&pid)) && pid == cPid)
                        pFound = pCtrl;
                    pCtrl2->Release();
                }
                if (pFound)
                    break;
                pCtrl->Release();
            }
        }
        pEnum->Release();
    }
    pMgr->Release();
    return pFound;
}
} // namespace

void Start(EventCallback apCallback) noexcept
{
    std::scoped_lock _{s_mutex};
    s_callback.store(apCallback, std::memory_order_relaxed);
    s_eventSeq.store(0, std::memory_order_relaxed);
    s_lastDisconnectReason.store(0, std::memory_order_relaxed);
    if (s_started)
        return;

    ComScope com;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&s_enumerator))) ||
        !s_enumerator)
        return;

    s_notifyClient = new NotificationClient();
    if (FAILED(s_enumerator->RegisterEndpointNotificationCallback(s_notifyClient)))
    {
        s_notifyClient->Release();
        s_notifyClient = nullptr;
    }

    IMMDevice* pDev = nullptr;
    if (SUCCEEDED(s_enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &pDev)) && pDev)
    {
        s_sessionControl = FindProcessSession(pDev);
        if (s_sessionControl)
        {
            s_sessionEvents = new SessionEvents();
            if (FAILED(s_sessionControl->RegisterAudioSessionNotification(s_sessionEvents)))
            {
                s_sessionEvents->Release();
                s_sessionEvents = nullptr;
                s_sessionControl->Release();
                s_sessionControl = nullptr;
            }
        }
        pDev->Release();
    }
    s_started = true;
}

void Stop() noexcept
{
    std::scoped_lock _{s_mutex};
    s_callback.store(nullptr, std::memory_order_relaxed);
    ComScope com;
    if (s_sessionControl)
    {
        if (s_sessionEvents)
        {
            s_sessionControl->UnregisterAudioSessionNotification(s_sessionEvents);
            s_sessionEvents->Release();
            s_sessionEvents = nullptr;
        }
        s_sessionControl->Release();
        s_sessionControl = nullptr;
    }
    if (s_enumerator)
    {
        if (s_notifyClient)
        {
            s_enumerator->UnregisterEndpointNotificationCallback(s_notifyClient);
            s_notifyClient->Release();
            s_notifyClient = nullptr;
        }
        s_enumerator->Release();
        s_enumerator = nullptr;
    }
    s_started = false;
}

uint32_t EventSeq() noexcept
{
    return s_eventSeq.load(std::memory_order_relaxed);
}

OsAudioSnapshot Query() noexcept
{
    OsAudioSnapshot out;
    out.LastDisconnectReason = s_lastDisconnectReason.load(std::memory_order_relaxed);
    out.EventCount = s_eventSeq.load(std::memory_order_relaxed);

    ComScope com;
    IMMDeviceEnumerator* pEnum = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                  reinterpret_cast<void**>(&pEnum));
    out.Hr = static_cast<int32_t>(hr);
    if (FAILED(hr) || !pEnum)
        return out;

    IMMDevice* pDev = nullptr;
    hr = pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &pDev);
    out.Hr = static_cast<int32_t>(hr);
    if (FAILED(hr) || !pDev)
    {
        pEnum->Release();
        return out;
    }

    DWORD state = 0;
    if (SUCCEEDED(pDev->GetState(&state)))
        out.DeviceState = static_cast<uint32_t>(state);

    IPropertyStore* pProps = nullptr;
    if (SUCCEEDED(pDev->OpenPropertyStore(STGM_READ, &pProps)) && pProps)
    {
        PROPVARIANT var{};
        PropVariantInit(&var);
        if (SUCCEEDED(pProps->GetValue(kDeviceFriendlyNameKey, &var)) && var.vt == VT_LPWSTR && var.pwszVal)
            out.DeviceName = WideToUtf8(var.pwszVal);
        PropVariantClear(&var);
        pProps->Release();
    }

    IAudioClient* pClient = nullptr;
    if (SUCCEEDED(pDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&pClient))) && pClient)
    {
        WAVEFORMATEX* pMix = nullptr;
        if (SUCCEEDED(pClient->GetMixFormat(&pMix)) && pMix)
        {
            out.MixSampleRate = pMix->nSamplesPerSec;
            out.MixChannels = pMix->nChannels;
            CoTaskMemFree(pMix);
        }
        pClient->Release();
    }

    IAudioEndpointVolume* pEpVol = nullptr;
    if (SUCCEEDED(pDev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&pEpVol))) && pEpVol)
    {
        BOOL muted = FALSE;
        if (SUCCEEDED(pEpVol->GetMute(&muted)))
            out.EndpointMuted = muted != FALSE;
        float vol = -1.0f;
        if (SUCCEEDED(pEpVol->GetMasterVolumeLevelScalar(&vol)))
            out.EndpointVolume = vol;
        pEpVol->Release();
    }

    if (IAudioSessionControl* pCtrl = FindProcessSession(pDev))
    {
        out.SessionFound = true;
        AudioSessionState sState{};
        if (SUCCEEDED(pCtrl->GetState(&sState)))
            out.SessionState = static_cast<uint32_t>(sState);
        ISimpleAudioVolume* pSav = nullptr;
        if (SUCCEEDED(pCtrl->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&pSav))) && pSav)
        {
            BOOL muted = FALSE;
            if (SUCCEEDED(pSav->GetMute(&muted)))
                out.SessionMuted = muted != FALSE;
            float vol = -1.0f;
            if (SUCCEEDED(pSav->GetMasterVolume(&vol)))
                out.SessionVolume = vol;
            pSav->Release();
        }
        pCtrl->Release();
    }

    pDev->Release();
    pEnum->Release();
    return out;
}
} // namespace TestHarness::AudioWatch::OsAudioMonitor
