#pragma once
#include <join/CharacterMenuTypes.h>
#include <join/rules/JoinPanel.h>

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
} // namespace Coop
