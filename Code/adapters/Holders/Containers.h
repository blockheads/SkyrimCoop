#pragma once
#include <holders/HolderPort.h>

struct ExtraDataList;
struct FxDelegateArgs;
struct TESBoundObject;
struct TESObjectREFR;
enum class ITEM_REMOVE_REASON;

namespace Coop::Native
{
struct ProviderFailures
{
    uint64_t trainingDeposits{}, stockReturns{}, scriptTransfers{};
};
[[nodiscard]] ProviderFailures ReadProviderFailures();
[[nodiscard]] uint64_t ReadLootMismatches();

class ActorCopies;
class Containers final : public HolderPort
{
  public:
    using Classify = HolderStack (*)(const StackKey&);
    using AllowWrite = bool (*)(const HolderTarget&, const StackKey&, int32_t, bool);
    using Provider = bool (*)(bool, bool);
    Containers(ActorCopies& aActors, Classify aClassify, AllowWrite aAllowWrite, Provider aProvider)
        : m_actors(aActors), m_classify(aClassify), m_allowWrite(aAllowWrite), m_provider(aProvider)
    {
    }
    void EarnSpeech(float aExperience) override;
    void Exhausted(ProviderWork aWork, SubjectId aProvider) override;
    void UnmatchedLoot(const HolderTarget& aTarget, const LootMismatch& aMismatch) override;
    std::optional<HolderRead> OpenShop(const HolderTarget& aMerchant) override;
    bool OpenGift(const HolderTarget& aProvider, const GiftOffer& aOffer) override;
    bool GiftOpen() override;
    void CloseGift() override;
    [[nodiscard]] std::string ItemName(ItemId aItem) override;
    void Notify(std::string_view aMessage) override;
    std::optional<HolderRead> Read(const HolderTarget& aTarget) override;
    std::optional<HolderRead> PrepareHolder(const HolderTarget& aTarget) override;
    std::optional<HolderRead> Change(const HolderTarget& aTarget, const HolderEdit& aEdit) override;

  private:
    std::optional<HolderRead> Access(const HolderTarget& aTarget, const HolderEdit* apEdit, bool aPrepare = false);
    HolderRead Inspect(const TESObjectREFR& aRef, uint32_t aHandle);
    std::optional<HolderRead> Visit(TESObjectREFR* apRef, const HolderTarget& aTarget,
                                    const HolderEdit* apEdit, bool aPrepare);
    ActorCopies& m_actors;
    Classify m_classify;
    AllowWrite m_allowWrite;
    Provider m_provider;
};

// Match the approved native call before it can propose the same transfer back to the host.
[[nodiscard]] bool MovingPlayerStack(uint32_t aFrom, uint32_t aTo, uint32_t aItem);

// On the menu thread. Only values leave the call. A matching but unsupported selection is consumed.
[[nodiscard]] HolderInput OpenHolderMenu(uint32_t aHandle);
struct TrainingBill
{
    HolderMenu trainer;
    int32_t before{};
};
[[nodiscard]] std::optional<TrainingBill> TrainingCharge(const TESObjectREFR* apPayer, const TESObjectREFR* apTarget);
[[nodiscard]] int32_t PaidGold(const TrainingBill& aBill, uint32_t aCost);
[[nodiscard]] HolderInput SelectBarter(const FxDelegateArgs& aArgs);
struct HolderSelection
{
    bool intercepted{};
    std::optional<HolderInput> input;
};
[[nodiscard]] HolderSelection SelectHolderItem(const TESObjectREFR* apFrom, const TESObjectREFR* apTo,
                                               const TESBoundObject* apBase, ExtraDataList* apList, int32_t aCount,
                                               ITEM_REMOVE_REASON aReason, bool aPlaying,
                                               SelectionStep (*aSelect)(const SelectionFacts&));
} // namespace Coop::Native
