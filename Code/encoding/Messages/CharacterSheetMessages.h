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
struct SheetRequest
{
    Coop::CharacterId id{};
    Coop::ActorLife body{};

    template <class T> void Fields(T& a) noexcept
    {
        a(id, body);
    }
    bool operator==(const SheetRequest&) const = default;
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
struct NotifySheetRequest final : MessageOf<Payloads::SheetRequest, kNotifySheetRequest> {};
struct NotifyStoryReward final : MessageOf<Payloads::RewardDelivery, kNotifyStoryReward> {};
// clang-format on
