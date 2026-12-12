#pragma once
#include <Wire/Archive.h>
#include <string>

namespace Coop
{
// Only the input to a progression native travels. Each owner's game computes its own result.
enum class Award : uint8_t
{
    None,
    AdvanceSkill,
    IncrementSkill,
    IncrementSkillBy,
    AddPerkPoints,
    AddPerk,
    RemovePerk,
    ModActorValue,
    ForceActorValue,
    TeachWord,
    UnlockWord,
    AddSpell,
    RemoveSpell,
    AddShout,
    RemoveShout,
    SetFactionRank,
    AddToFaction,
    RemoveFromFaction,
    Relationship // The stable NPC base, never an actor handle or a copy's temporary base.
};

struct StoryReward
{
    Award kind{};
    uint32_t form{};
    int32_t count{};
    float amount{};
    std::string name;
    bool verbose{};

    template <class T> void Fields(T& a) noexcept
    {
        a(kind, form, count, amount, Wire::Blob(name, 128), verbose);
    }
    bool operator==(const StoryReward&) const = default;
};
} // namespace Coop
