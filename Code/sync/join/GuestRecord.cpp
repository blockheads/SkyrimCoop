#include <join/GuestRecord.h>

#include <join/IJoinBridge.h>
#include <core/PlayerProgressEvent.h>
#include <core/RecordDeclaredEvent.h>
#include <items/EquipmentChangeEvent.h>
#include <actorstate/HealthChangeEvent.h>
#include <magic/SpellCastEvent.h>
#include <items/InventoryChangeEvent.h>
#include <core/MenuEvent.h>
#include <core/SessionLeavingEvent.h>
#include <core/UpdateEvent.h>
#include <Messages/JoinMessages.h>
#include <Messages/ItemMessages.h>
#include <join/JoinService.h>
#include <core/TransportService.h>
#include <core/World.h>
#include <core/CharacterRecords.h>
#include <core/Profile.h>

GuestRecord::GuestRecord(World& aWorld, entt::dispatcher& aDispatcher, IJoinBridge& aBridge) noexcept
    : m_world(aWorld)
    , m_bridge(aBridge)
{
    Listen<InventoryChangeEvent, &GuestRecord::OnInventory>(m_connections, aDispatcher, this);
    Listen<EquipmentChangeEvent, &GuestRecord::OnEquipment>(m_connections, aDispatcher, this);
    Listen<PlayerProgressEvent, &GuestRecord::OnProgress>(m_connections, aDispatcher, this);
    Listen<NotifyPartyGold, &GuestRecord::OnPartyGold>(m_connections, aDispatcher, this);
    Listen<MenuEvent, &GuestRecord::OnMenu>(m_connections, aDispatcher, this);
    Listen<HealthChangeEvent, &GuestRecord::OnHealth>(m_connections, aDispatcher, this);
    Listen<SpellCastEvent, &GuestRecord::OnCast>(m_connections, aDispatcher, this);
    Listen<RecordDeclaredEvent, &GuestRecord::OnDeclared>(m_connections, aDispatcher, this);
    Listen<SessionLeavingEvent, &GuestRecord::OnLeaving>(m_connections, aDispatcher, this);
}

void GuestRecord::OnLeaving(const SessionLeavingEvent&) noexcept
{
    if (m_changed && !m_bridge.IsAtMainMenu())
        Send();
}

void GuestRecord::OnHealth(const HealthChangeEvent& acEvent) noexcept
{
    m_changed |= acEvent.HitteeId == kPlayerForm;
}

void GuestRecord::OnCast(const SpellCastEvent& acEvent) noexcept
{
    m_changed |= acEvent.CasterFormId == kPlayerForm;
}

// Perks, spells, training and books change through menus.
void GuestRecord::OnMenu(const MenuEvent& acEvent) noexcept
{
    if (acEvent.Opening)
        return;
    m_changed = true;
    // The race menu changes who the character is: the host's next save must have it (docs/re/systems/names.md).
    if (acEvent.Menu == "RaceSex Menu")
        m_sinceSent = kSeconds;
}

void GuestRecord::OnDeclared(const RecordDeclaredEvent& acEvent) noexcept
{
    // Its player took another name (the race menu, a load, a script).
    if (acEvent.Kind != RecordKind::kName || !acEvent.Player)
        return;
    m_changed = true;
    m_sinceSent = kSeconds;
}

void GuestRecord::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    PROFILE_ZONE("GuestRecord::OnUpdate");
    m_sinceSent += acEvent.Delta;
    if (m_changed && m_sinceSent >= kSeconds)
        Send();
}

bool GuestRecord::Send() noexcept
{
    PlayerRecordRequest request;
    request.Record = m_bridge.ReadPlayer();
    request.Record.Knowledge = m_bridge.ReadKnowledge();
    const JoinService& cJoin = m_world.ctx().at<JoinService>();
    request.Record.Account = cJoin.PlayerKey();
    request.Record.CharacterId = cJoin.CharacterId();
    request.Record.LastWorld = cJoin.HostWorld();
    if (!m_world.GetTransport().Send(request))
        return false;
    // The character travels with its player: this machine keeps it too (CharacterChoice::Applies).
    m_bridge.WriteCharacter(request.Record.CharacterId, CharacterRecords::EncodeOne(request.Record));
    spdlog::debug("GuestRecord: sent {:016x} ({}, level {}, {} items, {} carried)", request.Record.CharacterId, request.Record.Name, request.Record.Level,
                  request.Record.Items.Entries.size(),
                  std::ranges::fold_left(request.Record.Items.Entries, 0, [](int aSum, const auto& acEntry) { return aSum + acEntry.Count; }));
    m_changed = false;
    m_sinceSent = 0.0;
    return true;
}
