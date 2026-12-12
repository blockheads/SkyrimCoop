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
struct PickRow
{
    CharacterLabel shown;
    CharacterSourceRow source{};
    bool operator==(const PickRow&) const = default;
};
} // namespace Coop
