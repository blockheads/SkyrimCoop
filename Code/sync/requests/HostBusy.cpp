#include <requests/HostBusy.h>

#include <characters/HostCharacters.h>
#include <core/HostPlayers.h>
#include <core/HostRouter.h>

#include <vector>

namespace
{
NotifyBusyRefused Refused(const BusyRequest& acRequest, uint8_t aWhy) noexcept
{
    NotifyBusyRefused notify;
    notify.Kind = acRequest.Kind;
    notify.Starter = acRequest.Starter;
    notify.Partner = acRequest.Partner;
    notify.Tick = acRequest.Tick;
    notify.Detail = acRequest.Detail;
    notify.Why = aWhy;
    return notify;
}
} // namespace

HostBusy::HostBusy(HostRouter& aRouter, const HostPlayers& acPlayers, const HostCharacters& acCharacters) noexcept
    : m_players(acPlayers)
    , m_characters(acCharacters)
{
    aRouter.On(*this, &HostBusy::OnAsk);
    aRouter.On(*this, &HostBusy::OnEnd);
}

void HostBusy::OnAsk(const BusyRequest& acRequest, ConnectionId_t aSender) noexcept
{
    if (const auto cWhy = WhyNot(acRequest, aSender); cWhy != Payloads::Busy::kNone)
    {
        spdlog::info("HostBusy: {:x} asked kind {} for {:x} with {:x} at {}: refused ({})", aSender, acRequest.Kind,
                     acRequest.Starter, acRequest.Partner, acRequest.Tick, cWhy);
        m_players.SendTo(aSender, Refused(acRequest, cWhy));
        return;
    }
    Set(acRequest, aSender);
}

bool HostBusy::IsBusy(uint32_t aActor) const noexcept
{
    const auto cIt = m_entries.lower_bound({aActor, 0});
    return cIt != m_entries.end() && cIt->first.first == aActor;
}

uint8_t HostBusy::WhyNot(const BusyRequest& acRequest, ConnectionId_t aSender) const noexcept
{
    if (m_characters.OwnerOf(acRequest.Starter) != aSender)
        return Payloads::Busy::kNotOwner;
    if (acRequest.Starter == acRequest.Partner)
        return Payloads::Busy::kBusy;
    if (!m_characters.OwnerOf(acRequest.Partner))
        return Payloads::Busy::kCannotPair;
    if (IsBusy(acRequest.Starter) || IsBusy(acRequest.Partner))
        return Payloads::Busy::kBusy;
    if (const auto cRule = m_rules.find(acRequest.Kind); cRule != m_rules.end() && cRule->second)
        return cRule->second(acRequest);
    return Payloads::Busy::kNone;
}

void HostBusy::Set(const BusyRequest& acRequest, ConnectionId_t aSender) noexcept
{
    m_entries[{acRequest.Starter, acRequest.Kind}] = {
        .With = acRequest.Partner, .Starter = acRequest.Starter, .Tick = acRequest.Tick, .Owner = aSender, .Action = acRequest.Action};
    m_entries[{acRequest.Partner, acRequest.Kind}] = {
        .With = acRequest.Starter, .Starter = acRequest.Starter, .Tick = acRequest.Tick, .Owner = aSender, .Action = acRequest.Action};
    spdlog::info("HostBusy: {:x} set kind {} for {:x} with {:x} at {}", aSender, acRequest.Kind, acRequest.Starter,
                 acRequest.Partner, acRequest.Tick);
    NotifyBusy notify;
    notify.Kind = acRequest.Kind;
    notify.Starter = acRequest.Starter;
    notify.Partner = acRequest.Partner;
    notify.Tick = acRequest.Tick;
    notify.Set = true;
    notify.Action = acRequest.Action;
    m_players.SendToAll(notify);
    if (const auto cHook = m_onSet.find(acRequest.Kind); cHook != m_onSet.end() && cHook->second)
        cHook->second(acRequest, aSender);
}

void HostBusy::Clear(uint32_t aStarter, uint32_t aPartner, uint8_t aKind, uint64_t aTick) noexcept
{
    m_entries.erase({aStarter, aKind});
    m_entries.erase({aPartner, aKind});
    spdlog::info("HostBusy: kind {} for {:x} with {:x} cleared", aKind, aStarter, aPartner);
    NotifyBusy notify;
    notify.Kind = aKind;
    notify.Starter = aStarter;
    notify.Partner = aPartner;
    notify.Tick = aTick;
    notify.Set = false;
    m_players.SendToAll(notify);
    if (const auto cHook = m_onClear.find(aKind); cHook != m_onClear.end() && cHook->second)
        cHook->second(aStarter, aPartner);
}

void HostBusy::Release(uint32_t aActor, uint8_t aKind) noexcept
{
    const auto cIt = m_entries.find({aActor, aKind});
    if (cIt == m_entries.end())
        return;
    const Entry cEntry = cIt->second;
    const uint32_t cPartner = cEntry.Starter == aActor ? cEntry.With : aActor;
    Clear(cEntry.Starter, cPartner, aKind, cEntry.Tick);
}

void HostBusy::OnEnd(const BusyEndRequest& acRequest, ConnectionId_t aSender) noexcept
{
    const auto cIt = m_entries.find({acRequest.Starter, acRequest.Kind});
    if (cIt == m_entries.end() || cIt->second.Starter != acRequest.Starter || cIt->second.Owner != aSender)
        return;
    const Entry cEntry = cIt->second;
    Clear(cEntry.Starter, cEntry.With, acRequest.Kind, cEntry.Tick);
}

void HostBusy::OnGone(uint32_t aActor) noexcept
{
    struct Cleared
    {
        uint32_t Starter;
        uint32_t Partner;
        uint8_t Kind;
        uint64_t Tick;
    };
    std::vector<Cleared> cleared;
    for (auto it = m_entries.lower_bound({aActor, 0}); it != m_entries.end() && it->first.first == aActor; ++it)
    {
        const Entry& cEntry = it->second;
        const uint32_t cPartner = cEntry.Starter == aActor ? cEntry.With : aActor;
        cleared.push_back({cEntry.Starter, cPartner, it->first.second, cEntry.Tick});
    }
    for (const Cleared& cCleared : cleared)
        Clear(cCleared.Starter, cCleared.Partner, cCleared.Kind, cCleared.Tick);
}

void HostBusy::OnPlayerLeft(ConnectionId_t aPlayer) noexcept
{
    struct Cleared
    {
        uint32_t Starter;
        uint32_t Partner;
        uint8_t Kind;
        uint64_t Tick;
    };
    std::vector<Cleared> cleared;
    for (const auto& [cKey, cEntry] : m_entries)
        if (cKey.first == cEntry.Starter && cEntry.Owner == aPlayer)
            cleared.push_back({cEntry.Starter, cEntry.With, cKey.second, cEntry.Tick});
    for (const Cleared& cCleared : cleared)
        Clear(cCleared.Starter, cCleared.Partner, cCleared.Kind, cCleared.Tick);
}

void HostBusy::SendAll(ConnectionId_t aPlayer) const noexcept
{
    for (const auto& [cKey, cEntry] : m_entries)
    {
        if (cKey.first != cEntry.Starter)
            continue;
        NotifyBusy notify;
        notify.Kind = cKey.second;
        notify.Starter = cEntry.Starter;
        notify.Partner = cEntry.With;
        notify.Tick = cEntry.Tick;
        notify.Set = true;
        notify.Action = cEntry.Action;
        m_players.SendTo(aPlayer, notify);
    }
}

HostBusy::ConnectionId_t HostBusy::PartnerOf(uint32_t aActor, uint8_t aKind) const noexcept
{
    const auto cIt = m_entries.find({aActor, aKind});
    if (cIt == m_entries.end() || cIt->second.Starter == aActor)
        return 0;
    return cIt->second.Owner;
}
