#pragma once
#include <Values/Conversation.h>
#include <core/ActorTypes.h>
#include <map>
#include <optional>
#include <utility>

namespace Coop
{
// 37542 needs a live speaker. The subtitle manager can show a distant speaker's words.
[[nodiscard]] constexpr bool CanHear(SpeechPart aPart, bool aProcess, bool aModel)
{
    return aPart == SpeechPart::Subtitle || (aProcess && aModel);
}

enum class TalkPress : uint8_t
{
    Consume,
    Ask,
    Force
};

enum class WindowClose : uint8_t
{
    Keep,
    Hide,
    ForceHide
};

enum class BuildAction : uint8_t
{
    Native,
    SeedMirror,
    HoldMirror,
    CollectHost
};

struct DialogueDecisions
{
    TalkPress (*talk)(bool, bool, bool, bool, bool);
    bool (*turn)(bool, bool, bool);
    WindowClose (*close)(std::string_view, bool);
    bool (*freeLook)(bool, ActionId, ActionId);
    BuildAction (*build)(bool, bool, bool, bool);
};

struct Talker
{
    PlayerId player{};
    ActorLife body{};
    std::string name;
    std::optional<float> distance;
};

struct LineForPlayer
{
    PlayerId player{};
    DialogueLine line;
    bool operator==(const LineForPlayer&) const = default;
};

struct JudgedRow
{
    DialogueRow display;
    std::vector<DialogueLine> lines; // Parallel to eligible. Only the host resolves a vote to an INFO.
    bool operator==(const JudgedRow&) const = default;
};

struct DialogueReading
{
    bool active{}, choices{}, goodbye{}, continued{}, shown{}, canSkip{};
    uint32_t greeting{}, response{};
    std::vector<LineForPlayer> lines;
    uint64_t build{};
};

struct LineCause
{
    ActionId conversation{};
    ActorLife speaker{};
    PlayerId player{};
    ActorLife character{};
    uint32_t topic{}, info{}, quest{};
    uint32_t step{};
    bool judging{};
};

using CursorPosition = std::optional<std::pair<float, float>>;
struct DialogueScreen
{
    bool open{}, otherMenu{}, ready{};
    std::optional<uint32_t> highlight;
    CursorPosition cursor;
    bool training{}; // The training menu, which closes itself with the dialogue menu under it (52663).
};

struct DialogueDisplay
{
    ActorLife speaker{};
    DialogueTurn turn;
    std::vector<uint32_t> topics;

    // Only the explicit list refill may restart Flash's progress delay while choices are visible.
    [[nodiscard]] bool HoldsProgress() const
    {
        return !topics.empty();
    }
};

struct DialogueRoster
{
    WorldId world{};
    PlayerId local{}, host{};
    ActorLife player{}, speaking{};
    std::map<SubjectId, ActorSource> sources;
    std::map<SubjectId, ActorKey> copies;
    std::map<PlayerId, ActorLife> players;
};

struct DialogueRequest
{
    PlayerId sender{};
    DialogueVote vote;
};
} // namespace Coop
