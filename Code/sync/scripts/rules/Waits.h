#pragma once
#include <copy/CopyTypes.h>
#include <holders/HolderTypes.h>
#include <party/ActivityTypes.h>
#include <scripts/WaitTypes.h>

namespace Coop
{
using GiftWaits = std::map<PlayerId, GiftWait>;
[[nodiscard]] bool AdmitGift(const ScriptView& aView, WaitingStack aStack, const ScriptCause& aCause,
                             uint32_t aProvider, const GiftOffer& aOffer, const GiftWaits& aWaits);
struct ScriptSave
{
    bool pending{}, requestClose{}, publish{};
    uint64_t closeThrough{};
};
[[nodiscard]] ScriptSave SaveScripts(const ScriptWaits& aWaits, bool aSight, bool aReady, uint64_t aThrough);
[[nodiscard]] ScriptGiftStep CloseGift(const GiftWait& aWait, uint64_t aThrough);
[[nodiscard]] std::optional<GiftOffer> ShowingGift(const GiftWait* apWait);
[[nodiscard]] std::optional<GiftWait> CreditGift(const GiftWait* apWait, GiftProgress aProgress);
struct GiftDelivery
{
    bool keep{}, send{}, cancel{}, resume{};
};
[[nodiscard]] GiftDelivery DeliverGift(const ScriptView& aView, const CopyView* apActors,
                                       std::optional<ScriptPost> aClosed, PlayerId aPlayer, const GiftWait& aWait);

[[nodiscard]] bool AdmitStat(const ScriptView& aView, WaitingStack aStack, const ScriptCause& aCause,
                             const PlayerStat& aCall, std::span<const StatWait> aWaits);
[[nodiscard]] bool MatchStat(const StatWait& aWait, PlayerId aSender, const ActorFacts& aPlayer,
                             const StatResult& aReply, uint64_t aNow);
struct StatDelivery
{
    bool wait{}, send{}, resume{}, expired{};
    std::optional<int32_t> value;
};
[[nodiscard]] StatDelivery DeliverStat(const ScriptView& aView, const StatWait& aWait, uint64_t aNow,
                                       std::optional<ScriptPost> aClosed);
enum class StatStep : uint8_t
{
    Ignore,
    Queue,
    Refuse,
    Run,
    Wait,
    Answer,
    Checkpoint,
    Failed
};
[[nodiscard]] StatStep AcceptStatCall(const CopyView& aView, bool aActive, const PlayerStat& aCall, uint64_t aLast,
                                      size_t aWaiting);
[[nodiscard]] StatStep RunStatCall(const PlayerStat& aCall, ActorLife aLocal, bool aPort, bool aResult, bool aDone,
                                   uint64_t aStarted, uint64_t aNow, bool aAttempted);

// Ending a stack leaves its picker alive just long enough to cancel it on the frame thread.
struct EndedStack
{
    uintptr_t instance{};
    [[nodiscard]] ScriptGiftStep Gift(const GiftWait& aWait) const;
    [[nodiscard]] bool Forget(WaitingStack aStack) const;
    [[nodiscard]] static bool Withdraw(const ScriptPlace& aPost, const std::map<uint64_t, WaitingStack>& aPlacing);
};

struct ScriptShutdown
{
    ScriptPost closed{};
    bool release{}, resume{};
};
[[nodiscard]] ScriptShutdown CloseScriptWorld(bool aReplaced);
} // namespace Coop
