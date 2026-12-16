#pragma once
#include <inventory/ObjectTypes.h>

namespace Coop
{

enum class AliasLossStep : uint8_t
{
    Inspect,
    Skip,
    Hold,
    Report
};
struct ChangeReport
{
    std::optional<int64_t> total;
    bool mark{}, clearEcho{};
};
struct TransferReadback
{
    bool mark{};
    std::optional<int32_t> expected;
};
enum class DressStep : uint8_t
{
    Finish,
    Review,
    Retry
};
struct AdjustmentResult
{
    FollowUp next{};
    bool refresh{};
    std::optional<int64_t> expected;
};
enum class QuantityStep : uint8_t
{
    Ignore,
    Remember,
    Mark,
    Adjust
};
struct InventoryActions
{
    bool hostAliases{}, mirror{}, edit{}, dress{};
};
struct BagWork
{
    bool review{};
    size_t dropped{}, originals{}, readbacks{}, changed{}, adjustments{}, edits{}, clothes{};
};

[[nodiscard]] bool ReadyBase(ItemId aReading, ItemId aBase, bool aReadback, bool aCollecting);
[[nodiscard]] std::optional<Amount> DropDebit(const Amount& aChange, const GroundStack& aGround);
[[nodiscard]] bool RecordOriginal(uint64_t aBefore, uint64_t aChange);
[[nodiscard]] std::optional<AliasEdit> AliasLoss(const Amount& aChange, const InventoryView& aView, const Bag& aCurrent,
                                                 bool aPlaying);
[[nodiscard]] AliasLossStep ReportAliasLoss(const AliasEdit& aEdit, bool aPort, std::optional<bool> aGone);
[[nodiscard]] std::optional<Tuition> QueueLesson(ActorLife aTrainer, int32_t aPaid);
[[nodiscard]] int32_t PayLesson(const Amount& aChange, const Tuition* apBill);
[[nodiscard]] ChangeReport PlanChange(const Amount& aAmount, bool aReadback, const std::optional<Amount>& aEcho,
                                      bool aPlaying, const InventoryView& aView);
[[nodiscard]] TransferReadback AfterTransfer(const Amount& aAmount, const Bag* apPending);
[[nodiscard]] bool ReadyToDress(bool aAdjustment, bool aReadback, bool aCollecting);
[[nodiscard]] DressStep AfterDress(std::optional<bool> aDressed);
[[nodiscard]] bool ReadyToAdjust(const PendingAdjustment& aWork, bool aReadback, bool aCollecting, bool aChanged);
[[nodiscard]] AdjustmentResult ResolveAdjustment(int64_t aDesired, std::optional<int32_t> aBefore, int32_t aSent);
[[nodiscard]] bool StoryGarment(ItemId aItem);
[[nodiscard]] bool ValidAliasEdit(const AliasEdit& aEdit);
[[nodiscard]] QuantityStep ReceiveQuantity(const Quantity& aCount);
[[nodiscard]] bool RelativeQuantity(const Amount& aAmount);
[[nodiscard]] InventoryActions FrameInventory(bool aHost, bool aPlaying);
[[nodiscard]] bool MissingSelected(const StackKey& aItem, int32_t aCount, const Bag& aSelected);
[[nodiscard]] bool BagSettled(const std::map<SubjectId, ObjectWork>& aObjects, const BagWork& aWork);
} // namespace Coop
