#pragma once
#include <Values/CharacterSheet.h>
#include <Values/Identity.h>
#include <Values/StoryReward.h>
#include <array>
#include <optional>

namespace Coop
{
// On the frame thread, a reward may supply a full report or ask Progress to send one.
struct ScriptCheckpoint
{
    std::optional<QuestStates> reward;
    std::optional<ActorLife> requested;
    unsigned attempts{};
    bool pendingReward{};
};

enum class RewardProblem : uint8_t
{
    Refused,
    NoCompletion,
    StillPresent,
    Unreadable,
    HostUnreadable
};

// Closed list of vanilla entry points. A save or peer can never name a script to execute.
struct RewardNative
{
    Award kind;
    const char* type;
    const char* function;
};

inline constexpr std::array kRewardNatives{RewardNative{Award::AdvanceSkill, "Game", "AdvanceSkill"},
                                           RewardNative{Award::IncrementSkill, "Game", "IncrementSkill"},
                                           RewardNative{Award::IncrementSkillBy, "Game", "IncrementSkillBy"},
                                           RewardNative{Award::AddPerkPoints, "Game", "AddPerkPoints"},
                                           RewardNative{Award::TeachWord, "Game", "TeachWord"},
                                           RewardNative{Award::UnlockWord, "Game", "UnlockWord"},
                                           RewardNative{Award::AddPerk, "Actor", "AddPerk"},
                                           RewardNative{Award::RemovePerk, "Actor", "RemovePerk"},
                                           RewardNative{Award::ModActorValue, "Actor", "ModActorValue"},
                                           RewardNative{Award::ForceActorValue, "Actor", "ForceActorValue"},
                                           RewardNative{Award::AddSpell, "Actor", "AddSpell"},
                                           RewardNative{Award::RemoveSpell, "Actor", "RemoveSpell"},
                                           RewardNative{Award::AddShout, "Actor", "AddShout"},
                                           RewardNative{Award::RemoveShout, "Actor", "RemoveShout"},
                                           RewardNative{Award::SetFactionRank, "Actor", "SetFactionRank"},
                                           RewardNative{Award::AddToFaction, "Actor", "AddToFaction"},
                                           RewardNative{Award::RemoveFromFaction, "Actor", "RemoveFromFaction"}};
} // namespace Coop
