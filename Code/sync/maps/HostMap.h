#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <maps/MapPort.h>
#include <maps/rules/Map.h>
#include <party/ActivityTypes.h>
#include <vector>

namespace Coop
{
class HostMap
{
  public:
    explicit HostMap(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const MapRequest& aEdit);
    void BetweenFrames(GameLoop, MapPort& aPort, bool aRestorePin);
    void Snapshot(GameLoop, PlayerId aPlayer);

  private:
    HostOutput m_out;
    PlayerId m_host;
    struct Pending
    {
        PlayerId sender{};
        MapChange change;
        MapAdmission admission{};
    };
    std::vector<Pending> m_pending;
    std::optional<MapChange> m_pin;
    std::map<uint32_t, Discovery> m_places;
};
} // namespace Coop
