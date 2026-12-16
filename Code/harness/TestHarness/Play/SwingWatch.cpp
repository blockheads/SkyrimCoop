#include <Havok/SwingCast.h>
#include <Intercepts/Observers.h>
#include <PlayerCharacter.h>
#include <TES.h>
#include <TestHarness/Play/ControlStage.h>
#include <VersionDb.h>
#include <adapters/Combat/Fighting.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>

namespace TestHarness::Controls
{
namespace
{
struct Swing
{
    uint64_t count{};
    GameSwingCast::Cast cast;
};

struct Watch
{
    std::mutex lock;
    Swing last;
};

std::atomic<std::shared_ptr<Watch>> s_watch;

void Observed(const void* apCollector, const float* apFrom, const float* apDirection, float aLength, bool aHit)
{
    // Only 38628 sets the thread-local swinger. The fixture's preview also calls 25931.
    const auto* actor = Coop::Native::Fighting::Swinger();
    if (!actor || actor != PlayerCharacter::Get() || !apCollector || !apFrom || !apDirection)
        return;
    const auto watch = s_watch.load();
    if (!watch)
        return;

    GameSwingCast::Cast cast;
    cast.Cast = true;
    cast.Eye = {apFrom[0], apFrom[1], apFrom[2]};
    cast.Direction = {apDirection[0], apDirection[1], apDirection[2]};
    cast.Reach = aLength;
    const VersionDbPtr<Setting> radius(370082); // fHitCasterSizeSmall, as in CastFor
    if (radius.Get())
        std::memcpy(&cast.Radius, &radius.Get()->data, sizeof(cast.Radius));
    if (aHit)
        cast.Hits = GameSwingCast::HitsOf(apCollector);

    std::lock_guard guard(watch->lock);
    ++watch->last.count;
    watch->last.cast = std::move(cast);
}

Json Report(const GameSwingCast::Cast& aCast)
{
    Json hits = Json::array();
    for (const auto& hit : aCast.Hits)
        hits.push_back({{"ref", hit.Reference}, {"layer", hit.Layer}, {"point", hit.Point}});
    return {{"ok", true},           {"eye", aCast.Eye},       {"direction", aCast.Direction},
            {"reach", aCast.Reach}, {"radius", aCast.Radius}, {"hits", std::move(hits)}};
}
} // namespace

void WatchSwings(bool aActive)
{
    if (bool(s_watch.load()) == aActive)
        return;
    if (aActive)
    {
        s_watch.store(std::make_shared<Watch>());
        Hooks::g_swingObserver.store(&Observed);
    }
    else
    {
        Hooks::g_swingObserver.store(nullptr);
        s_watch.store(nullptr);
    }
}

Json LastSwing()
{
    const auto watch = s_watch.load();
    if (!watch)
        return Failure("swing observation inactive");
    Swing last;
    {
        std::lock_guard guard(watch->lock);
        last = watch->last;
    }
    auto reply = Report(last.cast);
    reply["count"] = last.count;
    return reply;
}

Json SwingCast(const Json& aRequest)
{
    auto* player = PlayerCharacter::Get();
    if (!player)
        return Failure("no player");
    using enum GameSwingCast::Reach;
    const auto reach = aRequest.value("reach", "weapon");
    if (reach != "weapon" && reach != "two_hand" && reach != "h2h")
        return Failure("unknown swing reach");
    const auto cast = GameSwingCast::CastFor(*player, reach == "two_hand" ? kTwoHand
                                                      : reach == "h2h"    ? kHandToHand
                                                                          : kWeapon);
    if (!cast.Cast)
        return Failure("no physics world or swing collector");
    return Report(cast);
}
} // namespace TestHarness::Controls
