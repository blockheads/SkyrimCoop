
#include <References.h>

#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>


#include <ActorActions.h>
#include <Animation/ActorMediator.h>
#include <Animation/TESActionData.h>

#include <Misc/BSFixedString.h>
#include <Misc/ActorState.h>

#include <Havok/BShkbAnimationGraph.h>
#include <Havok/BSSynchronizedClipGenerator.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkCharacterController.h>

#include <Utils.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>

ActorMediator* ActorMediator::Get() noexcept
{
    POINTER_SKYRIMSE(ActorMediator*, s_actorMediator, 403567);

    return *s_actorMediator.Get();
}

ActionInput::ActionInput(uint32_t aParam1, Actor* apActor, BGSAction* apAction, TESObjectREFR* apTarget)
    : actor(apActor), target(apTarget), action(apAction), unkInput(aParam1)
{
    // skip vtable as we never use this directly
}

void ActionInput::Release()
{
    actor.Release();
    target.Release();
}

ActionOutput::ActionOutput()
    : eventName(""), targetEventName("")
{
    // skip vtable as we never use this directly
}

void ActionOutput::Release()
{
    eventName.Release();
    targetEventName.Release();
}

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): padding
BGSActionData::BGSActionData(uint32_t aParam1, Actor* apActor, BGSAction* apAction, TESObjectREFR* apTarget)
    : ActionInput(aParam1, apActor, apAction, apTarget)
{
    // skip vtable as we never use this directly
}

TESActionData::TESActionData(uint32_t aParam1, Actor* apActor, BGSAction* apAction, TESObjectREFR* apTarget)
    : BGSActionData(aParam1, apActor, apAction, apTarget)
{
    POINTER_SKYRIMSE(void*, s_vtbl, 188603);

    someFlag = false;

    *reinterpret_cast<void**>(this) = s_vtbl.Get();
}

TESActionData::~TESActionData()
{
    ActionOutput::Release();
    ActionInput::Release();
}
