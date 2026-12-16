#pragma once
#include <cstdint>

namespace Coop
{
// Skyrim's own checks before it compares the damage with the victim's health (38559).
struct KillMoveFacts
{
    bool dead{};
    bool allowed{};
    bool inCombat{};
    bool engaging{};

    [[nodiscard]] bool ReadPermission() const;
    [[nodiscard]] bool ReadCombat() const;
};

struct HostileFacts
{
    bool player{};
    bool copy{};
    bool dead{};
    bool hostile{};

    [[nodiscard]] bool ReadHostility() const;
    [[nodiscard]] bool EndDeferredKill() const;
    [[nodiscard]] static bool Finish(bool aDeleted, bool aDead);
};

struct HorseOrder
{
    uint32_t base{}, faction{}, owner{}, count{};
    int8_t rank{1};
    float firstOffset{200.f}, spacing{150.f};
    bool operator==(const HorseOrder&) const = default;
};
} // namespace Coop
