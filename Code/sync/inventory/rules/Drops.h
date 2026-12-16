#pragma once
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] DropPlacement PlanDropPlacement(const LooseItem& aItem, bool aOriginal);
[[nodiscard]] DropWithdrawal WithdrawDrop(const Quantity& aStack);
[[nodiscard]] bool MatchesDrop(const Amount& aLoss, const Quantity& aStack);
[[nodiscard]] std::optional<Quantity> ApproveDrop(const Taker* apPlayer, const Report& aReport, int32_t aAccepted);
[[nodiscard]] SubjectId DropId(ActionId aAction);
[[nodiscard]] Pose SavedDropPose(Pose aPose);
[[nodiscard]] std::optional<LooseItem> ItemForSave(const LooseItem& aItem, InventoryImage aImage, uint32_t aForm);

enum class DropInspection : uint8_t
{
    Native,
    Wait,
    Record
};
struct RefusedDrop
{
    std::optional<Amount> refund;
    Unavailable reply;
};
struct DropPublication
{
    bool wait{}, publish{}, debitHost{}, invalidate{}, remember{};
    std::optional<Unavailable> refusal;
};
enum class DropLanding : uint8_t
{
    Invalid,
    Wait,
    Place,
    Recover,
    Reuse
};
struct DropInstall
{
    DropLanding step{};
    uint64_t change{};
};
struct LandingResult
{
    bool retry{}, wake{}, refresh{};
    Placement placement{};
};
enum class DropCleanup : uint8_t
{
    Keep,
    Recover,
    Withdraw,
    Release
};

[[nodiscard]] bool UnplacedPose(const LooseItem& aItem, bool aImage);
[[nodiscard]] DropInspection InspectDropSource(const LooseItem* apKnown, bool aImage);
[[nodiscard]] bool ChangesLoadedDrop(const LooseItem& aItem);
[[nodiscard]] bool TrackDrop(const std::optional<GroundStack>& aGround);
[[nodiscard]] bool CanSpawnDrop(const GroundStack& aStack);
[[nodiscard]] RefusedDrop RejectDrop(const Report& aReport, int32_t aAccepted);
[[nodiscard]] bool InstallHostDrop(const LooseItem& aItem, PlayerId aHost, const Taker* apPlayer, int32_t aCount);
[[nodiscard]] DropPublication PublishDrop(const LooseItem& aItem, PlayerId aHost, DropRead aPlaced);
[[nodiscard]] DropOrigin StoredDrop(DropOrigin aOrigin);
[[nodiscard]] DropInstall PlanLanding(const LooseItem& aItem, PlayerId aHere, bool aPort,
                                      const std::map<NativeDrop, GroundStack>& aDropped,
                                      const std::map<uint64_t, OriginalDrop>& aOriginals);
[[nodiscard]] bool SkipLanding(const LooseItem& aItem, PlayerId aHere, bool aPresent, bool aInstalled);
[[nodiscard]] LandingResult AfterLanding(const LooseItem& aItem, DropState aState, Placement aPlacement);
[[nodiscard]] DropCleanup ResolveOriginal(const OriginalDrop& aOriginal);
} // namespace Coop
