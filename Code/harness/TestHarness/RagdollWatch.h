#pragma once

#include <cstdint>
#include <vector>

// Who adds this game's player's ragdoll to the physics world: each call of the add visitor (32953, graph vfunc 2) that
// put one of its graphs' ragdoll in (out before, in after), by the caller's address (an RVA in SkyrimSE.exe).
namespace TestHarness::RagdollWatch
{
struct Add
{
    uint64_t Tick; // GetTickCount64
    uintptr_t CallerRva;
};
} // namespace TestHarness::RagdollWatch
