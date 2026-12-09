#include <dialogue/HostPickerMenus.h>

#include <Structs/DialogueMessages.h>
#include <Structs/ScriptMessages.h>
#include <Structs/SessionMessages.h>
#include <characters/HostCharacters.h>
#include <core/HostNetwork.h>
#include <core/HostPlayers.h>
#include <core/HostRouter.h>

#include <spdlog/spdlog.h>

#include <algorithm>

HostPickerMenus::HostPickerMenus(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers,
                                 const HostCharacters& acCharacters) noexcept
    : m_network(aNetwork), m_players(acPlayers), m_characters(acCharacters)
{
    aRouter.On(*this, &HostPickerMenus::OnClosed);
}

void HostPickerMenus::Open(const RoutedCallRequest& acRequest, ConnectionId_t aSender) noexcept
{
    // Only the host's game runs the lines that open them.
    const ConnectionId_t cPicker = m_characters.OwnerOf(acRequest.SessionId);
    if (aSender != m_players.Host() || !cPicker)
    {
        spdlog::warn("HostPickerMenus: {}.{} from {:x} for {:x}: not the host's, or no player", acRequest.Call.Class,
                     acRequest.Call.Function, aSender, acRequest.SessionId);
        return;
    }
    if (std::ranges::contains(m_inUse, acRequest.Call.Self, &InUse::Reference))
    {
        spdlog::info("HostPickerMenus: {}.{} for {:x}: in use by another player", acRequest.Call.Class,
                     acRequest.Call.Function, cPicker);
        NotifyChatMessageBroadcast busy;
        busy.ChatMessage = "Another player is using that.";
        m_network.Send(cPicker, busy);
        return;
    }
    m_inUse.push_back({acRequest.Call.Self, cPicker});
    NotifyRoutedCall notify;
    static_cast<Payloads::RoutedCall&>(notify) = acRequest;
    m_network.Send(cPicker, notify);
}

void HostPickerMenus::OnClosed(const PickerMenuClosedRequest& acRequest, ConnectionId_t aSender) noexcept
{
    std::erase_if(
        m_inUse, [&](const InUse& acUse) { return acUse.Reference == acRequest.Reference && acUse.Player == aSender; });
}

void HostPickerMenus::OnPlayerLeft(ConnectionId_t aPlayer) noexcept
{
    std::erase_if(m_inUse, [aPlayer](const InUse& acUse) { return acUse.Player == aPlayer; });
}

void HostPickerMenus::OnActorRemoved(uint32_t aSessionId) noexcept
{
    std::erase_if(m_inUse, [aSessionId](const InUse& acUse) {
        const auto* cpForm = std::get_if<ScriptForm>(&acUse.Reference);
        return cpForm && cpForm->SessionId == aSessionId;
    });
}
