#include <scenes/MoveTypes.h>
#include <scenes/rules/Screen.h>

namespace Coop
{
ScriptMovePlan ScriptMovePlan::Route(const ScriptView& aView, const ScriptCause& aCause, bool aActive)
{
    const auto part = SceneSource{aCause}.Part(aView, 0x14, true);
    if (!aActive || part == PlayerPart::Original || part == PlayerPart::Ignore)
        return {};
    ScriptMovePlan plan{part, aCause.setup, aView.world};
    if (part == PlayerPart::Guest)
        if (const auto* actor = aView.Member(ScreenAudience(aCause, aView.local)))
        {
            plan.player = actor->player;
            plan.body = actor->body;
            plan.copy = actor->copy;
        }
    return plan;
}

GuestDestination ScriptMovePlan::Guest(std::optional<ActorKey> aMover, bool aAbsolute) const
{
    if (!copy || aMover != copy)
        return GuestDestination::MissingMover;
    return aAbsolute ? GuestDestination::Absolute : GuestDestination::Marker;
}

GuestMove ScriptMovePlan::ToMarker(Destination aMarker, MoveOffset aOffset, float aPitch, float aYaw) const
{
    auto& place = aMarker.place;
    place.x += aOffset.x;
    place.y += aOffset.y;
    place.z += aOffset.z;
    place.yaw = (aOffset.matchRotation ? place.yaw : aYaw) + aOffset.yaw;
    place.pitch = (aOffset.matchRotation ? place.pitch : aPitch) + aOffset.pitch;
    return {world, player, body, aMarker};
}

std::optional<bool> ScriptMovePlan::Publish(const std::optional<QueuedMove>& aBefore,
                                            const std::optional<QueuedMove>& aAfter) const
{
    if (!aAfter || aAfter == aBefore || aAfter->marker || aAfter->door || (part != PlayerPart::Party && !setup))
        return {};
    return part == PlayerPart::Party;
}
} // namespace Coop
