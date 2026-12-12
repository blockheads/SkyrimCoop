#include <Messages/PlaybackMessages.h>
#include <animation/HostGraphs.h>
#include <animation/rules/Replay.h>
#include <core/Lookup.h>

namespace Coop
{
void HostGraphs::OnPoint(PlayerId aSender, const ActorRole* apActor, const GraphPoint& aPoint)
{
    const auto body = aPoint.next.stream.body;
    const auto* previous = Find(m_streams, body.actor);
    if (!OwnsGraph(apActor, aSender, body) || !AcceptPoint(previous ? &previous->position : nullptr, aPoint))
        return;
    auto& stream = m_streams[body.actor];
    stream.owner = aSender;
    stream.position = {aPoint.next, aPoint.tick};
    stream.current = aPoint;
    stream.waiting.clear();
    m_out.Broadcast(MessageFrom<NotifyGraphPoint>(aPoint), aSender);
}

void HostGraphs::OnRun(PlayerId aSender, const ActorRole* apActor, const GraphRun& aRun)
{
    const auto body = aRun.first.stream.body;
    if (!OwnsGraph(apActor, aSender, body))
        return;
    const auto* old = Find(m_streams, body.actor);
    const auto answer = DecideRun(old ? &old->position : nullptr, aRun);
    if (answer.step == Feed::Reject)
        return;
    auto& stream = m_streams[body.actor];
    stream.owner = aSender;
    stream.position = answer.after;
    stream.current.reset();
    if (answer.step == Feed::Interrupt)
    {
        m_out.Broadcast(MessageFrom<NotifyGraphGap>(aRun.first.stream), aSender);
        m_out.SendTo(aSender, MessageFrom<NotifyGraphRefresh>(aRun.first.stream));
        return;
    }
    m_out.Broadcast(MessageFrom<NotifyGraphRun>(aRun), aSender);
}

void HostGraphs::SendPoint(Stream& aStream, PlayerId aPlayer)
{
    if (aStream.owner == aPlayer)
        return;
    if (aStream.current)
        return m_out.SendTo(aPlayer, MessageFrom<NotifyGraphPoint>(*aStream.current));
    if (aStream.waiting.insert(aPlayer).second && aStream.waiting.size() == 1)
        m_out.SendTo(aStream.owner, MessageFrom<NotifyGraphRefresh>(aStream.position.next.stream));
}

void HostGraphs::OnRefresh(PlayerId aSender, const GraphStreamId& aStream)
{
    if (auto* stream = Find(m_streams, aStream.body.actor); stream && stream->position.next.stream == aStream)
        SendPoint(*stream, aSender);
}

std::vector<GraphPoint> HostGraphs::Snapshot() const
{
    std::vector<GraphPoint> rows;
    rows.reserve(m_streams.size());
    for (const auto& [id, row] : m_streams)
        if (row.current)
            rows.push_back(*row.current);
    return rows;
}

void HostGraphs::WriteSnapshot(PlayerId aPlayer)
{
    for (auto& [id, stream] : m_streams)
        SendPoint(stream, aPlayer);
}

void HostGraphs::Retire(ActorLife aBody)
{
    m_streams.erase(aBody.actor);
}
} // namespace Coop
