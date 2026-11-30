#include "TestHarness/SwingWatch.h"

#include <Hooks/FunctionHook.h>
#include <PlayerCharacter.h>

#include <mutex>

namespace TestHarness::SwingWatch
{
namespace
{
std::mutex s_lock;
Swing s_last;

// hkpAllCdPointCollector LinearCastPhantom (25931), whose only caller is the swing's sweep (38628): the collector's
// sphere swept from origin along direction.
using TLinearCast = bool(void* apCollector, void* apWorld, const float* acpOrigin, const float* acpDirection,
                         float aLength);
TLinearCast* RealLinearCast = nullptr;

bool HookLinearCast(void* apCollector, void* apWorld, const float* acpOrigin, const float* acpDirection, float aLength)
{
    const bool cHit = RealLinearCast(apCollector, apWorld, acpOrigin, acpDirection, aLength);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    // The player's: 38628 set the phantom to the swinger's group (25932).
    if (!pPlayer || GameSwingCast::CollectorGroup(apCollector) != GameSwingCast::GroupOf(*pPlayer))
        return cHit;
    GameSwingCast::Cast cast;
    cast.Cast = true;
    cast.Reach = aLength;
    for (int axis = 0; axis < 3; ++axis)
        cast.Eye[axis] = acpOrigin[axis], cast.Direction[axis] = acpDirection[axis];
    if (cHit)
        cast.Hits = GameSwingCast::HitsOf(apCollector);
    std::scoped_lock _{s_lock};
    ++s_last.Count;
    s_last.Cast = std::move(cast);
    return cHit;
}
} // namespace

void Install() noexcept
{
    Hooks::Resolve<25931>(&RealLinearCast);
    if (!Hooks::FunctionHookManager::GetInstance().AddChained(Hooks::FunctionHook(
            reinterpret_cast<void**>(&RealLinearCast), reinterpret_cast<void*>(HookLinearCast), "HookLinearCast")))
        spdlog::warn("SwingWatch: could not chain under the swing cast hook: last_swing stays empty");
}

Swing Last() noexcept
{
    std::scoped_lock _{s_lock};
    return s_last;
}
} // namespace TestHarness::SwingWatch
