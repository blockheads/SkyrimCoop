#pragma once
#include <Values/WorldSave.h>
#include <Wire/Message.h>

namespace Payloads
{
struct CharacterUpdate
{
    Coop::CharacterId id{};
    Coop::ActorLife body{};
    Coop::CharacterSheet sheet;
    uint64_t through{};

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, sheet, through);
    }
    bool operator==(const CharacterUpdate&) const = default;
};
struct PracticeUpdate
{
    Coop::CharacterId id{};
    Coop::ActorLife body{};
    Coop::SkillUpdates skills;

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, Wire::List(skills, 18));
    }
    bool operator==(const PracticeUpdate&) const = default;
};
using Coop::ScriptFieldUpdate;
struct RewardDelivery
{
    Coop::CharacterId id{};
    uint64_t through{};
    Coop::StoryReward reward;
    bool quiet{};
    // With no cursor, a quiet empty reward requests the picker's sheet. Actual personal awards run on that life.
    Coop::ActorLife picker{};

    template <class T> void Fields(T& a) noexcept
    {
        a(id, through, reward, quiet, picker);
    }
    bool operator==(const RewardDelivery&) const = default;
};
// clang-format off
} // namespace Payloads
struct RequestCharacterSheet final : MessageOf<Payloads::CharacterUpdate, kRequestCharacterSheet> {};
struct RequestSkillPractice final : MessageOf<Payloads::PracticeUpdate, kRequestSkillPractice> {};
struct RequestScriptFields final : MessageOf<Payloads::ScriptFieldUpdate, kRequestScriptFields> {};
struct NotifyStoryReward final : MessageOf<Payloads::RewardDelivery, kNotifyStoryReward> {};
// clang-format on
