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
struct ScriptFieldUpdate
{
    Coop::CharacterId id{};
    Coop::ActorLife body{};
    Coop::ScriptUpdates quests;

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body, Wire::List(quests, Coop::kMaxPersonalQuests));
    }
    bool operator==(const ScriptFieldUpdate&) const = default;
};
struct RewardDelivery
{
    Coop::CharacterId id{};
    uint64_t through{};
    Coop::StoryReward reward;
    bool quiet{};
    Coop::ActorLife picker{}; // Only personal calls (through == 0) are tied to a particular life.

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
