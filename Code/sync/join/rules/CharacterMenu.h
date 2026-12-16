#pragma once
#include <join/CharacterMenuTypes.h>
#include <join/rules/JoinPanel.h>
#include <join/rules/SaveRequests.h>
#include <span>

namespace Coop
{
enum class MenuPhase : uint8_t
{
    Idle,
    Waiting,
    Choosing,
    Creating,
    Cancelling,
    Sent
};

enum class OfferStep : uint8_t
{
    None,
    Clear,
    Retire,
    WaitForLoad,
    WaitForReady,
    TimedOut,
    Offer,
    Pump,
    LostHost,
    CancelCreation
};

enum class CreationFinish : uint8_t
{
    Wait,
    Cancelled,
    Capture,
    Fail
};

enum class MenuResponse : uint8_t
{
    Ignore,
    Stop,
    Dismiss,
    Resume,
    Select,
    Create
};

enum class BackupStep : uint8_t
{
    Keep,
    Take,
    InvalidRecords,
    Forget
};

[[nodiscard]] bool CanPick(const MenuStatus& aStatus) noexcept;
[[nodiscard]] bool ExpiresWithOffer(JoinReason aReason) noexcept;
[[nodiscard]] OfferStep DecideOffer(MenuPhase aPhase, const MenuStatus& aStatus, bool aOffered, bool aSameOffer,
                                    bool aExpired) noexcept;
[[nodiscard]] bool RetryCurrent(const MenuStatus& aStatus, bool aWaitingForItems, JoinReason aReason) noexcept;
[[nodiscard]] CreationFinish DecideCreationFinish(const CreationUpdate& aUpdate, bool aCancelled,
                                                  bool aSameOffer) noexcept;
[[nodiscard]] MenuResponse DecideMenuResponse(const JoinDecision& aInput, const JoinFacts& aFacts) noexcept;
[[nodiscard]] BackupStep DecideBackup(const MenuStatus& aStatus, bool aCreated) noexcept;
[[nodiscard]] std::string_view PickerProblem(std::string_view aProblem) noexcept;

[[nodiscard]] bool InCreation(MenuPhase aPhase);
enum class StartChoice : uint8_t { Start, Cancel };
[[nodiscard]] StartChoice BeginChoice(MenuPhase aPhase);
struct MenuExit
{
    MenuPhase next{};
    bool clearReason{}, cancel{};
};
[[nodiscard]] std::optional<MenuExit> EndChoice(MenuPhase aPhase, GuestDeparture aCause);
struct MenuRefresh
{
    bool profiles{}, preview{};
};
[[nodiscard]] MenuRefresh RefreshChoice(const MenuStatus& aStatus, bool aSame, bool aCurrent, bool aCreated);
struct PreviewResult
{
    bool keep{}, waitForItems{};
    std::string_view warning;
};
[[nodiscard]] PreviewResult CheckPreview(const PlayerCapture& aCapture, const MenuStatus& aStatus);
[[nodiscard]] bool CurrentChoice(uint64_t aRevision, uint64_t aCurrent, bool aSameOffer);
struct MenuTransition
{
    MenuPhase phase{};
    JoinReason reason{};
    bool selected{};
};
[[nodiscard]] MenuTransition StartedCreation(bool aStarted);
[[nodiscard]] MenuTransition SubmittedChoice(bool aSelected, uint64_t aRevision, uint64_t aCurrent);
struct CreationFailure
{
    bool report{};
    GuestDeparture cause{};
};
[[nodiscard]] CreationFailure FailedCreation(JoinReason aPrevious);
enum class CreatedChoice : uint8_t { Ignore, Fail, Select };
[[nodiscard]] CreatedChoice AfterCreation(uint64_t aRevision, uint64_t aCurrent, bool aCaptured, bool aSameOffer);
[[nodiscard]] std::optional<PickRow> CreatedRow(std::span<const PickRow> aRows);
struct ChoicePlan
{
    bool stop{}, forget{}, save{}, create{};
    JoinReason reason{};
    std::string_view warning;
};
[[nodiscard]] ChoicePlan PrepareChoice(MenuResponse aResponse, BackupStep aBackup, bool aHasBackup);
[[nodiscard]] ChoicePlan AfterChoiceBackup(MenuResponse aResponse, bool aSaved, uint64_t aRevision,
                                           uint64_t aCurrent, bool aSameOffer);
struct ChoiceDisplay
{
    bool offered{};
    std::string_view message;
};
[[nodiscard]] ChoiceDisplay DisplayChoice(MenuPhase aPhase, const MenuStatus& aStatus, bool aSameOffer,
                                         JoinReason aReason, bool aWaiting, std::string_view aDetail,
                                         std::string_view aWarning);
} // namespace Coop
