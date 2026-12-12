#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <deque>
#include <holders/HolderPort.h>
#include <holders/rules/Transfer.h>

namespace Coop
{
struct HolderOrder
{
    PlayerId sender;
    HolderRequest request;
    bool credited{};
};

struct HolderResult
{
    bool waiting{};
    std::optional<Amount> amount;
    std::optional<BoundTake> bound;
};

class HostHolders
{
  public:
    HostHolders(Session& aSession, HolderPort* apPort) : m_out(aSession), m_pPort(apPort)
    {
    }
    void Request(GameLoop, PlayerId aSender, const HolderRequest& aRequest);
    // Only the first order can have crossed some native lists and still owe the rest.
    [[nodiscard]] bool Settled() const
    {
        return m_pending.empty() || !m_pending.front().credited;
    }
    [[nodiscard]] const HolderOrder* Next(GameLoop) const
    {
        return m_pending.empty() ? nullptr : &m_pending.front();
    }
    [[nodiscard]] HolderResult Apply(GameLoop, const Taker& aPlayer, const Bag& aBag, const ActorRole* apRole,
                                     std::span<const ActorSource> aSources);
    void Refresh(GameLoop, const std::set<uint32_t>& aChanged);
    void WriteSnapshot(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
    void Retire(GameLoop, ActorLife aBody);

  private:
    struct Known
    {
        HolderTarget target;
        HolderContents contents;
        bool refresh{};
        bool changed{};
        std::set<PlayerId> readers;
    };
    void Remember(HolderTarget aTarget, HolderRead aRead, PlayerId aReader);
    HostOutput m_out;
    HolderPort* m_pPort;
    std::deque<HolderOrder> m_pending;
    std::map<PlayerId, uint64_t> m_last;
    std::map<PlayerId, OpenHolder> m_open;
    std::map<HolderId, Known> m_known;
};
} // namespace Coop
