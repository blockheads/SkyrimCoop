#pragma once
#include <animation/ClipQueue.h>
#include <core/GameLoop.h>
#include <core/Posted.h>
#include <core/Session.h>
#include <deque>
#include <variant>

namespace Coop
{
class Animation
{
  public:
    Animation(Session& aSession, AnimationPort* apPort) : m_session(aSession), m_pPort(apPort)
    {
    }
    // Workers capture the registration and the inputs together.
    void Point(const ActorKey& aSource, GraphPoint aPoint);
    void Inputs(const ActorKey& aSource, GraphRun aRun);
    void Changed(const ActorKey& aSource);
    [[nodiscard]] std::vector<GraphTime> Played() const;

    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    void Capture(GameLoop);
    void Play(GameLoop, const PlaybackActor& aActor, uint64_t aTick);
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
    };
    struct Recording
    {
        ActorKey key;
        std::variant<GraphPoint, GraphRun, std::monostate> data;
    };
    void OnPoint(const GraphPoint& aPoint);
    void OnRun(const GraphRun& aRun);
    [[nodiscard]] bool Perform(const PlaybackActor& aActor, const GraphInput& aInput);
    void Interrupt(Stream& aStream);
    Session& m_session;
    AnimationPort* m_pPort;
    Posted<Recording> m_recordings;
    std::map<SubjectId, GraphStreamId> m_refresh;
    std::map<SubjectId, Stream> m_streams;
    ClipQueue m_clips;
};
} // namespace Coop
