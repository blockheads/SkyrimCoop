#pragma once
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Session.h>
#include <deque>
#include <functional>
#include <physics/BodyPort.h>
#include <set>

namespace Coop
{
using BodyRoot = std::function<const MotionState*(SubjectId)>;
class HostBodies;

class Bodies
{
  public:
    Bodies(Session& aSession, PlaybackClock& aClock, BodyPort* apPort)
        : m_session(aSession), m_clock(aClock), m_pPort(apPort)
    {
    }
    [[nodiscard]] const BodyTrack* Current(BodyId aId) const;
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, const CopyView& aActors, std::span<const ActorSource> aSources,
                       const BodyRoot& aMotion, const std::map<SubjectId, LooseItem>& aItems,
                       HostBodies* apHost, uint64_t aNow);
    void Clear(bool aReplaced);

  private:
    struct Playback
    {
        BodyTrack track;
        std::deque<BodySample> points;
        BodySample anchor;
        BodySample sent;
        uint64_t model{};
        uint64_t started{};
        uint64_t touched{};
        bool placed{};
        bool confirmed{};
        bool knocked{};
        bool settled{};
        bool unloaded{};
    };
    struct Watch
    {
        BodySample first;
        bool waiting{};
        bool refused{};
        bool released{};
        bool remoteRelease{};
        uint8_t placements{};
        BodyId landing{};
        uint64_t waitUntil{};
    };
    void Track(const BodyTrack& aTrack, uint64_t aNow);
    void Forget(BodyId aId);
    void OnItem(const LooseItem& aItem);
    [[nodiscard]] bool Owner(const CopyView& aActors, const BodyRoot& aMotion, const BodySample& aSample) const;
    [[nodiscard]] std::optional<Grip> Moving(BodyId aId) const;
    [[nodiscard]] bool WaitForSource(const BodyScene& aScene, const BodyRead& aRead, Watch& aWatch,
                                     BodyEdit& aEdit) const;
    void Read(const CopyView& aActors, const BodyRoot& aMotion, const BodyRead& aRead, const BodyScene& aScene,
              uint64_t aNow, const LooseItem* apItem, ActionId aLast, BodyCommand& aCommand);
    void Record(Playback& aPlay, const BodySample& aSample, ActorLife aPlayer);
    void RestPiles(const BodyScene& aScene, const CopyView& aActors, uint64_t aNow);
    void Present(Playback& aPlay, const BodyRead& aRead, BodyCommand& aCommand, uint64_t aNow);
    Session& m_session;
    PlaybackClock& m_clock;
    BodyPort* m_pPort;
    std::map<BodyId, Playback> m_playing;
    std::map<BodyId, Watch> m_watch;
    std::map<SubjectId, Grip> m_items;
    ActionId m_lastRest{};
    std::set<BodyId> m_landed;
    std::map<SubjectId, ModelSetting> m_settings;
    bool m_newSetting{};
    uint64_t m_previous{};
    uint64_t m_poll{};
};
} // namespace Coop
