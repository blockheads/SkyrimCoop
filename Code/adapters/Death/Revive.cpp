#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Forms/SpellItem.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Functions/Magic.h>
#include <Functions/References.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkCharacterController.h>
#include <Magic/MagicCaster.h>
#include <Misc/MiddleProcess.h>
#include <PlayerCharacter.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Outfit.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Death/PlayerDeath.h>
#include <adapters/Saves/Progress.h>
#include <array>
#include <death/DeathCallbacks.h>

namespace Coop::Native
{
namespace
{
thread_local Actor* s_reviving{};

void StandCaster(Actor& aActor)
{
    // Only the dispel visitor in our synchronous resurrection may spare this caster's summons.
    const ScopedSet hold(s_reviving, &aActor);
    ENGINE_FUNCTION(resurrect, 37321);
    resurrect(&aActor, false);
}

void PreparePlayerCaster(PlayerCharacter& aPlayer)
{
    // Match 40491 from InitHavok onwards. 37171 reuses an existing controller or makes
    // one after travel. Death set a flag on the old one that a fresh one starts without.
    ENGINE_FUNCTION(initHavok, 37308);
    initHavok(&aPlayer);
    const auto* middle = aPlayer.currentProcess ? aPlayer.currentProcess->middleProcess : nullptr;
    auto* camera = PlayerCamera::Get();
    if (auto* controller = middle ? middle->charController : nullptr)
    {
        controller->flags &= ~bhkCharacterController::kKeepVerticalInput;
        if (camera)
        {
            uint32_t filter{};
            controller->GetCollisionFilterInfo(filter);
            ENGINE_FUNCTION(refresh, 50830);
            refresh(camera, filter >> 16);
        }
    }
    else if (camera)
    {
        ENGINE_FUNCTION(clear, 50831);
        clear(camera);
    }
}

struct Hand
{
    TESForm* item{};
    uint32_t form{};
};

void RestoreHand(PlayerCharacter& aPlayer, uint32_t aHand, Hand aBefore, bool aTwoHanded)
{
    auto* manager = EquipManager::Get();
    if (!manager || !aBefore.item || TESForm::GetById(aBefore.form) != aBefore.item ||
        (aPlayer.currentProcess && aPlayer.currentProcess->equippedObject[aHand] == aBefore.item))
        return;
    if (aBefore.item->formType == FormType::Spell)
    {
        ENGINE_FUNCTION(select, 38896);
        select(manager, &aPlayer, aBefore.item, aHand);
        return;
    }
    // 37321 emptied the hand, leaving the worn mark. Never add inventory to fix it.
    const auto& slots = DefaultObjectManager::Get();
    TESForm* slot = nullptr;
    if (!aTwoHanded && aBefore.item->formType == FormType::Weapon)
        slot = aHand ? slots.rightEquipSlot : slots.leftEquipSlot;
    ENGINE_FUNCTION(unequip, 38901);
    ENGINE_FUNCTION(equip, 38894);
    unequip(manager, &aPlayer, aBefore.item, nullptr, 1, slot, false, false, false, false, nullptr);
    if (TESForm::GetById(aBefore.form) == aBefore.item)
        equip(manager, &aPlayer, aBefore.item, nullptr, 1, slot, false, false, false, false);
}

void RestoreAbilities(PlayerCharacter& aPlayer)
{
    aPlayer.CastPermanentMagic(false, true, true, true);
    aPlayer.CastPermanentMagic(true, false, false, false);
    aPlayer.ApplyPerksFromBase();
    if (auto* caster = aPlayer.GetMagicCaster(MagicSystem::INSTANT))
    {
        // 38753 covers the base, race and aliases. Added abilities need the same permanent cast.
        ENGINE_FUNCTION(permanent, 34402);
        const auto count = aPlayer.addedSpells.size;
        for (uint32_t i = 0; i < count && i < aPlayer.addedSpells.size; ++i)
            if (auto* spell = aPlayer.addedSpells.Get(i))
                permanent(caster, spell, true);
    }
}
} // namespace

const Actor* PlayerDeath::Reviving()
{
    return s_reviving;
}

bool PlayerDeath::RestoreDeath()
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess || !player->GetNiNode())
        return false;
    // A loaded guest inherits the living host's native body. No killer, rewards or new death event.
    if (!player->IsDead())
        player->KillImpl(nullptr, 100.f, false, true);
    return true;
}

bool PlayerDeath::Revive()
{
    auto* player = PlayerCharacter::Get();
    if (!player || !player->currentProcess || !player->IsDead() || !player->GetNiNode())
        return false;
    std::array<Hand, 2> hands{};
    for (uint32_t i = 0; i < hands.size(); ++i)
        if (auto* item = player->currentProcess->equippedObject[i])
            hands[i] = {item, item->formID};
    const bool twoHanded = hands[0].item == hands[1].item && BothSlots(hands[0].item);
    if (DeathCallbacks::KeepsProcess(HasCommands(*player)))
    {
        // 40491 destroys the process containing the command list and active effects.
        PreparePlayerCaster(*player);
        StandCaster(*player);
        ENGINE_FUNCTION(finish, 20103);
        finish(player);
    }
    else
        player->Resurrect(false);
    RestoreAbilities(*player);
    player->DoReset3D(true);
    player->flags2 |= Actor::ActorFlags::SHOULD_ANIM_GRAPH_UPDATE;
    if (!twoHanded)
        RestoreHand(*player, 0, hands[0], false);
    RestoreHand(*player, 1, hands[1], twoHanded);
    // Spectating can have pushed another view above bleedout. 50824 handles both cases.
    if (auto* camera = PlayerCamera::Get(); camera && camera->state)
        camera->LeaveBleedout(false);
    SignalProgress();
    return true;
}

void PlayerDeath::ReturnCaster(const ActorKey& aCopy, ActorLife aNext)
{
    const auto ref = m_copies.ResolvePlayer(aCopy);
    auto* actor = ref.Get();
    if (!actor)
        return;
    const bool commands = HasCommands(*actor);
    const bool dead = commands && actor->IsDead();
    auto next = DeathCallbacks::Caster(commands, dead);
    if (next == CasterRecovery::Stand)
    {
        StandCaster(*actor);
        next = DeathCallbacks::Caster(commands, dead, actor->IsDead());
    }
    if (next == CasterRecovery::Stop)
        return;
    if (next == CasterRecovery::RestoreGraph)
    {
        actor->flags2 |= Actor::ActorFlags::SHOULD_ANIM_GRAPH_UPDATE;
        static_cast<void>(QueueRagdollOutOfWorld(*actor));
    }
    m_copies.RenewPlayer(aCopy, aNext);
}

bool PlayerDeath::RemoveRagdoll()
{
    auto* player = PlayerCharacter::Get();
    return player && !player->IsDead() && QueueRagdollOutOfWorld(*player);
}
} // namespace Coop::Native
