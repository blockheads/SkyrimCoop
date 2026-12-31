#pragma once
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <core/CellPort.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Session.h>
#include <deque>
#include <map>
#include <movement/MovementPort.h>
#include <movement/rules/Path.h>
#include <set>
#include <span>
#include <vector>

namespace Coop
{
class Motion
{
  public:
    Motion(Session& aSession, PlaybackClock& aClock, MovementPort* apPort, const CellPort* apCells)
        : m_session(aSession), m_clock(aClock), m_pPort(apPort), m_cells(apCells)
    {
    }
    void Change(const MotionEdit& aEdit);
    void Report(const MovementReport& aReport, std::optional<int32_t> aLight = {});
    [[nodiscard]] std::optional<Location> Displayed(GameLoop, ActorLife aBody) const;
    [[nodiscard]] const MotionState* Current(SubjectId aId) const;
    [[nodiscard]] bool Positioned(const ActorKey& aKey) const;
    // The owner's latest report comes from a cell this game has not loaded.
    [[nodiscard]] bool Elsewhere(const ActorLife& aBody) const;
    [[nodiscard]] uint64_t Stamp() const
    {
        return m_frame.tick;
    }
    [[nodiscard]] uint64_t Playback() const
    {
        return m_clock.Tick();
    }

    [[nodiscard]] std::optional<ActorSample> Capture(GameLoop, std::span<const ActorSource> aSources,
                                                     const CopyView& aActors, uint64_t aNow,
                                                     std::optional<ActorLife> aDriving, bool aPassenger,
                                                     std::optional<int32_t> aLight);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void Advance(GameLoop, uint64_t aNow);
    void Present(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                 std::span<const ActorLife> aAttached, std::span<const ActorLife> aPaired,
                 std::span<const ActorLife> aSliding, std::optional<ActorLife> aDriving);

  private:
    void RecordCopyFalls(const CopyView& aActors, uint64_t aNow);
    struct Track
    {
        MotionState state;
        std::deque<ActorSample> points;
        bool jump{};
        Correction correction{};
        std::optional<Location> predicted;
        ActorKey landed{};
        Location goal{}; // where the last frame drove it
        bool attached{};
        [[nodiscard]] Location Target(uint64_t aTick) const;
        void Append(const ActorSample& aPoint, uint64_t aTick);
    };
    // Places a copy, or says where its engine takes it.
    [[nodiscard]] std::optional<DriveTarget> Follow(const CopyView& aActors, Track& aTrack, const Representation* apRow,
                                                    const Location& aPrior, bool aSlides);
    Session& m_session;
    PlaybackClock& m_clock;
    MovementPort* m_pPort;
    const CellPort* m_cells;
    MovementFrame m_frame;
    std::optional<PassengerSeat> m_seat;
    std::map<SubjectId, Track> m_tracks;
    std::set<SubjectId> m_ragdolls;
    std::map<SubjectId, MovementHistory> m_history;
};
} // namespace Coop
