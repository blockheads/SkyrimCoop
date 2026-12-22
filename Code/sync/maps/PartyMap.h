#pragma once
#include <core/CellPort.h>
#include <core/GameLoop.h>
#include <core/Session.h>
#include <maps/MapPort.h>
#include <core/PlacementPort.h>
#include <set>
#include <tools/PartyTypes.h>
#include <vector>

namespace Coop
{
class HostMap;
class PartyMap
{
  public:
    PartyMap(Session& aSession, PlayerId aHost, MapPort* apPort, const CellPort* apCells,
             PlacementPort* apPlacement)
        : m_session(aSession), m_host(aHost), m_port(apPort), m_cells(apCells), m_placement(apPlacement)
    {
    }
    void Pick(std::optional<MapPoint> aPin, bool aAllowed = true);
    void Changed(uint32_t aReference);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void BetweenFrames(GameLoop, ActorLife aLocal, const PartyProfiles& aMembers, HostMap* apHost);
    void Track(GameLoop, PlayerId aPlayer, const PartyProfile& aMember, const MotionState* apMotion,
               std::optional<Location> aShown);
    void Present(GameLoop);
    void Shutdown(GameLoop);

  private:
    [[nodiscard]] std::optional<Destination> Locate(const Location& aPlace, const Destination* apLast) const;
    Session& m_session;
    PlayerId m_host;
    MapPort* m_port;
    const CellPort* m_cells;
    PlacementPort* m_placement;
    std::optional<MapChange> m_pick;
    std::optional<MapPoint> m_confirmed;
    bool m_restorePin{};
    std::set<uint32_t> m_read;
    std::vector<MapChange> m_received;
    std::optional<Destination> m_here;
    PartyMarkers m_markers;
    bool m_dirty{};
    bool m_moved{};
};
} // namespace Coop
