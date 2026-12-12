#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Forms/SpellItem.h>
#include <Functions/Core.h>
#include <Functions/Magic.h>
#include <Havok/Ragdoll.h>
#include <Magic/MagicCaster.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/Outfit.h>
#include <adapters/Death/PlayerDeath.h>
#include <adapters/Saves/Progress.h>
#include <array>

namespace Coop::Native
{
namespace
{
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
    player->Resurrect(false);
    RestoreAbilities(*player);
    player->DoReset3D(true);
    player->flags2 |= Actor::ActorFlags::SHOULD_ANIM_GRAPH_UPDATE;
    if (!twoHanded)
        RestoreHand(*player, 0, hands[0], false);
    RestoreHand(*player, 1, hands[1], twoHanded);
    if (auto* camera = PlayerCamera::Get(); camera && camera->state && camera->state->id == TESCameraState::kBleedout)
        camera->LeaveBleedout(false);
    SignalProgress();
    return true;
}

bool PlayerDeath::RemoveRagdoll()
{
    auto* player = PlayerCharacter::Get();
    return player && !player->IsDead() && QueueRagdollOutOfWorld(*player);
}
} // namespace Coop::Native
