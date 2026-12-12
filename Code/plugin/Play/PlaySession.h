#pragma once
#include <Play/Progress.h>
#include <Play/Travelers.h>
#include <game/Visit.h>
#include <join/rules/SaveRequests.h>

namespace Coop::Runtime
{
// Both Steam and the harness own a NetworkGame. Their only differences are discovery and account lookup.
class PlaySession final
{
  public:
    explicit PlaySession(NetworkGame& aNetwork) : m_network(aNetwork)
    {
    }
    explicit PlaySession(Visit& aVisit) : m_network(aVisit.Network()), m_visit(&aVisit)
    {
    }

    [[nodiscard]] uint16_t Host(uint64_t aAccount);
    void Joining(uint64_t aAccount);
    void Update();
    void BetweenFrames(bool aCreating = false);
    void Leave(GuestDeparture aCause = GuestDeparture::Quit);
    [[nodiscard]] bool Idle() const
    {
        return m_mode == SaveMode::Solo && m_network.Closed();
    }
    [[nodiscard]] bool Leaving() const
    {
        return m_departure != GuestDeparture::None;
    }
    [[nodiscard]] bool Stalled() const
    {
        return m_stalled;
    }
    [[nodiscard]] Travelers& Profiles()
    {
        return m_profiles;
    }
    [[nodiscard]] std::vector<uint64_t> Invites()
    {
        return std::exchange(m_invites, {});
    }
    void Displaced()
    {
        m_changedRoom = true;
    }
    [[nodiscard]] const std::string& Problem() const
    {
        return m_problem.empty() ? m_network.Problem() : m_problem;
    }

  private:
    void Service();
    void Publish();
    bool RestoreHost(LoadResult aLoad);
    void Capture();
    void Depart();
    void Finish();
    void StopNetwork();

    NetworkGame& m_network;
    Visit* m_visit{};
    Travelers m_profiles;
    Progress m_progress;
    uint64_t m_account{};
    SaveMode m_mode{SaveMode::Solo};
    GuestDeparture m_departure{};
    uint32_t m_fades{};
    uint64_t m_lastFade{};
    bool m_stalled{};
    bool m_changedRoom{};
    bool m_reading{};
    bool m_serviced{};
    std::string m_problem;
    std::vector<uint64_t> m_invites;
};
} // namespace Coop::Runtime
