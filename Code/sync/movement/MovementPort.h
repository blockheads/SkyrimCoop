#pragma once
#include <core/PlacementPort.h>
#include <movement/MovementTypes.h>
#include <span>

namespace Coop
{
struct MovementPort : PlacementPort
{
    ~MovementPort() override = default;
    // Unscaled duration of Skyrim's current frame in seconds, or zero when unavailable.
    [[nodiscard]] virtual float FrameSeconds() const = 0;
    [[nodiscard]] virtual std::optional<Location> ReadLocation(const ActorSource& aSource) const = 0;
    [[nodiscard]] virtual std::optional<Controller> ObserveController(WorldId aWorld, ActorLife aBody) const = 0;
    [[nodiscard]] virtual bool PlaceFallen(const FallenActor& aActor, const Location& aPlace) = 0;
    virtual void Place(const ActorKey& aKey, const Location& aPlace, bool aArrival) = 0;
    // This game's highest walkable ground under the body's centre and ends along aAt's yaw, near aAt's height.
    [[nodiscard]] virtual std::optional<float> GroundUnder(const ActorKey& aKey, const Location& aAt) const = 0;
    // This game has the cell attached, so a copy can be placed in it.
    [[nodiscard]] virtual bool Holds(SubjectId aCell) const = 0;
    // Two attached outdoor neighbours of one worldspace: Skyrim carries a walking body from one to the other (37352).
    [[nodiscard]] virtual bool Borders(SubjectId aFrom, SubjectId aTo) const = 0;
    // Either cell is known here to be an interior, loaded or not. A cell this game does not know is none.
    [[nodiscard]] virtual bool Indoors(SubjectId aFrom, SubjectId aTo) const = 0;
    // Replace the full set in subject order. A missing controller stops following its previous goal.
    virtual void SetDriveTargets(std::span<const DriveTarget> aTargets) = 0;
};
} // namespace Coop
