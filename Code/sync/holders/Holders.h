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
    void BetweenFrames(GameLoop aLoop, const CopyView& aView, std::span<const ActorSource> aSources,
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
