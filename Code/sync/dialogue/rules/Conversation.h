#pragma once
#include <dialogue/DialogueTypes.h>
#include <party/ActivityTypes.h>
#include <span>

namespace Coop
{
enum class VoteResult : uint8_t
{
    Ignore,
    Busy,
    Restore,
    Private,
    Start,
    Force,
    Join,
    Leave,
    Highlight,
    Pick,
    Skip
};

struct VoteDecision
{
    VoteResult result{};
    std::optional<DialogueLine> line;
};

[[nodiscard]] bool Participating(const Conversation& aCurrent, PlayerId aPlayer);
[[nodiscard]] PlayerId AnswerTo(std::span<const Talker> aParty, const Conversation& aCurrent, PlayerId aHost);
[[nodiscard]] VoteDecision DecideVote(const Conversation& aCurrent, std::span<const JudgedRow> aRows,
                                      const DialogueRequest& aRequest, std::span<const Talker> aParty,
                                      PlayerId aHost, bool aSpeakerAlive, bool aCanSkip);
[[nodiscard]] bool OfferLines(const DialogueReading& aReading);
[[nodiscard]] LineCause CauseOf(const Conversation& aCurrent, std::span<const Talker> aParty,
                                const DialogueLine& aLine = {});

enum class DialogueArrival : uint8_t { Ignore, Notify, Join };
enum class SpeakerStep : uint8_t { Ignore, Finish, Refresh };
struct DialogueParticipants
{
    std::vector<PlayerId> players;
    bool retarget{}, canSkip{};
};
[[nodiscard]] DialogueArrival ArrivingTalker(const Conversation& aCurrent, PlayerId aPlayer, bool aAlive);
[[nodiscard]] Conversation OpenConversation(ActionId aId, const DialogueRequest& aRequest,
                                            std::span<const Talker> aParty);
[[nodiscard]] std::optional<DialogueParticipants> RefreshTalkers(const Conversation& aCurrent,
    std::span<const Talker> aParty, const DialogueReading& aReading, std::optional<uint32_t> aSkipped);
[[nodiscard]] SpeakerStep CheckSpeaker(const Conversation& aCurrent, const ActorFacts& aSpeaker);
[[nodiscard]] bool RefreshBeforeVote(const Conversation& aCurrent, const DialogueVote& aVote);
[[nodiscard]] bool SpeakerForVote(const DialogueVote& aVote, const ActorFacts& aSpeaker, PlayerId aHost);
[[nodiscard]] std::optional<NpcSpeech> RelaySpeech(NpcSpeech aSpeech, const ActorFacts& aSpeaker, PlayerId aHost,
                                                    ActorLife aCurrent);
} // namespace Coop
