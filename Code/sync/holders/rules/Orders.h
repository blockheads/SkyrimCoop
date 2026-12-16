#pragma once
#include <deque>
#include <holders/OrderTypes.h>
#include <holders/rules/Transfer.h>

namespace Coop
{
[[nodiscard]] bool HoldersSettled(const std::deque<HolderOrder>& aOrders, size_t aReturns);
enum class HolderQueue : uint8_t
{
    None,
    ReturnStock,
    Order
};
[[nodiscard]] HolderQueue NextHolder(size_t aOrders, size_t aReturns);
[[nodiscard]] bool CancelMenuOrder(const HolderOrder& aOrder);
[[nodiscard]] bool RetireShop(const Storefront& aShop, ActorLife aLife);
[[nodiscard]] std::optional<Unavailable> RejectPress(bool aPort, uint64_t aLast, const HolderRequest& aRequest);
struct HolderRevision
{
    bool clearViewers{}, publish{};
};
[[nodiscard]] HolderRevision UpdateHolder(const HolderTarget& aPrevious, const HolderContents& aContents,
                                          const HolderRead& aRead);
enum class HolderOrderStep : uint8_t
{
    Stale,
    GiftClose,
    Barter,
    Close,
    Reject,
    Open,
    Move
};
struct HolderPlan
{
    HolderOrderStep step{};
    bool close{};
};
[[nodiscard]] HolderPlan BeginOrder(const Taker& aPlayer, const HolderRequest& aRequest,
                                    const std::optional<GiftOffer>& aOffer);
enum class ListRead : uint8_t
{
    Read,
    Prepare,
    Wait,
    Lost,
    Open,
    Gift,
    Binding,
    Insufficient,
    Transfer
};
[[nodiscard]] ListRead StartHolder(const HolderRequest& aRequest, const HolderTarget& aTarget);
[[nodiscard]] ListRead CheckHolder(const HolderRequest& aRequest, const std::optional<HolderRead>& aRead,
                                   const Bag& aBag, bool aGiftOpen);
[[nodiscard]] bool BorrowsGift(const std::optional<GiftOffer>& aOffer, PlayerId aSender, PlayerId aHost);

struct TransferProgress
{
    int32_t moved{}, remaining{}, value{};
    int32_t before{}, delta{};
    bool again{};
};
[[nodiscard]] TransferProgress NextList(TransferProgress aProgress, const HolderEdit& aEdit, const HolderRead& aSeen,
                                        const std::optional<HolderRead>& aAfter, unsigned aWrites);
enum class TransferCredit : uint8_t
{
    Wait,
    Refuse,
    Partial,
    Done
};
[[nodiscard]] TransferCredit HolderCreditStep(const TransferProgress& aProgress);
[[nodiscard]] bool CanDeposit(bool aPort, int32_t aCount);
[[nodiscard]] std::optional<HolderEdit> PlanDeposit(const HolderRead& aBefore, StackKey aItem, int32_t aCount);

enum class FeeStep : uint8_t
{
    Finish,
    Wait,
    Read,
    Exhausted,
    Pay
};
[[nodiscard]] FeeStep StartFee(size_t aReturns, bool aPort, const ActorRole* apRole, const Tuition& aPayment);
struct FeePlan
{
    FeeStep step{};
    TrainerDeposit next;
    std::optional<HolderEdit> edit;
    bool refresh{};
};
[[nodiscard]] FeePlan PlanFee(const Tuition& aPayment, TrainerDeposit aFee, const std::optional<HolderTarget>& aTrainer,
                              const std::optional<HolderRead>& aRead);
[[nodiscard]] FeePlan FinishFee(const Tuition& aPayment, TrainerDeposit aFee, uint32_t aHandle,
                                const std::optional<HolderRead>& aAfter);

enum class RefreshStep : uint8_t
{
    Publish,
    Inspect,
    Prepare
};
[[nodiscard]] RefreshStep HolderRefresh(bool aRoll, bool aRest, bool aViewers, bool aRefresh, bool aChanged);
enum class ListAudience : uint8_t
{
    Viewers,
    Body,
    All
};
[[nodiscard]] ListAudience HolderAudience(bool aRoll, bool aRest, bool aChanged, HolderId aId);
struct MenuReply
{
    bool contents{}, opened{};
};
[[nodiscard]] MenuReply ReplyToViewer(PlayerId aHost, PlayerId aPlayer, const OpenHolder& aMenu, ListAudience aAudience,
                                      bool aChanged);

[[nodiscard]] HolderOrder QueueScript(PlayerId aHost, const ScriptAction& aMove, std::optional<Operation> aCharge);
struct ScriptWait
{
    bool close{}, expired{}, warn{}, advance{};
};
[[nodiscard]] ScriptWait WaitForHolder(const ScriptMove& aMove, HolderBlock aReason, uint64_t aNow,
                                       const HolderOrder* apNext);
enum class ScriptRoute : uint8_t
{
    Stop,
    Gift,
    Players,
    Add,
    Holder
};
struct ScriptTransferPlan
{
    ScriptRoute route{};
    std::optional<Gift> gift;
    PlayerId other{};
    std::optional<HolderTarget> target;
    bool prepare{};
};
[[nodiscard]] ScriptTransferPlan BeginScriptMove(const ScriptMove& aMove, const Taker& aPlayer, const ActorRole* apRole,
                                                 std::span<const ActorSource> aSources, bool aOther, bool aPort);
[[nodiscard]] std::optional<HolderBlock> CheckScriptRead(const ScriptMove& aMove, bool aPrepare,
                                                         const std::optional<HolderRead>& aRead);
[[nodiscard]] bool AffectsShop(const Storefront& aShop, HolderId aId);
struct ScriptCredit
{
    int32_t left{};
    size_t next{};
    bool more{};
};
[[nodiscard]] ScriptCredit CreditScript(const ScriptMove& aMove, int32_t aMoved);
} // namespace Coop
