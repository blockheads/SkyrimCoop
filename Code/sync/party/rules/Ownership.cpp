#include <party/rules/Ownership.h>

namespace Coop
{
SubjectId AliasId(uint32_t aQuest, uint32_t aSlot)
{
    if (!aQuest || aQuest >= 0xff000000)
        return {};
    return SubjectId{(uint64_t{aQuest} << 32) | aSlot};
}

SubjectId SelectAlias(std::span<const AliasFact> aAliases)
{
    SubjectId selected{};
    for (const auto& alias : aAliases)
    {
        // A bystander returning the player's own drop fills an alias from REMP (24013).
        constexpr uint16_t kFromEvent = 3;
        constexpr uint32_t kPlayerRemoveItem = 8;
        if (!alias.questObject && alias.fill == kFromEvent && alias.event == kPlayerRemoveItem)
            continue;
        // The order of the instance array need not survive a load. Slot zero is valid.
        const auto id = AliasId(alias.quest, alias.slot);
        if (id != SubjectId{} && (selected == SubjectId{} || id < selected))
            selected = id;
    }
    return selected;
}

Grant ClassifyGrant(const GrantFacts& aFacts)
{
    if (aFacts.target != GrantTarget::Player)
        return Grant::Personal;
    if (aFacts.item.HasBinding() || SelectAlias(aFacts.aliases) != SubjectId{})
        return Grant::Shared;
    if (!aFacts.aliases.empty())
        return Grant::ReturnedDrop;
    if (aFacts.key)
        return Grant::MissingKey;
    if (aFacts.cause == GrantCause::Story && aFacts.source == GrantSource::World &&
        (aFacts.operation == GrantOperation::Add || aFacts.operation == GrantOperation::Equip))
        return Grant::StoryGift;
    return Grant::Personal;
}
} // namespace Coop
