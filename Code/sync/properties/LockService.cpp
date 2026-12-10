#include <properties/LockService.h>

#include <Messages/CharacterMessages.h>
#include <core/DisconnectedEvent.h>

LockService::LockService(entt::dispatcher& aDispatcher) noexcept
    : m_dispatcher(aDispatcher)
{
    Listen<NotifyLock, &LockService::OnLock>(m_connections, aDispatcher, this);
    Listen<NotifyRemoveCharacter, &LockService::OnRemoveCharacter>(m_connections, aDispatcher, this);
    Listen<DisconnectedEvent, &LockService::OnDisconnected>(m_connections, aDispatcher, this);
}

const ActorLock* LockService::Get(uint32_t aActor, uint8_t aKind) const noexcept
{
    const auto cIt = m_entries.find(aActor);
    return cIt != m_entries.end() && cIt->second.Kind == aKind ? &cIt->second : nullptr;
}

const ActorLock* LockService::Started(uint32_t aActor, uint8_t aKind) const noexcept
{
    const ActorLock* cpLock = Get(aActor, aKind);
    return cpLock && cpLock->Starter == aActor ? cpLock : nullptr;
}

void LockService::OnLock(const NotifyLock& acMessage) noexcept
{
    const ActorLock cStarter{.Kind = acMessage.Kind, .With = acMessage.Partner, .Starter = acMessage.Starter, .Tick = acMessage.Tick, .Action = acMessage.Action};
    const ActorLock cPartner{.Kind = acMessage.Kind, .With = acMessage.Starter, .Starter = acMessage.Starter, .Tick = acMessage.Tick, .Action = acMessage.Action};
    if (acMessage.Set)
    {
        // Check before overwriting so a travel resend of the same entry does not fire again.
        const auto cSame = [&](uint32_t aActor, const ActorLock& acEntry) {
            const auto cIt = m_entries.find(aActor);
            return cIt != m_entries.end() && cIt->second == acEntry;
        };
        const bool cStarterChanged = !cSame(acMessage.Starter, cStarter);
        const bool cPartnerChanged = !cSame(acMessage.Partner, cPartner);
        m_entries.insert_or_assign(acMessage.Starter, cStarter);
        m_entries.insert_or_assign(acMessage.Partner, cPartner);
        if (cStarterChanged)
            m_dispatcher.trigger(LockChangedEvent{acMessage.Starter, cStarter, true});
        if (cPartnerChanged)
            m_dispatcher.trigger(LockChangedEvent{acMessage.Partner, cPartner, true});
        return;
    }
    const auto cClear = [&](uint32_t aActor) {
        const auto cIt = m_entries.find(aActor);
        if (cIt == m_entries.end() || cIt->second.Kind != acMessage.Kind)
            return;
        const ActorLock cEntry = std::move(cIt->second);
        m_entries.erase(cIt);
        m_dispatcher.trigger(LockChangedEvent{aActor, cEntry, false});
    };
    cClear(acMessage.Starter);
    cClear(acMessage.Partner);
}

void LockService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) noexcept
{
    if (const auto cNode = m_entries.extract(acMessage.SessionId); !cNode.empty())
        m_dispatcher.trigger(LockChangedEvent{acMessage.SessionId, cNode.mapped(), false});
}

void LockService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    const auto entries = std::move(m_entries);
    m_entries.clear();
    for (const auto& [cActor, cEntry] : entries)
        m_dispatcher.trigger(LockChangedEvent{cActor, cEntry, false});
}
