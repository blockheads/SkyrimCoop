#pragma once

#include <NoCopyMove.h>
#include <cstdint>
#include <game/NetworkGame.h>
#include <join/SteamRoom.h>
#include <string>

namespace Coop
{
// Keep the room alive between visits to receive invites at the menu and in solo play.
class Visit
{
  public:
    Visit(SteamPort& aSteam, GamePorts aPorts, LocalInstall aInstall);
    ~Visit();
    NO_COPY_MOVE(Visit);

    [[nodiscard]] uint16_t Host(WorldId aWorld, Character aLocal, const WorldSave* apSaved = nullptr);
    [[nodiscard]] bool Join(uint64_t aLobby);
    void Close();

    // Continue between-frame cleanup after Close until Network().Closed().
    void BetweenFrames();
    // Poll even when solo. Route changes are already applied.
    [[nodiscard]] SteamRoom::Events Update(uint64_t aNow);

    [[nodiscard]] SteamRoom& Room()
    {
        return m_room;
    }
    [[nodiscard]] NetworkGame& Network()
    {
        return m_network;
    }
    // A failed visit keeps its reason until the next start.
    [[nodiscard]] const std::string& Problem() const
    {
        return m_network.Problem();
    }
    [[nodiscard]] JoinReason Reason() const
    {
        return m_network.Reason();
    }

  private:
    [[nodiscard]] bool Linked() const;
    SteamRoom m_room;
    NetworkGame m_network;
};
} // namespace Coop
