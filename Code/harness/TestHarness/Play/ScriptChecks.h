#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace TestHarness::Scripts
{
// The scenarios exercise these entry points. The VM must also declare the requested signature.
[[nodiscard]] inline bool Supported(std::string_view aClass, std::string_view aFunction)
{
    if (aClass == "Actor")
        return aFunction == "HasLOS" || aFunction == "KeepOffsetFromActor" || aFunction == "ClearKeepOffsetFromActor" ||
               aFunction == "PathToReference" || aFunction == "Kill" || aFunction == "SetRelationshipRank" ||
               aFunction == "ShowBarterMenu";
    if (aClass == "Game")
        return aFunction == "SetPlayerAIDriven" || aFunction == "SetPlayerReportCrime" || aFunction == "ShakeCamera" ||
               aFunction == "DisablePlayerControls" || aFunction == "EnablePlayerControls" ||
               aFunction == "AdvanceSkill" || aFunction == "ShowTrainingMenu";
    if (aClass == "ObjectReference")
        return aFunction == "AddItem" || aFunction == "RemoveItem" || aFunction == "MoveTo" ||
               aFunction == "PlaceAtMe";
    if (aClass == "Quest")
        return aFunction == "Start" || aFunction == "SetCurrentStageID";
    if (aClass == "Scene")
        return aFunction == "Stop" || aFunction == "IsPlaying";
    if (aClass == "ImageSpaceModifier")
        return aFunction == "Apply" || aFunction == "Remove";
    if (aClass == "DialogueFollowerScript")
        return aFunction == "DismissFollower" || aFunction == "DismissAnimal";
    // A player takes the Companions' job: its stage and the count of its pelts begin here.
    if (aClass == "CR03QuestScript")
        return aFunction == "Accepted";
    // The story event a courtship ends in (marriage-is-the-partys' wedding fixture).
    if (aClass == "Keyword")
        return aFunction == "SendStoryEvent";
    return (aClass == "Message" && aFunction == "Show") ||
           (aClass == "Debug" && aFunction == "SendAnimationEvent") ||
           (aClass == "PlayerVampireQuestScript" && aFunction == "VampireCure");
}

enum class Setup : uint8_t
{
    ReadOnly,
    PlayerRace,
    ClearFlag,
    ClearCount
};

[[nodiscard]] inline Setup FixtureField(uint32_t aObject, std::string_view aScript, std::string_view aName)
{
    if (aObject == 0x4b2d9 && aScript == "CompanionsHousekeepingScript")
    {
        if (aName == "PlayerOriginalRace")
            return Setup::PlayerRace;
        if (aName == "PlayerIsWerewolfVirgin")
            return Setup::ClearFlag;
    }
    if (aObject == 0xa7b33 && aScript == "HousePurchaseScript" && aName == "WhiterunHouseVar")
        return Setup::ClearCount;
    if (aObject == 0xcdda4 && aScript == "dunVolunruudDoorSCRIPT" && aName == "relic01in")
        return Setup::ClearFlag;
    return Setup::ReadOnly;
}

struct Form
{
    uint32_t id{};
};
using Value = std::variant<std::monostate, bool, int32_t, float, std::string, Form>;

struct Answer
{
    bool done{};
    std::optional<Value> value; // A void return is a completed monostate. No value on completion means failure.
};

// Caller holds the fixture mutex. A load retires every id without reusing it for the next world.
class Replies
{
  public:
    static constexpr size_t capacity = 128;
    [[nodiscard]] uint64_t Reserve()
    {
        if (m_calls.size() == capacity)
        {
            const auto it = std::ranges::find_if(m_calls, [](const auto& call) { return call.second.done; });
            if (it == m_calls.end())
                return 0;
            m_calls.erase(it);
        }
        m_calls.try_emplace(++m_next);
        return m_next;
    }

    void Complete(uint64_t aId, std::optional<Value> aValue)
    {
        if (const auto it = m_calls.find(aId); it != m_calls.end() && !it->second.done)
            it->second = {true, std::move(aValue)};
    }

    [[nodiscard]] std::optional<Answer> Read(uint64_t aId) const
    {
        const auto it = m_calls.find(aId);
        if (it == m_calls.end())
            return {};
        return it->second;
    }

    void Clear() { m_calls.clear(); }

  private:
    uint64_t m_next{};
    std::map<uint64_t, Answer> m_calls;
};
} // namespace TestHarness::Scripts
