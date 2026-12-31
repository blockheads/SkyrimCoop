#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <deque>
#include <holders/HolderPort.h>
#include <set>
#include <span>

struct NotifyMessage;
namespace Coop
{
class Session;
class HostHolders;
class Holders
{
  public:
    Holders(Session& aSession, HolderPort* apPort) : m_session(aSession), m_pPort(apPort)
    {
    }
    [[nodiscard]] bool Available() const noexcept { return m_pPort != nullptr; }
    void InterruptMenus(GameLoop, ActorLife aViewer);
    void EndGift(GameLoop, bool aReplaced);
    void Use(HolderInput aInput);
    void Changed(uint32_t aForm);
    // The host's game rolled a placed container's leveled entries (InitLeveledItems 16129).
    void Rolled(uint32_t aForm);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView);
    [[nodiscard]] ItemId BetweenFrames(GameLoop aLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                                       HostHolders* apHost, const CreatedContainers& aCreated, uint64_t aNow);

  private:
    struct Replica
    {
        HolderContents contents;
        std::optional<ActorKey> binding;
        bool dirty{};
    };
    void Send(const CopyView& aView, std::span<const ActorSource> aSources, const CreatedContainers& aCreated);
    void Present(const CopyView& aView, const CreatedContainers& aCreated);
    void Reconcile(Replica& aRow, HolderTarget aTarget, bool aListed, bool aSameReference);
    void CheckList(Replica& aRow, const HolderTarget& aTarget, const HolderRead& aSeen);
    [[nodiscard]] ItemId PresentBinding(const CopyView& aView, const CreatedContainers& aCreated);
    std::set<ObjectId> m_births;
    std::deque<HolderBinding> m_bindings;
    void GiftNotice(const GiftOffer& aOffer);
    void ShowGift(const CopyView& aView, std::span<const ActorSource> aSources, uint64_t aNow);
    void FinishGift(const GiftOffer& aOffer);
    std::optional<GiftWindow> m_gift;
    uint64_t m_lastGift{};
    void CloseShop();
    void ShopNotice(const NotifyMessage& aNotice, const CopyView& aView);
    [[nodiscard]] bool Visible(HolderId aId, const CopyView& aView) const;
    uint64_t m_opening{};
    ActionId m_revision{};
    std::optional<HolderTarget> m_chest;
    std::map<uint64_t, float> m_speech;
    std::vector<float> m_earned;
    std::optional<Reason> m_shopRefusal;
    Session& m_session;
    HolderPort* m_pPort{};
    std::deque<HolderInput> m_inputs;
    void RequestList(ActorLife aViewer, const std::optional<HolderTarget>& aTarget,
                     std::shared_ptr<HolderList> aList, bool aBarter = false);
    void RefuseList(Reason aReason);
    void CloseMenu();
    void Forget(HolderId aId, std::optional<Reason> aRefusal = {});
    std::optional<HolderTarget> m_open;
    std::optional<HolderTarget> m_took; // The chest this game last pressed on: its result may arrive after it closed.
    std::set<uint32_t> m_rolls;         // Host: placed containers its game rolled since the last frame.
    std::set<HolderId> m_rolled;        // Guest: the host's published rolls not yet written to this game's copy.
    std::shared_ptr<HolderList> m_list;
    uint64_t m_pendingList{};
    unsigned m_unmatched{};
    std::optional<HolderEdit> m_submitted;
    uint64_t m_press{};
    std::optional<Reason> m_refusal;
    std::set<uint32_t> m_changed;
    std::map<HolderId, Replica> m_replicas;
};
} // namespace Coop
