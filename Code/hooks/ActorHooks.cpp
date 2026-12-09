#include <CopyCombatGroups.h>
#include <Forms/BGSAction.h>
#include <Interface/ItemMenuWatch.h>
#include <Animation/ActorMediator.h>
#include <Animation/TESActionData.h>
#include <BSAnimationGraphManager.h>
#include <HookSwitch.h>
#include <BSCore/LockOrder.h>
#include <References.h>
#include <EquipManager.h>
#include <AI/AIProcess.h>
#include <Forms/SpellItem.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>
#include <Combat/WorldHits.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Memory.h>
#include <RefrInteraction.h>
#include <Forms/TESLevItem.h>
#include <Combat/CombatController.h>

#include <Papyrus/GuestScripts.h>
#include <Combat/HitOwnership.h>
#include <Combat/PartyAggro.h>
#include <magic/RemoveSpellEvent.h>

#include <TES.h>
#include <GuestNpcs.h>
#include <core/World.h>
#include <Bridges/PapyrusService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESRace.h>

#include <Effects/ValueModifierEffect.h>

#include <Misc/InventoryEntry.h>
#include <ExtraData/ExtraCount.h>
#include <Misc/ActorKnowledge.h>
#include <Crime.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraInteraction.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESObjectCELL.h>


#include <BSAnimationGraphManager.h>
#include <Havok/hkbStateMachine.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Forms/BGSOutfit.h>
#include <items/ScriptEquips.h>
#include <Forms/TESObjectARMO.h>


#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <RTTI.h>
#include <Utils.h>
#include <VersionDb.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Havok.h>
#include <Functions/Magic.h>
#include <Functions/Misc.h>
#include <Functions/References.h>
#include <MagicCalls.h>
#include <CharacterCalls.h>
#include <MovementCalls.h>
#include <WorldCalls.h>
#include <ItemCalls.h>
#include <ActorExtension.h>
namespace
{
// Actor::RemoveSpell (38717): this game's player's removal is sent.
struct RemoveActorSpell : Hooks::OnOwned<38717>
{
    static bool Hook(OwnedRef aOwned, MagicItem* apSpell)
    {
        const bool cResult = Real(aOwned.Get(), apSpell);
        if (cResult && ExtensionOf(*aOwned.Get())->IsPlayer())
        {
            RemoveSpellEvent removalEvent;
            removalEvent.TargetId = aOwned->formID;
            removalEvent.SpellId = apSpell->formID;
            World::Post(removalEvent);
        }
        return cResult;
    }

    // Skyrim's own removal, past this hook: not sent (Actor::RemoveSpell).
    static bool Plain(Actor* apActor, MagicItem* apSpell) { return Real(apActor, apSpell); }
};

struct CharacterConstructor : Hooks::Detour<40245>
{
    static Actor* Hook(Actor* apThis)
    {
        EMPTY_HOOK_PLACEHOLDER;

        Real(apThis);

        return apThis;
    }

    // Skyrim's own constructor, past this hook: an actor we make (Actor::New).
    static Actor* Plain(Actor* apThis)
    {
        return Real(apThis);
    }
};

struct CharacterConstructor2 : Hooks::Detour<40246>
{
    static Actor* Hook(Actor* apThis, uint8_t aUnk)
    {
        EMPTY_HOOK_PLACEHOLDER;

        Real(apThis, aUnk);

        return apThis;
    }
};

Hooks::Initializer s_actorHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<RemoveActorSpell>();
        Hooks::Install<CharacterConstructor>();
        Hooks::Install<CharacterConstructor2>();
    });
} // namespace

extern thread_local bool g_forceAnimation;

bool MagicCalls::RemoveSpell(Actor& aActor, MagicItem* apSpell) noexcept
{
    if (!apSpell)
    {
        spdlog::error("{}: : apSpell is null", __FUNCTION__);
        return false;
    }
    return ::RemoveActorSpell::Plain(&aActor, apSpell);
}

GamePtr<Actor> CharacterCalls::New() noexcept
{
    auto* const pActor = Memory::Allocate<Actor>();

    ::CharacterConstructor::Plain(pActor);

    return {pActor};
}
