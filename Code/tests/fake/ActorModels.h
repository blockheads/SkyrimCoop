#pragma once
#include <cstdint>
#include <engine/Animation/GraphModel.h>

namespace Coop::Tests
{
// Skyrim's player has two roots. The camera can switch between them without rebuilding either.
struct ActorModels
{
    uint32_t formID{0x14};
    bool firstPerson{true};
    uint64_t hands{1}, body{2};
    [[nodiscard]] const void* Get3D1(bool aFirst) const { return aFirst ? &hands : &body; }
    [[nodiscard]] const void* GetNiNode() const { return Get3D1(firstPerson); }
};
} // namespace Coop::Tests
