#pragma once

#include <cstdint>
#include <string>

namespace TestHarness::AudioWatch
{
struct OsAudioSnapshot
{
    int32_t Hr{};
    std::string DeviceName;
    uint32_t DeviceState{};
    uint32_t MixSampleRate{};
    uint32_t MixChannels{};
    bool EndpointMuted{};
    float EndpointVolume{-1.0f};
    bool SessionFound{};
    bool SessionMuted{};
    float SessionVolume{-1.0f};
    uint32_t SessionState{};
    uint32_t LastDisconnectReason{};
    uint32_t EventCount{};
};

namespace OsAudioMonitor
{
using EventCallback = void (*)(uint32_t aCode, uint32_t aParam, float aValue);

// Registers best-effort WASAPI endpoint/session callbacks for the current process.
void Start(EventCallback apCallback) noexcept;
void Stop() noexcept;
uint32_t EventSeq() noexcept;
OsAudioSnapshot Query() noexcept;
} // namespace OsAudioMonitor
} // namespace TestHarness::AudioWatch
