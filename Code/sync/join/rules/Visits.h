#pragma once
#include <join/rules/Arrival.h>
#include <join/rules/Seats.h>

namespace Coop
{
struct VisitReply
{
    ReplyStep step{};
    std::optional<EntryPhase> refusal;
};
[[nodiscard]] VisitReply ReviewReply(const EntryStatus& aStatus, VisitPath aPath, size_t aOffset, size_t aSize,
                                     bool aBase, const EntryStatus& aReply);
[[nodiscard]] std::optional<Character> PreviewVisitor(const Character& aChoice, CharacterPresence aPresence,
                                                      const Character* apSaved, StoryId aStory,
                                                      std::span<const Gift> aHistory);
[[nodiscard]] bool KeepFollower(VisitPath aPath, EntryPhase aPhase, bool aWaiting);
struct ReservedActor
{
    SubjectId actor{};
    bool waiting{};
};
enum class Reservation : uint8_t
{
    Reject,
    Wait,
    Enter
};
[[nodiscard]] Reservation ReserveActor(SubjectId aActor, bool aWait, bool aCapture,
                                       std::span<const ReservedActor> aReserved);
struct VisitExit
{
    bool defer{}, alert{};
};
[[nodiscard]] VisitExit RefuseVisit(VisitPath aPath, std::optional<EntryPhase> aRefusal);
enum class VisitTransfer : uint8_t
{
    Timeout,
    Wait,
    Start,
    Send,
    Failed
};
[[nodiscard]] VisitTransfer NextTransfer(VisitPath aPath, bool aWorld, uint64_t aSince, uint64_t aNow, size_t aOffset,
                                         size_t aSize, std::optional<bool> aStarted = {});
enum class FileResult : uint8_t
{
    Wait,
    Abort,
    Stage
};
[[nodiscard]] FileResult CheckPickup(SaveKey aKey, const std::string& aRecords, const FilePickup& aResult);
[[nodiscard]] std::optional<EntryPhase> CaptureExpiry(std::optional<uint64_t> aSince, uint64_t aNow);
[[nodiscard]] std::optional<EntryPhase> StageCapture(bool aImage, bool aCapture);
enum class HeldOffer : uint8_t
{
    Ignore,
    Playing,
    Visitor
};
[[nodiscard]] HeldOffer AcceptOffer(bool aPlaying, std::optional<EntryPhase> aVisitor,
                                    std::span<const std::string> aSaves);
struct SaveAudience
{
    std::vector<std::string> common;
    bool offered{};
    void Consider(PlayerId aPlayer, PlayerId aHost, const std::vector<std::string>* apHeld);
};
[[nodiscard]] bool ShareWithGuests(size_t aPlaying);
struct UploadPlan
{
    bool replace{}, supersede{}, send{};
};
[[nodiscard]] UploadPlan PlanUpload(const std::string* apImage, bool aUploading, bool aData, std::string_view aDigest);
[[nodiscard]] bool NeedsUpload(PlayerId aPlayer, PlayerId aHost, const std::vector<std::string>* apHeld,
                               std::string_view aBase, std::string_view aSave);
struct UploadTick
{
    uint64_t next{};
    size_t turns{}, pieces{};
};
[[nodiscard]] UploadTick ScheduleUpload(uint64_t aNow, uint64_t aNext, size_t aRecipients);
enum class UploadTurn : uint8_t
{
    Skip,
    Defer,
    Send
};
[[nodiscard]] UploadTurn DecideUploadTurn(bool aPlaying, bool aAvailable);
} // namespace Coop
