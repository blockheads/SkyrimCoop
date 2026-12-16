#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <vector>

namespace Coop
{
// Only the host runs the witnesses. The stance and invisibility already travel with the body and its effects.
struct Exposure
{
    ActorLife body;
    int32_t noise{};
    int32_t light{};
    float movementNoise{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, Wire::As<uint32_t>(noise), Wire::As<uint32_t>(light), movementNoise);
    }
    bool operator==(const Exposure&) const = default;
};

struct EyeReading
{
    static constexpr int32_t kUnseen = -1000;
    int32_t Level{kUnseen};
    uint32_t Seeing{};
    float Stealth{100.f};
    ActorLife body;
    std::vector<ActorLife> detected;
    std::vector<SubjectId> pending; // Positive witnesses without a shared life yet.
    template <class T> void Fields(T& a) noexcept
    {
        a(body, Wire::As<uint32_t>(Level), Seeing, Stealth, Wire::List(detected, 4096), Wire::List(pending, 4096));
    }
    bool operator==(const EyeReading&) const = default;
};
} // namespace Coop
