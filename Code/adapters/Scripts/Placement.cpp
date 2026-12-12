#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Misc/GameVM.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Scripts/Dispatch.h>
#include <adapters/World/WorldRefs.h>

namespace Coop::Native
{
CreatedReference Dispatch::PlaceAtPlayer(const ActorKey& aPlayer, const ScriptPlacement& aWhat)
{
    const auto active = Active();
    auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!active || active->View()->world != aPlayer.world || !vm)
        return {};
    const auto player = m_actors.Resolve(aPlayer);
    auto* self = player.Get();
    const auto* cell = self ? self->GetParentCellEx() : nullptr;
    auto* base = TESForm::GetById(aWhat.base);
    if (!cell || !cell->IsFullyLoaded() || self->IsDead() || !base || base->IsTemporary() || base->IsDeleted())
        return {};

    // These are Skyrim's own callbacks. Leave the normal 13723 observation and actor census enabled.
    const bool isStatic = base->formType == FormType::Static;
    TESObjectREFR* made{};
    if (aWhat.actor)
    {
        if (base->formType != FormType::Npc)
            return {};
        ENGINE_FUNCTION(placeActor, 56204);
        made = placeActor(vm, 0, self, static_cast<TESNPC*>(base), aWhat.level, nullptr);
    }
    else
    {
        if (base->formType != FormType::Npc && !WorldRefs::Placeable(*base))
            return {};
        ENGINE_FUNCTION(place, 56203);
        made = place(vm, 0, self, base, aWhat.count, aWhat.persistent, aWhat.disabled);
    }
    if (!made || made->IsDeleted())
        return {};
    return {{made->formID, made->GetHandle().handle.iBits}, made->formType == Actor::Type, isStatic};
}

void Dispatch::DiscardPlacement(const CreatedReference& aCreated)
{
    const auto [form, handle] = aCreated.address;
    if (!handle || form < 0xff000000)
        return;
    if (aCreated.actor)
    {
        const Reference target(handle, nullptr, form);
        if (auto* actor = target.Get())
            static_cast<void>(m_actors.DeleteSpawned(*actor));
        return;
    }
    const HeldObject held(aCreated.address);
    auto* object = held.Get();
    if (!object || !object->IsTemporary() || object->IsDeleted())
        return;
    if (!object->IsDisabled())
        object->DisableImpl();
    if (const HeldObject current(aCreated.address); current.Get() == object && !object->IsDeleted())
        object->SetDelete(true);
}

bool Dispatch::ReturnPlacement(WaitingStack aStack, const LocalPlacement& aReference)
{
    auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    if (!vm || reinterpret_cast<uintptr_t>(vm) != aStack.vm)
        return false;
    BSScript::Variable result;
    if (aReference.actor)
    {
        const auto copy = m_actors.Resolve(*aReference.actor);
        if (auto* actor = copy.Get())
            result.SetForm(actor, vm);
    }
    else if (aReference.object.handle)
    {
        const HeldObject held(aReference.object);
        if (auto* ref = held.Get(); ref && !ref->IsDeleted())
            result.SetForm(ref, vm);
    }
    // None on departure or if a local handle ceased to name the selected reference.
    const bool available = result.GetObject() != nullptr;
    return vm->ReturnToStack(aStack.number, aStack.instance, result) && available;
}
} // namespace Coop::Native
