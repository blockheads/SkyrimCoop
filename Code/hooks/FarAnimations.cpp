#include <FarAnimations.h>

#include <animation/ClipHolds.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <NetImmerse/NiNode.h>
#include <TESObjectREFR.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>


namespace
{
ClipHolds<const void*> s_holds; // by the object's 3D (its fade node)

// BSFadeNode::IsFadedIn (our name, 19384): an object's graph is updated (UpdateAnimationJob 19204) only while it is.
struct IsFadedIn : Hooks::Detour<19384>
{
    static bool Hook(const void* apFadeNode)
    {
        return Real(apFadeNode) || s_holds.Held(apFadeNode, std::chrono::steady_clock::now());
    }
};

Hooks::Initializer s_farAnimationHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<IsFadedIn>();
});
} // namespace

void FarAnimations::Hold(TESObjectREFR& aObject) noexcept
{
    const void* cp3D = aObject.GetNiNode();
    if (!cp3D)
        return;
    s_holds.Hold(cp3D, std::chrono::steady_clock::now());
}
