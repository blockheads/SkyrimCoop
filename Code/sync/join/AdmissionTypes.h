#pragma once
#include <Values/Admission.h>
#include <join/InstallTypes.h>

namespace Coop
{
enum class CharacterSourceRow : uint8_t
{
    Host,
    Local,
    Current,
    Created
};

// Keep the local choice across host loads. The account comes from this game's session.
struct GuestChoice
{
    WorldId world{};
    StoryId story{};
    CharacterLabel shown;
    uint64_t account{};
};

struct PickRow
{
    CharacterLabel shown;
    CharacterSourceRow source{};
    bool operator==(const PickRow&) const = default;
};
enum class VisitPath : uint8_t
{
    Joining,
    AwaitingWorld,
    Following
};

} // namespace Coop
