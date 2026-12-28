#pragma once
#include <holders/HolderTypes.h>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
enum class ProviderWork : uint8_t
{
    TrainingDeposit,
    StockReturn,
    ScriptTransfer
};

struct HolderPort
{
    virtual ~HolderPort() = default;
    [[nodiscard]] virtual bool OpenGift(const HolderTarget& aProvider, const GiftOffer& aOffer) = 0;
    [[nodiscard]] virtual bool GiftOpen() = 0;
    // Caller owns a posted Show or saw an open gift. Hide queues even before the first UI pass.
    virtual void CloseGift() = 0;
    [[nodiscard]] virtual std::string ItemName(ItemId aItem) = 0;
    virtual void Notify(std::string_view aMessage) = 0;
    virtual void EarnSpeech(float aExperience) = 0;
    virtual void Exhausted(ProviderWork aWork, SubjectId aProvider) = 0;
    virtual void UnmatchedLoot(const HolderTarget& aTarget, const LootMismatch& aMismatch) = 0;
    // Run the faction's restock on the host before inspecting the vendor chest.
    virtual std::optional<HolderRead> OpenShop(const HolderTarget& aMerchant) = 0;
    // 13773: the merchant's faction owns this loose item, and it lies where that merchant sells.
    [[nodiscard]] virtual bool Sells(const HolderTarget& aMerchant, SubjectId aGoods) = 0;
    // No result while a reader is active. A missing or replaced target has handle zero.
    virtual std::optional<HolderRead> Read(const HolderTarget& aTarget) = 0;
    // May roll an untouched chest. Only for a menu open, chest creation or a real transfer.
    // Passive observations and counts must use Read.
    virtual std::optional<HolderRead> PrepareHolder(const HolderTarget& aTarget) = 0;
    // Re-resolve, check the exact count, change at most one native stack, then read afresh.
    // A reader wait is possible only BEFORE the native call. No list survives this boundary.
    virtual std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) = 0;
    // Placed containers this game rolled while its save loaded (Skyrim writes no change for them).
    [[nodiscard]] virtual std::vector<uint32_t> LoadRolls() = 0;
};
} // namespace Coop
