#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TestHarness::AudioWatch
{
// Summary of a single float32 PCM buffer inspected at the mastering bus.
struct PcmScan
{
    uint32_t Nan{};
    uint32_t Inf{};
    uint32_t Over10{};
    uint32_t Over1e6{};
    float PeakAbs{};
    float Rms{};
    bool AllZero{true};
};

// Scans interleaved float32 PCM samples without heap allocation.
inline PcmScan ScanPcmBuffer(const float* apSamples, size_t aCount) noexcept
{
    PcmScan out;
    if (!apSamples || aCount == 0)
        return out;

    double sumSq = 0.0;
    size_t finiteCount = 0;
    for (size_t i = 0; i < aCount; ++i)
    {
        const float cSample = apSamples[i];
        if (std::isnan(cSample))
        {
            ++out.Nan;
            out.AllZero = false;
            continue;
        }
        if (std::isinf(cSample))
        {
            ++out.Inf;
            out.AllZero = false;
            continue;
        }
        ++finiteCount;
        if (cSample != 0.0f)
            out.AllZero = false;
        const float cAbs = std::abs(cSample);
        if (cAbs > out.PeakAbs)
            out.PeakAbs = cAbs;
        if (cAbs > 10.0f)
            ++out.Over10;
        if (cAbs > 1e6f)
            ++out.Over1e6;
        sumSq += static_cast<double>(cSample) * cSample;
    }
    if (finiteCount > 0)
        out.Rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(finiteCount)));
    return out;
}

enum class AudioEventKind : uint8_t
{
    VoiceCreate,
    KillAll,
    ReverbApply,
    TimeScale,
    DeviceEvent,
    CriticalError,
    Fault,
};

inline const char* AudioEventKindName(AudioEventKind aKind) noexcept
{
    switch (aKind)
    {
    case AudioEventKind::VoiceCreate: return "voice_create";
    case AudioEventKind::KillAll: return "kill_all";
    case AudioEventKind::ReverbApply: return "reverb_apply";
    case AudioEventKind::TimeScale: return "time_scale";
    case AudioEventKind::DeviceEvent: return "device_event";
    case AudioEventKind::CriticalError: return "critical_error";
    case AudioEventKind::Fault: return "fault";
    }
    return "unknown";
}

struct AudioEvent
{
    int64_t TimeUs{};
    AudioEventKind Kind{};
    uint32_t A{};
    uint32_t B{};
    uint32_t C{};
    float F0{};
    float F1{};
};

// Fixed-capacity overwrite-oldest event ring for reconstructing audio failures.
template <size_t N> class AudioEventRing
{
    static_assert(N > 0);

public:
    void Push(const AudioEvent& acEvent) noexcept
    {
        m_entries[m_total % N] = acEvent;
        ++m_total;
    }

    void Clear() noexcept { m_total = 0; }

    [[nodiscard]] uint64_t TotalPushed() const noexcept { return m_total; }

    [[nodiscard]] std::vector<AudioEvent> Snapshot() const
    {
        const size_t cCount = static_cast<size_t>(std::min<uint64_t>(m_total, N));
        std::vector<AudioEvent> out;
        out.reserve(cCount);
        const uint64_t cStart = m_total - cCount;
        for (size_t i = 0; i < cCount; ++i)
            out.push_back(m_entries[(cStart + i) % N]);
        return out;
    }

private:
    std::array<AudioEvent, N> m_entries{};
    uint64_t m_total{};
};

struct AudioWatchdogSample
{
    int64_t NowMs{};
    bool XapoAttached{};
    bool ThreadStop{};
    bool ThreadSuspended{};
    uint64_t XapoCallbacks{};
    uint64_t XapoNan{};
    uint64_t XapoInf{};
    uint64_t XapoOver10{};
    uint64_t CriticalErrors{};
    uint64_t EngineBadTotal{};
    uint32_t SilentStreak{};
    uint32_t ActiveSourceVoices{};
    uint32_t OsEventSeq{};
    float MasterVolume{};
    float ClockSpeed{1.0f};
};

struct AudioFault
{
    const char* Kind{};
    uint64_t Detail{};
};

// Periodic fault classifier with immediate first report and per-kind cooldown.
class AudioWatchdog
{
public:
    static constexpr int64_t kCooldownMs = 10000;
    static constexpr int64_t kStallThresholdMs = 1000;
    static constexpr uint32_t kSilentStreakThreshold = 100;

    void Reset(int64_t aNowMs) noexcept
    {
        m_initialized = true;
        m_last = {};
        m_last.NowMs = aNowMs;
        m_lastProgressMs = aNowMs;
        m_emitted.fill(false);
        m_lastEmitMs.fill(0);
    }

    std::vector<AudioFault> Step(const AudioWatchdogSample& acCur)
    {
        std::vector<AudioFault> faults;
        if (!m_initialized)
        {
            m_initialized = true;
            m_last = acCur;
            m_lastProgressMs = acCur.NowMs;
            return faults;
        }

        if (!acCur.XapoAttached || acCur.XapoCallbacks != m_last.XapoCallbacks)
            m_lastProgressMs = acCur.NowMs;

        auto maybeEmit = [&](size_t aSlot, const char* apKind, bool aCondition, uint64_t aDetail) {
            if (!aCondition)
                return;
            if (!m_emitted[aSlot] || (acCur.NowMs - m_lastEmitMs[aSlot]) >= kCooldownMs)
            {
                m_emitted[aSlot] = true;
                m_lastEmitMs[aSlot] = acCur.NowMs;
                faults.push_back({apKind, aDetail});
            }
        };

        maybeEmit(0, "master_pcm_nan", acCur.XapoNan > m_last.XapoNan, acCur.XapoNan - m_last.XapoNan);
        maybeEmit(1, "master_pcm_inf", acCur.XapoInf > m_last.XapoInf, acCur.XapoInf - m_last.XapoInf);
        maybeEmit(2, "master_pcm_spike", acCur.XapoOver10 > m_last.XapoOver10, acCur.XapoOver10 - m_last.XapoOver10);
        maybeEmit(3, "master_xapo_stalled",
                  acCur.XapoAttached && acCur.XapoCallbacks == m_last.XapoCallbacks &&
                      (acCur.NowMs - m_lastProgressMs) >= kStallThresholdMs,
                  acCur.NowMs >= m_lastProgressMs ? static_cast<uint64_t>(acCur.NowMs - m_lastProgressMs) : 0ULL);
        maybeEmit(4, "master_silent_while_active",
                  acCur.XapoAttached && acCur.SilentStreak >= kSilentStreakThreshold && acCur.ActiveSourceVoices > 0 &&
                      acCur.MasterVolume > 0.01f,
                  acCur.SilentStreak);
        maybeEmit(5, "xaudio_critical_error", acCur.CriticalErrors > m_last.CriticalErrors,
                  acCur.CriticalErrors - m_last.CriticalErrors);
        const uint64_t cThreadState = (acCur.ThreadStop ? 1ULL : 0ULL) | (acCur.ThreadSuspended ? 2ULL : 0ULL);
        maybeEmit(6, "audio_thread_stopped",
                  (acCur.ThreadStop && !m_last.ThreadStop) || (acCur.ThreadSuspended && !m_last.ThreadSuspended),
                  cThreadState);
        maybeEmit(7, "os_device_event", acCur.OsEventSeq > m_last.OsEventSeq, acCur.OsEventSeq - m_last.OsEventSeq);
        maybeEmit(8, "engine_dsp_bad", acCur.EngineBadTotal > m_last.EngineBadTotal,
                  acCur.EngineBadTotal - m_last.EngineBadTotal);

        m_last = acCur;
        return faults;
    }

private:
    bool m_initialized{};
    AudioWatchdogSample m_last{};
    int64_t m_lastProgressMs{};
    std::array<bool, 9> m_emitted{};
    std::array<int64_t, 9> m_lastEmitMs{};
};
} // namespace TestHarness::AudioWatch
