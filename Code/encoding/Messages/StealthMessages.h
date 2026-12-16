#pragma once
#include <Values/Detection.h>
#include <Wire/Message.h>

namespace Payloads
{
struct Exposure
{
    Coop::Exposure player;
    uint64_t tick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(player, tick);
    }
    bool operator==(const Exposure&) const = default;
};
using StealthEye = Coop::EyeReading;
} // namespace Payloads

struct RequestExposure final : MessageOf<Payloads::Exposure, kRequestExposure> {};
struct NotifyStealthEye final : MessageOf<Payloads::StealthEye, kNotifyStealthEye> {};
