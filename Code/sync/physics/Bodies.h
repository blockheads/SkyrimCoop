#pragma once
#include <core/CellPort.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Session.h>
#include <deque>
#include <functional>
#include <physics/BodyPort.h>
#include <physics/rules/Playback.h>
#include <physics/rules/Watch.h>
#include <set>

namespace Coop
{
struct BodyRoot
{
    std::function<const MotionState*(SubjectId)> motion;
    std::function<bool(ActorLife)> toldDeath; // this game's own kill, ahead of the actor's record
};
class HostBodies;
struct BodyPoint;

class Bodies
{
  public:
    Bodies(Session& aSession, PlaybackClock& aClock, BodyPort* apPort, const CellPort* apCells)
        : m_session(aSession), m_clock(aClock), m_pPort(apPort), m_cells(apCells)
    {
    }
    [[nodiscard]] const BodyTrack* Current(BodyId aId) const;
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                       const BodyRoot& aMotion, const std::map<SubjectId, LooseItem>& aItems,
                       const std::map<SubjectId, Pose>& aShown, HostBodies* apHost, uint64_t aNow);
    void Shutdown(bool aReplaced);

  private:
    struct Playback
    {
        BodyTrack track;
        std::deque<BodySample> points;
        std::optional<FlightStart> start; // an actor's ragdoll taking up the flight
        uint64_t model{};
        uint64_t reached{}; // model whose native pose matched this track's pose
        uint64_t started{};
        uint64_t touched{};
        uint8_t repairs{};
        bool final{}; // one loose body put exactly on this rest (FollowRest)
        uint8_t corrections{};  // puts back on that rest after a push (KeepRest)
        bool knocked{};
    };
    struct LocalBody
    {
        BodyWatch watch;
        BodySample anchor;
        std::optional<Playback> play;
    };
    void Track(const BodyTrack& aTrack, uint64_t aNow);
    void Forget(BodyId aId);
    void OnItem(const LooseItem& aItem, uint64_t aNow);
    [[nodiscard]] bool Owner(const CopyView& aActors, const BodyRoot& aMotion, const BodySample& aSample) const;
    [[nodiscard]] std::optional<Grip> Moving(BodyId aId) const;
    [[nodiscard]] BodyContact Source(const BodyScene& aScene, const BodyRead& aRead, BodyWatch aWatch) const;
    [[nodiscard]] bool FollowHold(const LooseItem& aItem, PlayerId aHere, const BodyRead& aRead, const Pose* apShown,
                                  BodyCommand& aCommand);
    void Read(const CopyView& aActors, const BodyRoot& aMotion, const BodyRead& aRead, const BodyScene& aScene,
              uint64_t aNow, const LooseItem* apItem, const Pose* apShown, ActionId aLast, BodyCommand& aCommand);
    void Record(LocalBody& aBody, const BodyPoint& aSample, ActorLife aPlayer);
    void RestPiles(const BodyScene& aScene, const CopyView& aActors, uint64_t aNow);
    void ApplySettings();
    [[nodiscard]] BodyScene ReadScene(const CopyView& aActors, std::span<const ActorSource> aSources,
                                      const std::map<SubjectId, Pose>& aShown, bool aPoll);
    void MoveStranded(BodyScene& aScene, bool aHosting);
    void DropPlayed(const BodyScene& aScene, HostBodies* apHost, uint64_t aNow, bool aPoll);
    void Present(LocalBody& aBody, const BodyRead& aRead, BodyCommand& aCommand, uint64_t aNow, bool aRepair = false);
    static void PlacedAsleep(Playback& aPlay, const BodySample& aSeen, const BodySample& aGoal, uint64_t aNow,
                             bool aRepair);
    void Drive(Playback& aPlay, const BodyRead& aRead, const BodySample& aGoal, bool aFirst, uint64_t aNow,
               BodyCommand& aCommand) const;
    Session& m_session;
    PlaybackClock& m_clock;
    BodyPort* m_pPort;
    const CellPort* m_cells;
    std::map<BodyId, LocalBody> m_bodies;
    std::map<SubjectId, Grip> m_items;
    ActionId m_lastRest{};
    std::set<BodyId> m_landed;
    std::map<SubjectId, ModelSetting> m_settings;
    bool m_newSetting{};
    uint64_t m_previous{};
    uint64_t m_poll{};
};
} // namespace Coop
