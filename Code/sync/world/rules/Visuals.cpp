#include <cmath>
#include <world/rules/Activation.h>
#include <world/rules/Visuals.h>

#include <algorithm>

namespace Coop
{
namespace
{
bool ValidTarget(VisualTarget aTarget)
{
    if (aTarget.viewer)
        return aTarget.body == ActorLife{} && aTarget.object == ObjectId{};
    if (aTarget.object != ObjectId{})
        return aTarget.body == ActorLife{} && aTarget.object.form != 0x14 && ValidObject(aTarget.object);
    return aTarget.body.actor != SubjectId{} && aTarget.body.life != LifeId{};
}
} // namespace

bool RelayVisual(bool aHost, bool aInterpreting, bool aScript, bool aPersonal, bool aSetup)
{
    return aHost && !aSetup && !aPersonal && (aScript || aInterpreting);
}

bool ValidVisual(const WorldVisual& aVisual)
{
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
    if (aAnchor.form == 0x14)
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

bool KeepExistingVisual(const WorldVisual& aVisual, std::span<const uint32_t> aPlaying)
{
    return aVisual.snapshot && std::ranges::find(aPlaying, aVisual.form) != aPlaying.end();
}

bool CaptureVisual(bool aHost, const VisualCue& aCue)
{
    return aHost && aCue.target && (aCue.form || !aCue.subgraph.empty());
}

bool ScanWorldVisuals(bool aInitial, bool aJoining)
{
    return aInitial || aJoining;
}

std::optional<VisualCue> RetainedVisual(VisualCue aSeen, bool aInitial, const VisualCue* apKnown,
                                        std::span<const VisualCue> aQueued)
{
    if ((!aInitial && !apKnown) || aSeen.finished || aSeen.lifetime == 0.f)
        return {};
    for (const auto& edit : aQueued)
        if (edit.target == aSeen.target && edit.form == aSeen.form)
            return {};
    if (apKnown)
    {
        aSeen.camera = apKnown->camera;
        aSeen.rotate = apKnown->rotate;
        aSeen.viewer = apKnown->viewer;
    }
    return aSeen;
}

VisualCue AttributeVisual(VisualCue aCue, ActorLife aLocal, const VisualCue* apKnown)
{
    if (aCue.viewer == ActorLife{})
        aCue.viewer = aLocal;
    if (aCue.stop && apKnown)
        aCue.viewer = apKnown->viewer;
    return aCue;
}

VisualDelivery DeliverVisual(const WorldVisual& aVisual, bool aJoining)
{
    return {aVisual.stop, !aVisual.stop && !aVisual.flash, aVisual.flash && aJoining};
}

VisualAddress ResolveVisualTarget(VisualTarget aTarget, ActorLife aLocal, const std::optional<ObjectAddress>& aHere)
{
    if (aTarget.viewer)
        return {.player = true};
    if (aTarget.body != ActorLife{})
        return aTarget.body == aLocal ? VisualAddress{.player = true} : VisualAddress{aTarget.body};
    if (aTarget.object.birth == ActionId{})
        return {.form = aTarget.object.form};
    if (!aHere)
        return {};
    return {.form = aHere->form, .handle = aHere->handle};
}

VisualInspection InspectVisual(Showing aShowing, VisualAddress aTarget, const CopyView& aView,
                                bool aKnownObject, const std::set<uint32_t>& aAppeared, uint64_t aNow)
{
    const auto& visual = aShowing.visual;
    const auto body = visual.target.body;
    bool ready = aTarget != VisualAddress{};
    bool gone = visual.target.object.birth != ActionId{} && !aKnownObject;
    uint64_t model{};
    if (aTarget.copy != ActorLife{})
    {
        const auto it = aView.actors.find(body.actor);
        const auto* actor = it == aView.actors.end() ? nullptr : &it->second;
        gone = gone || aView.retired.contains({body.actor, body.life}) || (actor && actor->record.actor.body != body);
        ready = actor && actor->ready && actor->binding && actor->binding->body == body;
        if (ready)
            model = actor->binding->model;
    }
    if (aAppeared.contains(aTarget.player ? 0x14 : aTarget.form))
    {
        aShowing.shown = false;
        aShowing.retry = 0;
    }
    const auto plan = DecideVisual(aShowing, aNow, gone, ready, model);
    return {std::move(aShowing), plan, model};
}

std::optional<Showing> AfterDraw(Showing aShowing, bool aSuccess, uint64_t aModel, uint64_t aNow)
{
    if (!aSuccess)
        aShowing.retry = aNow + 250;
    else
    {
        if (aShowing.visual.flash)
            return {};
        aShowing.shown = true;
        aShowing.retry = 0;
        aShowing.model = aModel;
        aShowing.visual.snapshot = true;
    }
    return aShowing;
}

std::optional<WorldVisual> StopOnExit(const Showing& aShowing, bool aReplaced)
{
    if (aReplaced || !aShowing.shown)
        return {};
    auto stop = aShowing.visual;
    stop.stop = true;
    return stop;
}
} // namespace Coop
