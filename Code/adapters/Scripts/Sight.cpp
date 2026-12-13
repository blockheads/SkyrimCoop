#include <Misc/GameVM.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Scripts/CallScope.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/Scripts/Players.h>
#include <core/ProfileTypes.h>

namespace Coop::Native
{
namespace
{
struct LosPoll
{
    SkyrimVM& vm;
    LosRegistration* initial{};
    uint32_t slot{};
};
thread_local LosPoll* s_poll;

bool Visible(Actor* apViewer, TESObjectREFR* apTarget)
{
    bool used{};
    return apViewer && apTarget && !apTarget->IsDeleted() && apViewer->HasLineOfSight(apTarget, used);
}
} // namespace

std::optional<bool> Dispatch::See(SightTarget aTarget, const std::optional<ActorKey>& aCopy)
{
    const Profile::ActorCalls::Measure timer(Profile::ActorCalls::sight);
    auto* player = PlayerCharacter::Get();
    if (!Active() || !player)
        return {};
    if (aCopy)
    {
        const auto actor = m_actors.Resolve(*aCopy);
        if (!actor.Get() || !actor.Get()->GetNiNode())
            return false;
        return Visible(player, actor.Get());
    }
    if (!aTarget.placed)
        return Visible(player, player);
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aTarget.placed));
    // A placed form can survive outside the loaded grid. An XMarker in a loaded cell needs no mesh.
    ENGINE_FUNCTION(loaded, 13308);
    auto* world = TES::Get();
    if (!ref || !world || !ref->parentCell || !loaded(world, ref->parentCell, false))
        return false;
    return Visible(player, ref);
}

void Dispatch::Resume(WaitingStack aStack, bool aSees)
{
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!vm || Papyrus::Key(vm) != aStack.vm)
        return;
    BSScript::Variable result;
    result.Set(aSees);
    vm->ReturnToStack(aStack.number, aStack.instance, result);
}

bool Dispatch::Registration(Actor* apViewer, TESObjectREFR* apTarget, BSScript::IVirtualMachine* apVm, uint32_t aStack,
                            Engine::SignatureOf<53830>* apReal)
{
    // 53830 refuses a non-actor target for every actor except the singleton player.
    if (apViewer && apTarget && apViewer != PlayerCharacter::Get())
        if (const auto calls = Active())
        {
            const auto view = calls->View();
            const auto* viewer = SpatialQuestion::Player(*view, apViewer->formID);
            if (view->host == view->local && viewer && viewer->copy && viewer->copy == m_actors.Key(apViewer))
                return true;
        }
    return apReal(apViewer, apTarget, apVm, aStack);
}

uint64_t Dispatch::Poll(SkyrimVM* apVm, Engine::SignatureOf<54037>* apReal)
{
    LosPoll poll{*apVm};
    const ScopedSet scope(s_poll, &poll);
    const auto result = apReal(apVm);
    // 54037 stops after a camera check. Leave a never-polled registration eligible for either first event.
    if (poll.initial && poll.slot < apVm->losCount && apVm->losRegistrations[poll.slot] == poll.initial)
        poll.initial->lastState = 0;
    return result;
}

bool Dispatch::Check(Actor* apViewer, TESObjectREFR* apTarget, bool& aUsed, Engine::SignatureOf<53829>* apReal)
{
    auto* poll = s_poll;
    if (!poll || !apViewer || !apTarget || poll->vm.losIndex >= poll->vm.losCount)
        return apReal(apViewer, apTarget, aUsed);
    const auto index = poll->vm.losIndex;
    auto* entry = poll->vm.losRegistrations[index];
    if (!entry || entry->viewer != apViewer->formID || entry->target != apTarget->formID)
        return apReal(apViewer, apTarget, aUsed);
    const auto calls = Active();
    if (!calls)
        return apReal(apViewer, apTarget, aUsed);
    const auto view = calls->View();
    if (view->local != view->host)
        return apReal(apViewer, apTarget, aUsed);
    const ScopedSet<LosPoll*> nested(s_poll, nullptr);
    const auto only = ScriptQuestion::Registration(*view, entry->handle);
    const auto* viewer = SpatialQuestion::Player(*view, entry->viewer);
    if (!viewer)
    {
        if (entry->target != 0x14)
            return apReal(apViewer, apTarget, aUsed);
        aUsed = false;
        return Measure(m_actors, *view, only, SpatialTest::Sight, [&](Actor* actor) {
            bool used{};
            const bool seen = apReal(apViewer, actor, used);
            aUsed |= used;
            return seen;
        }) != 0.;
    }
    if (viewer->copy && m_actors.Key(apViewer) != viewer->copy)
        return apReal(apViewer, apTarget, aUsed);

    const SightQuestion question{SightQuestion::Target(*view, entry->target), only};
    const auto* own = SpatialQuestion::Player(*view, 0x14);
    aUsed = false;
    const bool local = own && question.Asks(*own) && apReal(PlayerCharacter::Get(), apTarget, aUsed);
    if (const auto answer = calls->sight.Read(*view, question, local))
        return *answer;

    // Repeat the previous result. For an initial unknown, suppress the first edge for this poll only.
    aUsed = true;
    if (!entry->lastState)
    {
        poll->slot = index;
        poll->initial = entry;
        entry->lastState = 2;
    }
    return entry->lastState == 1;
}
} // namespace Coop::Native
