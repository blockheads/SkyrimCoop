#include <algorithm>
#include <cmath>
#include <world/rules/Activation.h>
#include <world/rules/Visuals.h>

namespace Coop
{
namespace
{
bool ValidTarget(VisualTarget aTarget)
{
    if (aTarget.viewer)
        return aTarget.body == ActorLife{} && aTarget.object == ObjectId{};
    if (aTarget.object != ObjectId{})
        return aTarget.body == ActorLife{} && aTarget.object.form != kPlayerRef && ValidObject(aTarget.object);
    return aTarget.body.actor != SubjectId{} && aTarget.body.life != LifeId{};
}
} // namespace

bool RelayVisual(bool aHost, bool aInterpreting, bool aScript, bool aPersonal)
{
    return aHost && !aPersonal && (aScript || aInterpreting);
}

bool ValidVisual(const WorldVisual& aVisual)
{
    if (ClearsEffects(aVisual))
        return true;
    if (!aVisual.subgraph.empty())
        return aVisual.subgraph.size() <= kSubgraphLength && aVisual.subgraph.find('\0') == std::string::npos &&
               ValidTarget(aVisual.target) && aVisual.target.object == ObjectId{} && aVisual.facing == VisualTarget{} &&
               !aVisual.form && aVisual.seconds == 0.f && aVisual.flash && !aVisual.stop && !aVisual.snapshot &&
               !aVisual.camera && !aVisual.rotate;
    return aVisual.form && aVisual.form < 0xff000000 && std::isfinite(aVisual.seconds) &&
           ValidTarget(aVisual.target) && (aVisual.facing == VisualTarget{} || ValidTarget(aVisual.facing)) &&
           !(aVisual.stop && aVisual.flash) && !(aVisual.snapshot && (aVisual.flash || aVisual.stop)) &&
           (aVisual.seconds >= 0.f || aVisual.seconds == -1.f) &&
           (aVisual.seconds != 0.f || aVisual.flash || aVisual.stop);
}

VisualTarget NameVisual(VisualAnchor aAnchor, uint32_t aHandle, ActorLife aLocal, std::span<const ActorSource> aSources,
                        ObjectId aObject)
{
    if (!aAnchor.form || !aHandle)
        return {};
    if (!aAnchor.character)
        return {{}, aObject};
    if (aAnchor.form == kPlayerRef)
        return {aLocal};
    if (aAnchor.copy != ActorLife{})
        return {aAnchor.copy};
    for (const auto& source : aSources)
        if (source.form == aAnchor.form && source.handle == aHandle)
            return {source.body};
    return {};
}

std::optional<WorldVisual> DescribeVisual(const VisualCue& aCue, VisualTarget aTarget, VisualTarget aFacing,
                                           bool aSnapshot)
{
    if (aCue.clear)
    {
        if (aSnapshot)
            return {};
        return WorldVisual{.stop = true};
    }
    // 34769. A negative lifetime lasts until stopped. A one-shot shader can start already finished.
    if (!std::isfinite(aCue.age) || aCue.age < 0.f || !std::isfinite(aCue.lifetime))
        return {};
    const bool flash = !aCue.stop && (aCue.finished || aCue.lifetime == 0.f);
    if ((aSnapshot && (flash || aCue.stop)) || (aCue.lifetime > 0.f && aCue.age >= aCue.lifetime))
        return {};
    const float seconds = aCue.lifetime < 0.f ? -1.f : aCue.lifetime - aCue.age;
    // In a party show the player's end of a stream is each viewer's own. Other actors stay named.
    if (aCue.viewer && *aCue.viewer != ActorLife{})
    {
        if (aTarget.body == *aCue.viewer)
            aTarget = {.viewer = true};
        if (aFacing.body == *aCue.viewer)
            aFacing = {.viewer = true};
    }
    WorldVisual visual{aTarget, aFacing, aCue.form, seconds, aCue.stop, flash, aSnapshot, aCue.camera, aCue.rotate,
                       aCue.subgraph};
    if (!ValidVisual(visual))
        return {};
    return visual;
}

bool ClearsEffects(const WorldVisual& aVisual)
{
    return aVisual == WorldVisual{.stop = true};
}

std::optional<ActionId> ClearAfter(std::span<const ActionId> aUnlanded)
{
    if (aUnlanded.empty())
        return {};
    return aUnlanded.back();
}

bool ClearDue(std::optional<ActionId> aAfter, std::span<const ActionId> aUnlanded)
{
    return !aAfter || std::ranges::find(aUnlanded, *aAfter) == aUnlanded.end();
}

bool SeesVisual(const WorldVisual& aVisual, bool aOnPlayer, ActorLife aViewer)
{
    return !aVisual.camera || !aOnPlayer || aVisual.target.body == aViewer;
}

bool SameVisual(const WorldVisual& aFirst, const WorldVisual& aSecond)
{
    return aFirst.target == aSecond.target && aFirst.form == aSecond.form;
}

VisualPlan DecideVisual(const Showing& aShowing, uint64_t aNow, bool aGone, bool aReady, uint64_t aModel)
{
    const auto& visual = aShowing.visual;
    if (aGone || aNow < aShowing.since)
        return {};
    if (visual.stop)
        return {VisualStep::Stop};
    const auto elapsed = aNow - aShowing.since;
    const float seconds = visual.seconds > 0.f ? visual.seconds - static_cast<float>(elapsed) / 1000.f : visual.seconds;
    if ((visual.flash && elapsed > 1000) || (visual.seconds > 0.f && seconds <= 0.f))
        return {};
    if (!aReady || aNow < aShowing.retry || (aShowing.shown && aModel == aShowing.model))
        return {VisualStep::Wait};
    return {VisualStep::Draw, seconds};
}
} // namespace Coop
