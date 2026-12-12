#include <AI/AIProcess.h>
#include <Effects/ActiveEffect.h>
#include <Forms/EffectSetting.h>
#include <Magic/EffectItem.h>
#include <Misc/MiddleProcess.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Death/PlayerDeath.h>
#include <vector>

namespace Coop::Native
{
namespace
{
struct Command
{
    uint32_t handle;
    uint16_t effect;
};

bool Summon(const ActiveEffect* apEffect)
{
    if (!apEffect || (apEffect->uiFlags & ActiveEffect::kDispelled))
        return false;
    const auto* item = static_cast<const EffectItem*>(apEffect->pEffect);
    const auto* setting = item ? item->pEffectSetting : nullptr;
    return setting && (setting->eArchetype == EffectArchetypes::kSummonCreature ||
                       setting->eArchetype == EffectArchetypes::kReanimate);
}

ActiveEffect* FindCommand(const Actor& aCaster, Command aCommand)
{
    const auto* middle = aCaster.currentProcess ? aCaster.currentProcess->middleProcess : nullptr;
    if (middle)
        for (const auto& entry : middle->commandedActors)
            if (entry.handle == aCommand.handle && Summon(entry.pEffect) &&
                entry.pEffect->usUniqueID == aCommand.effect)
                return entry.pEffect;
    return nullptr;
}

ActiveEffect* FindSummon(Actor& aCaster, uint16_t aId)
{
    if (auto* effects = aCaster.GetActiveEffects())
        for (auto* effect : *effects)
            if (Summon(effect) && effect->usUniqueID == aId)
                return effect;
    return nullptr;
}
} // namespace

Actor* PlayerDeath::SummonCaster(const ActiveEffect* apEffect)
{
    // Only a live servant effect warrants a target lookup. Reanimate also lives on the caster.
    return Summon(apEffect) && apEffect->pTarget ? apEffect->pTarget->GetTargetAsActor() : nullptr;
}

bool PlayerDeath::Commands(const ActorKey& aCopy) const
{
    const auto ref = m_copies.ResolvePlayer(aCopy);
    return ref.Get() && HasCommands(*ref.Get());
}

bool PlayerDeath::HasCommands(Actor& aCaster)
{
    if (const auto* middle = aCaster.currentProcess ? aCaster.currentProcess->middleProcess : nullptr)
        for (const auto& entry : middle->commandedActors)
            if (Summon(entry.pEffect))
                return true;
    if (auto* effects = aCaster.GetActiveEffects())
        for (const auto* effect : *effects)
            if (Summon(effect))
                return true;
    return false;
}

void PlayerDeath::Dismiss(const ActorKey* apCopy)
{
    const auto ref = apCopy ? m_copies.ResolvePlayer(*apCopy) : Reference{};
    auto* caster = apCopy ? ref.Get() : PlayerCharacter::Get();
    if (!caster)
        return;
    // The command list gives us the handle for dismounting. A new servant can still have
    // only a caster effect. Dispel and detach can both run scripts.
    std::vector<Command> commands;
    std::vector<uint16_t> summons;
    if (const auto* middle = caster->currentProcess ? caster->currentProcess->middleProcess : nullptr)
        for (const auto& entry : middle->commandedActors)
            if (Summon(entry.pEffect))
                commands.push_back({entry.handle, entry.pEffect->usUniqueID});
    if (auto* effects = caster->GetActiveEffects())
        for (const auto* effect : *effects)
            if (Summon(effect))
                summons.push_back(effect->usUniqueID);
    for (const auto command : commands)
    {
        if (FindCommand(*caster, command))
            m_dismount(command.handle);
        if (auto* effect = FindCommand(*caster, command))
            effect->Dispel(true);
    }
    for (const auto id : summons)
        if (auto* effect = FindSummon(*caster, id))
            effect->Dispel(true);
}
} // namespace Coop::Native
