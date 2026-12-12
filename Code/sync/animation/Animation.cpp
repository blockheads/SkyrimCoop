#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <animation/Animation.h>
#include <animation/rules/Replay.h>
#include <core/Lookup.h>
#include <utility>

namespace Coop
{
void Animation::Point(const ActorKey& aSource, GraphPoint aPoint)
{
    m_recordings.Post({aSource, std::move(aPoint)});
}

void Animation::Inputs(const ActorKey& aSource, GraphRun aRun)
{
    m_recordings.Post({aSource, std::move(aRun)});
}

void Animation::Changed(const ActorKey& aSource)
{
    m_recordings.Post({aSource, std::monostate{}});
}

void Animation::Capture(GameLoop)
{
    if (!m_pPort)
        return;
    const auto world = m_session.World();
    for (const auto& recording : m_recordings.Drain())
    {
        const auto& key = recording.key;
        const auto graph = m_pPort->ObserveGraph(world, key.body);
        if (const auto* point = std::get_if<GraphPoint>(&recording.data))
        {
            if (CanCapture(world, key, graph, point->next.stream) && graph && graph->project == point->project)
                m_session.Send(MessageFrom<RequestGraphPoint>(*point));
        }
        else if (const auto* run = std::get_if<GraphRun>(&recording.data))
        {
            if (CanCapture(world, key, graph, run->first.stream))
                m_session.Send(MessageFrom<RequestGraphRun>(*run));
        }
        else if (CanBind(key, graph))
            m_refresh[key.body.actor] = {key.body};
    }
    for (const auto& [id, stream] : std::exchange(m_refresh, {}))
    {
        const auto graph = m_pPort->ObserveGraph(world, stream.body);
        if (!graph)
            continue;
        const auto point = m_pPort->Capture(graph->key);
        if (point && CanCapture(world, graph->key, graph, point->next.stream) && graph->project == point->project)
            m_session.Send(MessageFrom<RequestGraphPoint>(*point));
    }
}

void Animation::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_streams.erase(retired->actor);
        m_refresh.erase(retired->actor);
    }
    if (const auto* refresh = MessageAs<NotifyGraphRefresh>(aNotice))
        m_refresh[refresh->body.actor] = *refresh;
    if (const auto* gap = MessageAs<NotifyGraphGap>(aNotice))
    {
        auto& stream = m_streams[gap->body.actor];
        stream = {};
        stream.position.next.stream = *gap;
        stream.position.interrupted = true;
    }
    if (const auto* point = MessageAs<NotifyGraphPoint>(aNotice))
        OnPoint(*point);
    if (const auto* run = MessageAs<NotifyGraphRun>(aNotice))
        OnRun(*run);
}

void Animation::OnPoint(const GraphPoint& aPoint)
{
    const auto id = aPoint.next.stream.body.actor;
    const auto* old = Find(m_streams, id);
    const auto* position = old ? &old->position : nullptr;
    if (!AcceptPoint(position, aPoint) || !NeedsPoint(position, aPoint))
        return;
    m_streams[id] = {{aPoint.next, aPoint.tick}, aPoint};
}

void Animation::OnRun(const GraphRun& aRun)
{
    const auto id = aRun.first.stream.body.actor;
    auto* current = Find(m_streams, id);
    const auto decision = DecideRun(current ? &current->position : nullptr, aRun);
    if (decision.step == Feed::Reject)
        return;
    auto& stream = m_streams[id];
    auto lastTick = stream.position.tick;
    stream.position = decision.after;
    if (decision.step == Feed::Interrupt || stream.inputs.size() + aRun.inputs.size() > 4096)
        return Interrupt(stream);
    for (const auto& input : aRun.inputs)
    {
        // An event waits for its update, even across two batches. Generate belongs to the previous update.
        TimedInput queued{input};
        if (input.kind == GraphOperation::Update)
        {
            lastTick = input.tick;
            for (auto it = stream.inputs.rbegin(); it != stream.inputs.rend() && !it->due; ++it)
                it->due = lastTick;
        }
        if (input.kind == GraphOperation::Update || input.kind == GraphOperation::Generate)
            queued.due = lastTick;
        stream.inputs.push_back(std::move(queued));
    }
}

void Animation::Interrupt(Stream& aStream)
{
    aStream.position.interrupted = true;
    aStream.loads.clear();
    aStream.inputs.clear();
    aStream.point.reset();
    aStream.installed.reset();
    m_session.Send(MessageFrom<RequestGraphRefresh>(aStream.position.next.stream));
}

std::vector<GraphTime> Animation::Played() const
{
    std::vector<GraphTime> times;
    for (const auto& [id, stream] : m_streams)
        if (stream.installed && !stream.position.interrupted)
            times.push_back({*stream.installed, stream.played});
    return times;
}

void Animation::Play(GameLoop, const PlaybackActor& aActor, uint64_t aTick)
{
    const auto& key = aActor.Key();
    auto* stream = Find(m_streams, key.body.actor);
    if (!stream || !m_pPort || stream->position.next.stream.body != key.body || stream->position.interrupted)
        return;
    for (;;)
    {
        const auto graph = m_pPort->ObserveGraph(key.world, key.body);
        const auto* point = stream->point ? &*stream->point : nullptr;
        const auto* front = stream->inputs.empty() ? nullptr : &stream->inputs.front();
        const auto step = DecideReplay(key, graph, stream->installed, point, front, aTick);
        if (step == ReplayStep::Wait)
            return;
        if (step == ReplayStep::Refresh)
            return Interrupt(*stream);
        if (stream->loads.empty())
        {
            if (point)
                for (const auto& clip : point->clips)
                    stream->loads.push_back(m_clips.Request(key, clip));
            if (!point && front && front->input.kind == GraphOperation::Load)
                stream->loads.push_back(m_clips.Request(key, front->input.clip));
        }
        for (const auto& ticket : stream->loads)
        {
            if (ticket->result == ClipResult::Pending)
                return;
            if (ticket->result != ClipResult::Bound)
                return Interrupt(*stream);
        }
        stream->loads.clear();
        if (point)
        {
            if (!m_pPort->RestoreGraph(aActor, *point))
                return Interrupt(*stream);
            stream->installed = key;
            stream->played = point->tick;
            stream->point.reset();
        }
        else if (front)
        {
            if (!Perform(aActor, front->input))
                return Interrupt(*stream);
            if (front->input.kind == GraphOperation::Update)
                stream->played = front->input.tick;
            stream->inputs.pop_front();
        }
    }
}

bool Animation::Perform(const PlaybackActor& aActor, const GraphInput& aInput)
{
    switch (aInput.kind)
    {
    case GraphOperation::Load:
        return true;
    case GraphOperation::Event:
        return m_pPort->SendEvent(aActor, aInput.event, aInput.variables);
    case GraphOperation::Update:
        return m_pPort->StepGraph(aActor, aInput.step, aInput.variables);
    case GraphOperation::Generate:
        return m_pPort->Generate(aActor);
    }
    return false;
}

void Animation::BetweenFrames(GameLoop)
{
    if (m_pPort)
        m_clips.BetweenFrames(*m_pPort);
}

void Animation::Shutdown(GameLoop)
{
    m_streams.clear();
    if (m_pPort)
        m_clips.Shutdown(*m_pPort);
}
} // namespace Coop
