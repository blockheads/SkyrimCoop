#pragma once
#include <animation/ClipQueue.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <deque>
#include <variant>

namespace Coop
{
struct CopyView;
class Animation
{
  public:
    Animation(Session& aSession, PlaybackClock& aClock, AnimationPort* apPort)
        : m_session(aSession), m_clock(aClock), m_pPort(apPort)
    {
    }
    // Workers capture the registration and the inputs together.
    void Point(const ActorKey& aSource, GraphPoint aPoint);
    void Inputs(const ActorKey& aSource, GraphRun aRun);
    void Changed(const ActorKey& aSource);
    [[nodiscard]] std::vector<GraphTime> Played() const;

    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aActors);
    void Capture(GameLoop, ActorLife aLocal, uint64_t aNow);
    void Play(GameLoop, const PlaybackActor& aActor, PlayerId aOwner);
    void BetweenFrames(GameLoop);
    void Shutdown(GameLoop);

  private:
    struct Stream
    {
        StreamPosition position;
        std::optional<GraphPoint> point;
        std::optional<ActorKey> installed;
        std::deque<TimedInput> inputs;
        std::vector<std::shared_ptr<ClipTicket>> loads;
        uint64_t played{};
        std::shared_ptr<GraphJob> job;
    };
    bool SendPoint(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, const GraphPoint& aPoint);
    void OnPoint(const GraphPoint& aPoint);
    void OnRun(const GraphRun& aRun);
    [[nodiscard]] bool Ready(Stream& aStream, const ActorKey& aKey);
    void Submit(Stream& aStream, const PlaybackActor& aActor, PlaybackFrame aFrame);
    void Interrupt(Stream& aStream);
    Session& m_session;
    PlaybackClock& m_clock;
    AnimationPort* m_pPort;
    Posted<GraphRecording> m_recordings;
    std::map<SubjectId, StreamPosition> m_refresh;
    std::map<SubjectId, Stream> m_streams;
    ClipQueue m_clips;
};
} // namespace Coop
