#pragma once
#include <animation/ReplayTypes.h>
#include <copy/CopyTypes.h>
#include <core/Session.h>
#include <map>
#include <optional>

namespace Coop
{
class HostGraphs
{
  public:
    explicit HostGraphs(Session& aSession) : m_out(aSession)
    {
    }
    void Restore(const ActorRole& aRole, GraphPoint aPoint);
    void OnPoint(PlayerId aSender, const ActorRole* apActor, const GraphPoint& aPoint);
    void OnRun(PlayerId aSender, const ActorRole* apActor, const GraphRun& aRun);
    void OnEnd(PlayerId aSender, const ActorRole* apActor, GraphStreamId aStream);
    void OnRefresh(PlayerId aSender, const GraphStreamId& aStream);
    [[nodiscard]] std::vector<GraphPoint> Snapshot() const;
    void WriteSnapshot(PlayerId aPlayer);
    void Retire(ActorLife aBody);

  private:
    struct Stream
    {
        PlayerId owner{};
        StreamPosition position;
        std::optional<GraphPoint> current;
        bool refreshing{};
    };
    void SendPoint(Stream& aStream, PlayerId aPlayer);
    HostOutput m_out;
    std::map<SubjectId, Stream> m_streams;
};
} // namespace Coop
