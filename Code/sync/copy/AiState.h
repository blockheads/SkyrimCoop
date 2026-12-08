#pragma once

#include <cstdint>

// What a copy's AI decides (Code/engine/Copy/AiState.cpp does it in Skyrim).
namespace CopyAi
{
enum class PackageStep : uint8_t
{
    Keep,
    PutOwners,
    DoNothing,
};

// A copy picks no package (copy contract): it runs its owner's when that is loaded, else the engine's do-nothing one.
// aRunsDoNothing: its running slot holds a do-nothing package; aNamesOne: the engine still names a current one.
[[nodiscard]] constexpr PackageStep NextPackage(bool aHasProcess, bool aOwnersLoaded, bool aRunsOwners, bool aRunsDoNothing,
                                                bool aNamesOne) noexcept
{
    if (!aHasProcess)
        return PackageStep::Keep;
    if (aOwnersLoaded)
        return aRunsOwners ? PackageStep::Keep : PackageStep::PutOwners;
    return aRunsDoNothing && !aNamesOne ? PackageStep::Keep : PackageStep::DoNothing;
}
} // namespace CopyAi
