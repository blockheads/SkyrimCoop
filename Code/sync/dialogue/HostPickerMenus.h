#pragma once

#include <NoCopyMove.h>
#include <Structs/ScriptValue.h>
#include <network/ENetInterface.h>

#include <vector>

struct HostRouter;
struct HostNetwork;
struct HostPlayers;
struct HostCharacters;
struct RoutedCallRequest;
struct PickerMenuClosedRequest;

// The host's rule for a menu a line opens for its picker (PickerMenus.h): it goes to that player's game, the host's
// own included, and one player at a time uses its reference, until that game says the menu closed or never opened,
// the player leaves or the reference does.
struct HostPickerMenus
{
    using ConnectionId_t = Net::ConnectionId_t;

    HostPickerMenus(HostRouter& aRouter, HostNetwork& aNetwork, const HostPlayers& acPlayers,
                    const HostCharacters& acCharacters) noexcept;
    ~HostPickerMenus() noexcept = default;
    NO_COPY_MOVE(HostPickerMenus);

    // The host's game asks for a menu for a player (RoutedCallRequest, CallTo::kPicker; HostPlayerNatives).
    void Open(const RoutedCallRequest& acRequest, ConnectionId_t aSender) noexcept;
    void OnPlayerLeft(ConnectionId_t aPlayer) noexcept;
    // An actor left the session: a menu on it is over.
    void OnActorRemoved(uint32_t aSessionId) noexcept;

  private:
    void OnClosed(const PickerMenuClosedRequest& acRequest, ConnectionId_t aSender) noexcept;

    struct InUse
    {
        ScriptValue Reference;
        ConnectionId_t Player{};
    };
    HostNetwork& m_network;
    const HostPlayers& m_players;
    const HostCharacters& m_characters;
    std::vector<InUse> m_inUse;
};
