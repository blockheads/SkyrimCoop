#include "TestHarness/RagdollWatch.h"

#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/Ragdoll.h>
#include <BSAnimationGraphManager.h>
#include <PlayerCharacter.h>
#include <Utils.h>

#include <intrin.h>
#include <mutex>
#include <Functions/Core.h>
#include <Functions/Havok.h>

namespace TestHarness::RagdollWatch
{
namespace
{
std::mutex s_lock;
std::vector<Add> s_adds;
std::vector<Add> s_readds;

// AnimationGraphVisitor_AddRagdollToWorld (32953): (result, graph pointer slot), the graph's vfunc 2 unless one failed.

// The player's graph's ragdoll, its first body in a world: what an add changes.
bool PlayersRagdollInWorld(const BShkbAnimationGraph* apGraph, bool& aInWorld) noexcept
{
    if (!apGraph || !apGraph->holder || apGraph->holder != PlayerCharacter::Get())
        return false;
    const hkbRagdollDriver* pDriver = apGraph->character.ragdollDriver;
    const hkpRigidBody* pFirst = pDriver && pDriver->ragdoll && pDriver->ragdoll->rigidBodyCount > 0 ? pDriver->ragdoll->rigidBodies[0] : nullptr;
    if (!pFirst)
        return false;
    aInWorld = pFirst->world != nullptr;
    return true;
}

// Counted only if the call put the player's ragdoll in the world (it was out before, in after).
void CountIfAdded(std::vector<Add>& aInto, const BShkbAnimationGraph* apGraph, bool aWatched, bool aBefore, uintptr_t aCallerRva) noexcept
{
    bool after = false;
    if (!aWatched || aBefore || !PlayersRagdollInWorld(apGraph, after) || !after)
        return;
    std::scoped_lock _{s_lock};
    if (aInto.size() < 256)
        aInto.push_back({GetTickCount64(), aCallerRva});
}

struct AddVisitor : Hooks::Detour<32953>
{
    static uint32_t Hook(uint8_t* apResult, BShkbAnimationGraph** appGraph)
    {
        const auto cCaller = reinterpret_cast<uintptr_t>(_ReturnAddress()) - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const BShkbAnimationGraph* pGraph = appGraph ? *appGraph : nullptr;
        bool before = false;
        const bool cWatched = PlayersRagdollInWorld(pGraph, before);
        const uint32_t cResult = Real(apResult, appGraph);
        CountIfAdded(s_adds, pGraph, cWatched, before, cCaller);
        return cResult;
    }
};

// BShkbAnimationGraph::UpdateRagdollPrePhysics (63562): (graph, two floats, scratch), as listener 63551 calls it.

struct PrePhysics : Hooks::Detour<63562>
{
    static char Hook(BShkbAnimationGraph* apGraph, float aA, float aB, void* apScratch)
    {
        bool before = false;
        const bool cWatched = PlayersRagdollInWorld(apGraph, before);
        const char cResult = Real(apGraph, aA, aB, apScratch);
        CountIfAdded(s_readds, apGraph, cWatched, before, 0);
        return cResult;
    }
};

Hooks::Initializer s_ragdollWatchHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<AddVisitor>();
    Hooks::Install<PrePhysics>();
});
} // namespace

} // namespace TestHarness::RagdollWatch
