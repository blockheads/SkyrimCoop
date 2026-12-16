#pragma once

#include <atomic>
#include <copy/CopyTypes.h>
#include <cstdint>

namespace Coop::Native
{
// Native outcomes cannot be inferred from packet counts. Called on the originating engine thread.
struct OutcomeObserver
{
    void (*strike)(float aDamage) noexcept;
    void (*projectile)(uint32_t aForm, bool aReplay) noexcept;
    void (*combat)(ActorMode aMode) noexcept;
    void (*voice)(uint32_t aSpeaker, const char* apFile, bool aReplay) noexcept;
};

extern std::atomic<const OutcomeObserver*> g_outcomeObserver;
} // namespace Coop::Native
