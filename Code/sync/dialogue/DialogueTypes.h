#pragma once
#include <Values/Conversation.h>
#include <core/ActorTypes.h>
#include <map>
#include <optional>
#include <span>
#include <utility>

namespace Coop
{
// 37542 needs a live speaker. The subtitle manager can show a distant speaker's words.
[[nodiscard]] bool CanHear(SpeechPart aPart, bool aProcess, bool aModel);

struct CopyView;
enum class ActorMode : uint8_t;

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

struct DialogueDecisions
{
    TalkPress (*talk)(bool, bool, bool, bool, bool);
    bool (*turn)(bool, bool, bool);
    WindowClose (*close)(std::string_view, bool);
    bool (*freeLook)(bool, ActionId, ActionId);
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
};

struct DialogueDisplay
{
    ActorLife speaker{};
    DialogueTurn turn;
    std::vector<uint32_t> topics;

    // Only the explicit list refill may restart Flash's progress delay while choices are visible.
    [[nodiscard]] bool HoldsProgress() const;
};

struct DialogueRoster
{
    WorldId world{};
    PlayerId local{}, host{};
    ActorLife player{}, speaking{};
    std::map<SubjectId, ActorSource> sources;
    std::map<SubjectId, ActorKey> copies;
    std::map<PlayerId, ActorLife> players;
    [[nodiscard]] bool Current(const CopyView& aView, std::span<const ActorSource> aSources, ActorLife aSpeaking) const;
    [[nodiscard]] static DialogueRoster Bind(const CopyView& aActors, std::span<const ActorSource> aSources,
                                             ActorLife aSpeaking);
    [[nodiscard]] bool HasPlayer(std::optional<ActorKey> aKey) const;
    [[nodiscard]] static bool SuppressNpcDialogue(bool aCanAct, const DialogueRoster* apRoster, bool aLocal,
                                                 std::optional<ActorKey> aKey);
    [[nodiscard]] bool Mirror() const;
    [[nodiscard]] bool Receive(const NpcSpeech& aSpeech) const;
};

struct DialogueRequest
{
    PlayerId sender{};
    DialogueVote vote;
};

enum class TalkActivation : uint8_t { Native, Inspect, CheckTalk, Vote };
struct TalkTarget
{
    bool process{}, dead{}, combat{}, sneaking{};
    [[nodiscard]] static TalkActivation Decide(const DialogueRoster& aRoster, ActorLife aBody,
                                               const LineCause* apTarget,
                                               const TalkTarget* apActor = nullptr, std::optional<bool> aCanTalk = {});
};

struct LineSource
{
    LineCause cause;
    ActorSource speaker;
    ActorSource player;
};
enum class LineStep : uint8_t { Native, Suppress, Resolve, Attribute };
struct LineRun
{
    LineStep step{};
    bool previous{}, remember{};
    [[nodiscard]] static LineStep Enter(bool aStarting, bool aMirror, bool aCanAct, bool aHandle);
    [[nodiscard]] static LineRun Decide(int32_t aStage, uint32_t aHandle, uint32_t aInfo, uint32_t aForm,
        bool aSpeaker, ActorMode aMode, const LineSource* apCurrent, const LineSource* apBegun);
};

struct TopicOption
{
    uint32_t topic{};
    bool hidden{};
};

enum class TopicList : uint8_t { Keep, Inspect, Close };
struct TopicBuild
{
    std::vector<uint32_t> topics;
    bool continued{};
    [[nodiscard]] static TopicBuild Candidates(std::vector<uint32_t> aCalls, std::span<const TopicOption> aOptions,
                                               bool aContinued);
    [[nodiscard]] bool NeedsSeed(bool aStarting, bool aList, bool aEmpty) const;
    [[nodiscard]] static const DialogueLine* Seed(std::span<const LineForPlayer> aLines);
    [[nodiscard]] static bool KeepSpeaker(bool aProcess, bool aDead, bool aCombat, bool aShut);
    [[nodiscard]] static TopicList CheckList(bool aShown, bool aJudged, bool aLines, std::optional<bool> aOptions = {});
};

enum class SpeechRoute : uint8_t { Native, Suppress, Identify };
struct SpeechCapture
{
    bool force{}, share{};
    [[nodiscard]] static SpeechRoute Route(ActorMode aMode, const DialogueRoster* apRoster, bool aPlayer);
    [[nodiscard]] static SpeechCapture Decide(ActorLife aActor, const LineCause* apTarget, bool aText);
    [[nodiscard]] static bool Play(ActorMode aMode, bool aPlayer);
};

enum class DialogueClose : uint8_t { Native, Consume, CheckWindows, Leave };
enum class DialoguePress : uint8_t { Native, Consume, Vote };
struct MenuPick
{
    DialoguePress step{};
    uint32_t row{};
};
struct DialogueWindow
{
    bool hidden{}, mirror{};
    [[nodiscard]] static DialogueWindow Start(bool aStarting, bool aMirror);
    [[nodiscard]] static bool Show(uint32_t aManagerSpeaker, uint32_t aSpeaker, bool aGoodbye);
    [[nodiscard]] static DialogueClose Close(bool aRequested, bool aDisplay, bool aTarget,
                                             std::optional<bool> aOtherWindows = {});
    [[nodiscard]] static DialoguePress Submit(bool aInput, bool aCanAct, bool aRoster, bool aDisplay,
                                              bool aMirror, bool aClosing);
    [[nodiscard]] static MenuPick Selection(std::optional<double> aIndex, bool aInput);
};
} // namespace Coop
