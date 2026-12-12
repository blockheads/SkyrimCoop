#pragma once
#include <Values/ActorMotion.h>
#include <core/ActorTypes.h>
#include <optional>

namespace Coop
{
struct MovementReport
{
    ActorSample sample;
    std::optional<MotionChange> edit;
};

struct Controller
{
    ActorKey key;
    Location place;
};
enum class TravelStep : uint8_t
{
    Hold,
    Place,
    Drive
};

} // namespace Coop
