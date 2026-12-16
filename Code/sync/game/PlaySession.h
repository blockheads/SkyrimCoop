#pragma once
#include <NoCopyMove.h>
#include <game/PlayPort.h>
#include <game/Progress.h>
#include <game/Visit.h>
#include <join/rules/Play.h>
#include <utility>

namespace Coop
{
// One main-loop owner for the Steam visit or a directly connected game.
class PlaySession final
{
  public:
    PlaySession(NetworkGame& aNetwork, PlayPort& aPort) : m_network(aNetwork), m_port(aPort)
    {
    }
    PlaySession(Visit& aVisit, PlayPort& aPort) : m_network(aVisit.Network()), m_port(aPort), m_visit(&aVisit)
    {
    }
    ~PlaySession() = default;
    NO_COPY_MOVE(PlaySession);

    [[nodiscard]] uint16_t Host(uint64_t aAccount);
    void Joining(uint64_t aAccount);
    void Selected();
    void Displaced()
    {
        m_exit.changedRoom = true;
    }
    void Leave(GuestDeparture aCause = GuestDeparture::Quit, uint64_t aNextLobby = 0);
    void BetweenFrames(bool aCreating = false);

    [[nodiscard]] bool Idle() const
    {
        return m_stage == Stage::Idle && m_network.Closed();
    }
    [[nodiscard]] bool Leaving() const
    {
        return m_exit.cause != GuestDeparture::None;
    }
    [[nodiscard]] bool Stalled() const
    {
        return m_exit.stalled;
    }
    [[nodiscard]] uint64_t TakeInvite()
    {
        return Leaving() ? 0 : std::exchange(m_nextLobby, 0);
    }
    [[nodiscard]] const std::string& Problem() const
    {
        return m_problem.empty() ? m_network.Problem() : m_problem;
    }

  private:
    enum class Stage : uint8_t
    {
        Idle,
        Choosing,
        Host,
        Guest
    };
    void TrackHost(WorldId aWorld, Character aPlayer);
    [[nodiscard]] bool HostFrame(const PlayFrame& aFrame);
    void Hold();
    void Resume();
    void Service(uint64_t aNow);
    bool Publish();
    [[nodiscard]] ProgressResult Capture(const PlayFrame& aFrame, ProgressBoundary aBoundary);
    void LeaveParty(const PlayFrame& aFrame);
    void Disconnect();
    void Depart(const PlayFrame& aFrame, bool aCreating);
    void Finish();

    NetworkGame& m_network;
    PlayPort& m_port;
    Visit* m_visit{};
    uint64_t m_account{};
    Stage m_stage{};
    Departure m_exit;
    Progress m_progress;
    std::shared_ptr<const SaveAccess> m_lastHost;
    bool m_reading{};
    std::string m_problem;
    uint64_t m_nextLobby{};
};
} // namespace Coop
