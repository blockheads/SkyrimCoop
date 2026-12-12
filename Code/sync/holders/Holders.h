#pragma once
#include <copy/CopyTypes.h>
#include <core/GameLoop.h>
#include <deque>
#include <holders/HolderPort.h>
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
    void Use(HolderInput aInput);
    void Changed(uint32_t aForm);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aView);
    [[nodiscard]] ItemId BetweenFrames(GameLoop aLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                       HostHolders* apHost);

  private:
    struct Replica
    {
        HolderContents contents;
        std::optional<ActorKey> binding;
        bool dirty{};
    };
    void Send(const CopyView& aView, std::span<const ActorSource> aSources);
    void Present(const CopyView& aView);
    [[nodiscard]] ItemId PresentBinding(const CopyView& aView);
    std::deque<HolderBinding> m_bindings;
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
    std::optional<HolderTarget> m_open;
    uint64_t m_press{};
    std::optional<Reason> m_refusal;
    std::set<uint32_t> m_changed;
    std::map<HolderId, Replica> m_replicas;
};
} // namespace Coop
