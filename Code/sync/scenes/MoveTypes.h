#pragma once
#include <scenes/SceneTypes.h>
#include <travel/TravelTypes.h>

namespace Coop
{
enum class GuestDestination : uint8_t
{
    MissingMover,
    Absolute,
    Marker
};
struct MoveOffset
{
    float x{}, y{}, z{}, pitch{}, yaw{};
    bool matchRotation{};
};

struct ScriptMovePlan
{
    PlayerPart part{PlayerPart::Ignore};
    bool setup{};
    WorldId world{};
    PlayerId player{};
    ActorLife body;
    std::optional<ActorKey> copy;
    [[nodiscard]] static ScriptMovePlan Route(const ScriptView& aView, const ScriptCause& aCause, bool aActive);
    [[nodiscard]] GuestDestination Guest(std::optional<ActorKey> aMover, bool aAbsolute) const;
    [[nodiscard]] GuestMove ToMarker(Destination aMarker, MoveOffset aOffset, float aPitch, float aYaw) const;
    [[nodiscard]] std::optional<bool> Publish(const std::optional<QueuedMove>& aBefore,
                                              const std::optional<QueuedMove>& aAfter) const;
};
} // namespace Coop
