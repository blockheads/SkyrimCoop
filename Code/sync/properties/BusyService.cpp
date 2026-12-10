#include <properties/BusyService.h>

#include <Messages/CharacterMessages.h>
#include <core/DisconnectedEvent.h>

BusyService::BusyService(entt::dispatcher& aDispatcher) noexcept
    : m_dispatcher(aDispatcher)
{
    Listen<NotifyBusy, &BusyService::OnBusy>(m_connections, aDispatcher, this);
    Listen<NotifyRemoveCharacter, &BusyService::OnRemoveCharacter>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &BusyService::OnDisconnected>(m_connections, aDispatcher, this);
}

const Busy* BusyService::Get(uint32_t aActor, uint8_t aKind) const noexcept
{
    const auto cIt = m_entries.find({aActor, aKind});
    return cIt == m_entries.end() ? nullptr : &cIt->second;
}

void BusyService::OnBusy(const NotifyBusy& acMessage) noexcept
{
    const Busy cStarter{.Kind = acMessage.Kind, .With = acMessage.Partner, .Starter = acMessage.Starter, .Tick = acMessage.Tick, .Action = acMessage.Action};
    const Busy cPartner{.Kind = acMessage.Kind, .With = acMessage.Starter, .Starter = acMessage.Starter, .Tick = acMessage.Tick, .Action = acMessage.Action};
    if (acMessage.Set)
    {
        const auto cSet = [&](uint32_t aActor, const Busy& acEntry) {
            const auto [it, cInserted] = m_entries.insert_or_assign({aActor, acEntry.Kind}, acEntry);
            return cInserted || it->second != acEntry;
        };
        // Check before overwriting so a travel resend of the same entry does not fire again.
        const auto cSame = [&](uint32_t aActor, const Busy& acEntry) {
            const auto cIt = m_entries.find({aActor, acEntry.Kind});
            return cIt != m_entries.end() && cIt->second == acEntry;
        };
        const bool cStarterChanged = !cSame(acMessage.Starter, cStarter);
        const bool cPartnerChanged = !cSame(acMessage.Partner, cPartner);
        (void)cSet(acMessage.Starter, cStarter);
        (void)cSet(acMessage.Partner, cPartner);
        if (cStarterChanged)
            m_dispatcher.trigger(BusyChangedEvent{acMessage.Starter, cStarter, true});
        if (cPartnerChanged)
            m_dispatcher.trigger(BusyChangedEvent{acMessage.Partner, cPartner, true});
        return;
    }
    const auto cClear = [&](uint32_t aActor) {
        if (const auto cNode = m_entries.extract({aActor, acMessage.Kind}); !cNode.empty())
            m_dispatcher.trigger(BusyChangedEvent{aActor, cNode.mapped(), false});
    };
    cClear(acMessage.Starter);
    cClear(acMessage.Partner);
}

void BusyService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept
{
    std::vector<Busy> removed;
    for (auto it = m_entries.lower_bound({acMessage.SessionId, 0}); it != m_entries.end() && it->first.first == acMessage.SessionId;)
    {
        removed.push_back(std::move(it->second));
        it = m_entries.erase(it);
    }
    for (const Busy& cEntry : removed)
        m_dispatcher.trigger(BusyChangedEvent{acMessage.SessionId, cEntry, false});
}

void BusyService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    const auto entries = std::move(m_entries);
    m_entries.clear();
    for (const auto& [cKey, cEntry] : entries)
        m_dispatcher.trigger(BusyChangedEvent{cKey.first, cEntry, false});
}
