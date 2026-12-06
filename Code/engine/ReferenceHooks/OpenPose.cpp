// An open/close form posed at once (snap) rests where a played Open or Close ends, as on a game that watched it play
// (docs/re/systems/animation-objects.md, "A snapped door").
#include <HookSwitch.h>
#include <OpenPose.h>
#include <TESObjectREFR.h>

#include <NetImmerse/NiAVObject.h>
#include <NetImmerse/NiControllerSequence.h>
#include <NetImmerse/NiNode.h>
#include <NetImmerse/NiUpdateData.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

bool NiControllerSequence::Activate(uint8_t aPriority, bool aStartOver, float aWeight, float aEaseIn) noexcept
{
    using TActivate = bool(NiControllerSequence*, uint8_t, bool, float, float, NiControllerSequence*, bool);
    POINTER_SKYRIMSE(TActivate, s_activate, 72463);
    return s_activate.Get()(this, aPriority, aStartOver, aWeight, aEaseIn, nullptr, false);
}

bool NiControllerSequence::Deactivate() noexcept
{
    using TDeactivate = bool(NiControllerSequence*, float, bool);
    return reinterpret_cast<TDeactivate*>(vtable[0x25])(this, 0.f, false);
}

namespace
{
// TESObjectREFR::PlayAnimation_Impl (14297) (ref, manager, to, from, snap), from SetOpenState (14287) and OpenOrClose
// (14284). Snapped, it poses `from` at its begin key, which an asset's `to` end key can miss (RuinsWoodDoor01's Close
// begins 0.0114 rad short of Open's end).
using TPlayAnimation = uint64_t(TESObjectREFR*, void*, NiControllerSequence*, NiControllerSequence*, bool);
TPlayAnimation* RealPlayAnimation = nullptr;

// `to` at its end key: Update (72460) starts it at time + offset, clamped to the end (72474).
void PoseAtEnd(TESObjectREFR& aRef, NiControllerSequence& aTo) noexcept
{
    NiAVObject* p3D = aRef.GetNiNode();
    const auto cOffset = OpenPose::EndOffset(aTo.cycleType, aTo.frequency, aTo.endKeyTime);
    if (!p3D || !cOffset || aTo.state != NiControllerSequence::kInactive || !aTo.Activate(0, false, 1.f, 0.f))
        return;
    aTo.offset = *cOffset;
    p3D->Update(NiUpdateData::kDirty);
    aTo.Deactivate();
    // BSFadeNode::UpdateCollisionObject (78383): its collision follows, as the snap's own.
    using TUpdateCollision = void(NiAVObject*, bool);
    POINTER_SKYRIMSE(TUpdateCollision, s_updateCollision, 78383);
    s_updateCollision.Get()(p3D, true);
}

uint64_t HookPlayAnimation(TESObjectREFR* apRef, void* apManager, NiControllerSequence* apTo, NiControllerSequence* apFrom, bool aSnap)
{
    const uint64_t cResult = RealPlayAnimation(apRef, apManager, apTo, apFrom, aSnap);
    if (aSnap && apRef && apTo)
        PoseAtEnd(*apRef, *apTo);
    return cResult;
}

Hooks::Initializer s_openPoseHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(14297, &RealPlayAnimation, HookPlayAnimation);
    });
} // namespace
