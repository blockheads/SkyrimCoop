#pragma once

#include <atomic>
#include <cstdint>

namespace Coop::Native
{
// Native outcomes cannot be inferred from packet counts. Called on the originating engine thread.
struct OutcomeObserver
{
    void (*strike)(float aDamage) noexcept;
    void (*projectile)(uint32_t aForm, bool aReplay) noexcept;
    void (*refusedCombat)() noexcept;
    void (*voice)(uint32_t aSpeaker, const char* apFile, bool aReplay) noexcept;
};

inline std::atomic<const OutcomeObserver*> g_outcomes{};
} // namespace Coop::Native
