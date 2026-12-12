#pragma once

#include <NoCopyMove.h>
#include <cstdint>
#include <game/NetworkGame.h>
#include <join/SteamRoom.h>
#include <string>
#include <string_view>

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

    // Use Frame when both phases run on the main loop, or split them across the main loop and VM update.
    [[nodiscard]] SteamRoom::Events Frame(uint64_t aNow);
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
    // The last failure lasts until the next start. A refusal on a live host is only a notice.
    [[nodiscard]] const std::string& Problem() const
    {
        return m_problem;
    }
    [[nodiscard]] std::string_view Notification() const;

  private:
    [[nodiscard]] bool Linked() const;
    void Fail(std::string aReason);

    SteamRoom m_room;
    NetworkGame m_network;
    std::string m_problem;
};
} // namespace Coop
