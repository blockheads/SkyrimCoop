#include <Messages/PlaybackMessages.h>
#include <animation/HostGraphs.h>
#include <animation/rules/Replay.h>
#include <animation/rules/Stream.h>
#include <core/Lookup.h>

namespace Coop
{
void HostGraphs::OnPoint(PlayerId aSender, const ActorRole& aActor, const GraphPoint& aPoint)
{
    const auto body = aPoint.next.stream.body;
    const auto* previous = Find(m_streams, body.actor);
    switch (DecidePointAnswer(aActor, aSender, previous ? &previous->position : nullptr,
                              previous && previous->refreshing, aPoint))
    {
    case PointAnswer::Ignore:
        return;
    case PointAnswer::AskAgain:
        if (previous)
            m_out.SendTo(aSender, MessageFrom<NotifyGraphRefresh>(previous->position));
        return;
    case PointAnswer::Accept:
        break;
    }
    auto& stream = m_streams[body.actor];
    stream.owner = aSender;
    stream.position = {aPoint.next, aPoint.tick};
    stream.current = aPoint;
    stream.refreshing = false;
    m_out.Broadcast(MessageFrom<NotifyGraphPoint>(aPoint), aSender);
}

void HostGraphs::OnRun(PlayerId aSender, const ActorRole& aActor, const GraphRun& aRun)
{
    const auto body = aRun.first.stream.body;
    if (!OwnsGraph(aActor, aSender, body))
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
        stream.refreshing = true;
        m_out.Broadcast(MessageFrom<NotifyGraphGap>(aRun.first.stream), aSender);
        m_out.SendTo(aSender, MessageFrom<NotifyGraphRefresh>(stream.position));
        return;
    }
    m_out.Broadcast(MessageFrom<NotifyGraphRun>(aRun), aSender);
}

void HostGraphs::OnEnd(PlayerId aSender, const ActorRole& aActor, GraphStreamId aStream)
{
    auto* current = Find(m_streams, aStream.body.actor);
    if (!current || !OwnsGraph(aActor, aSender, aStream.body) || !CanEndGraph(current->position, aStream))
        return;
    current->position.state = GraphPhase::Ended;
    current->current.reset();
    current->refreshing = false;
    m_out.Broadcast(MessageFrom<NotifyGraphEnd>(aStream), aSender);
}

void HostGraphs::SendPoint(Stream& aStream, PlayerId aPlayer)
{
    switch (DecideSupply(aStream.owner, aPlayer, aStream.position, aStream.current.has_value(), aStream.refreshing))
    {
    case PointSupply::Nothing:
        break;
    case PointSupply::Cached:
        if (aStream.current)
            m_out.SendTo(aPlayer, MessageFrom<NotifyGraphPoint>(*aStream.current));
        break;
    case PointSupply::AskWriter:
        aStream.refreshing = true;
        m_out.SendTo(aStream.owner, MessageFrom<NotifyGraphRefresh>(aStream.position));
        break;
    }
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
