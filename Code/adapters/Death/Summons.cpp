#include <AI/AIProcess.h>
#include <Effects/ActiveEffect.h>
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

bool Active(const ActiveEffect* apEffect)
{
    return apEffect && !(apEffect->uiFlags & 0x40000);
}

ActiveEffect* FindCommand(const Actor& aCaster, Command aCommand)
{
    const auto* middle = aCaster.currentProcess ? aCaster.currentProcess->middleProcess : nullptr;
    if (middle)
        for (const auto& entry : middle->commandedActors)
            if (entry.handle == aCommand.handle && Active(entry.pEffect) &&
                entry.pEffect->usUniqueID == aCommand.effect)
                return entry.pEffect;
    return nullptr;
}

bool Summon(const ActiveEffect* apEffect)
{
    const auto* item = Active(apEffect) ? static_cast<const EffectItem*>(apEffect->pEffect) : nullptr;
    return item && item->pEffectSetting && item->IsSummonEffect();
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
    // 34992 commands through the owner of the effect's target.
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
            if (Active(entry.pEffect))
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
    // The command list includes raised servants, whose effect is on the servant. Summons may
    // still be forming and have only a caster effect. Dispel and detach can both run scripts.
    std::vector<Command> commands;
    std::vector<uint16_t> summons;
    if (const auto* middle = caster->currentProcess ? caster->currentProcess->middleProcess : nullptr)
        for (const auto& entry : middle->commandedActors)
            if (Active(entry.pEffect))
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
