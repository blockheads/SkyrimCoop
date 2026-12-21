#pragma once
#include <animation/ClipQueue.h>
#include <core/GameLoop.h>
#include <core/PlaybackClock.h>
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
    [[nodiscard]] std::vector<GraphTime> Played() const;

    void Writer(GameLoop, ActorLife aBody, PlayerId aWriter, PlayerId aHost);
    void OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aActors, bool aHidden);
    void Capture(GameLoop, std::span<const ActorSource> aSources, uint64_t aNow);
    void Play(GameLoop, const PlaybackActor& aActor, PlayerId aOwner, bool aHidden);
    void BetweenFrames(GameLoop, std::span<const ActorLife> aPaired);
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
        uint64_t due{};
        bool level{};
        std::shared_ptr<GraphJob> job;
        std::vector<uint32_t> words;
        uint64_t retryAfter{};
        // The waiting point's tick this copy asked a newer one for (QuietBacklog). A new stream starts without it.
        uint64_t idleAsked{};
    };
    bool SendPoint(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, const GraphPoint& aPoint);
    void OnPoint(const GraphPoint& aPoint, bool aHidden);
    void OnRun(const GraphRun& aRun);
    // The stream's point while a file of it is still loading.
    [[nodiscard]] static const GraphPoint* WaitingPoint(const Stream& aStream);
    [[nodiscard]] bool Ready(Stream& aStream, const ActorKey& aKey);
    void Submit(Stream& aStream, const PlaybackActor& aActor, PlaybackFrame aFrame);
    void Interrupt(Stream& aStream);
    Session& m_session;
    PlaybackClock& m_clock;
    AnimationPort* m_pPort;
    struct Recording
    {
        ActorKey key;
        GraphStreamId stream;
    };
    std::map<SubjectId, PlayerId> m_writers;
    std::map<SubjectId, Recording> m_recordings;
    std::map<SubjectId, StreamPosition> m_refresh;
    std::map<SubjectId, Stream> m_streams;
    std::vector<ActorLife> m_paired;
    std::vector<std::pair<ActorKey, GraphEvent>> m_bodyEvents;
    ClipQueue m_clips;
};
} // namespace Coop
