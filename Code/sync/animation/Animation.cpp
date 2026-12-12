#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <animation/Animation.h>
#include <animation/rules/Replay.h>
#include <copy/CopyTypes.h>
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

bool Animation::SendPoint(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, const GraphPoint& aPoint)
{
    if (!CanCapture(m_session.World(), aKey, aGraph, aPoint.next.stream) || !aGraph ||
        aGraph->project != aPoint.project || !AcceptPoint(Find(m_refresh, aKey.body.actor), aPoint))
        return false;
    m_session.Send(MessageFrom<RequestGraphPoint>(aPoint));
    return true;
}

void Animation::Capture(GameLoop, ActorLife aLocal, uint64_t aNow)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return;
    const auto world = m_session.World();
    for (auto& recording : m_pPort->Collect(world, aLocal, aNow))
        m_recordings.Post(std::move(recording));
    for (const auto& recording : m_recordings.Drain())
    {
        const auto& key = recording.key;
        const auto graph = m_pPort->ObserveGraph(world, key.body);
        if (const auto* point = std::get_if<GraphPoint>(&recording.data))
        {
            if (SendPoint(key, graph, *point))
                m_refresh.erase(key.body.actor);
        }
        else if (const auto* run = std::get_if<GraphRun>(&recording.data))
        {
            if (CanCapture(world, key, graph, run->first.stream))
                m_session.Send(MessageFrom<RequestGraphRun>(*run));
        }
        else if (CanBind(key, graph))
            m_refresh.try_emplace(key.body.actor, StreamPosition{{{key.body}}});
    }
    // A model can be rebuilding when the owner receives a refresh. Retire cancels this work.
    std::erase_if(m_refresh, [&](const auto& aRow) {
        const auto& stream = aRow.second.next.stream;
        const auto graph = m_pPort->ObserveGraph(world, stream.body);
        if (!graph || graph->key.body != stream.body || !CanBind(graph->key, graph))
            return false;
        const auto point = m_pPort->Capture(graph->key);
        return point && SendPoint(graph->key, graph, *point);
    });
}

void Animation::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aActors)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_streams.erase(retired->actor);
        m_refresh.erase(retired->actor);
    }
    if (const auto* refresh = MessageAs<NotifyGraphRefresh>(aNotice))
        m_refresh[refresh->next.stream.body.actor] = *refresh;
    if (const auto* gap = MessageAs<NotifyGraphGap>(aNotice))
    {
        auto& stream = m_streams[gap->body.actor];
        stream = {};
        stream.position.next.stream = *gap;
        stream.position.interrupted = true;
    }
    ActorLife body;
    if (const auto* point = MessageAs<NotifyGraphPoint>(aNotice))
    {
        OnPoint(*point);
        body = point->next.stream.body;
    }
    else if (const auto* run = MessageAs<NotifyGraphRun>(aNotice))
    {
        OnRun(*run);
        body = run->first.stream.body;
    }
    else
        return;
    const auto* stream = Find(m_streams, body.actor);
    const auto* actor = Find(aActors.actors, body.actor);
    if (actor && actor->record.actor.body == body && stream && !stream->position.interrupted)
        m_clock.Graph(body.actor, actor->record.owner, {stream->position.tick});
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
            for (auto it = stream.inputs.rbegin();
                 it != stream.inputs.rend() && it->input.kind != GraphOperation::Update; ++it)
                if (!it->due)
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
    aStream.job.reset();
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

void Animation::Play(GameLoop, const PlaybackActor& aActor, PlayerId aOwner)
{
    const auto& key = aActor.Key();
    auto* stream = Find(m_streams, key.body.actor);
    if (!stream || !m_pPort || stream->position.next.stream.body != key.body || stream->position.interrupted)
        return;
    const auto frame = m_clock.Frame(key.body.actor, aOwner);
    for (;;)
    {
        if (const auto& job = stream->job)
        {
            if (job->actor != key || job->Result() == GraphResult::Failed)
                return Interrupt(*stream);
            if (job->Result() != GraphResult::Applied)
                return;
            stream->installed = key;
            stream->played = job->tick;
            stream->job.reset();
        }
        const auto graph = m_pPort->ObserveGraph(key.world, key.body);
        const auto* point = stream->point ? &*stream->point : nullptr;
        const auto* front = stream->inputs.empty() ? nullptr : &stream->inputs.front();
        const auto step = DecideReplay(key, graph, stream->installed, point, front, frame);
        if (step == ReplayStep::Wait)
            return;
        if (step == ReplayStep::Refresh)
            return Interrupt(*stream);
        if (!Ready(*stream, key))
            return;
        if (!point && front && front->input.kind == GraphOperation::Load)
            stream->inputs.pop_front();
        else
            Submit(*stream, aActor, frame);
    }
}

bool Animation::Ready(Stream& aStream, const ActorKey& aKey)
{
    if (aStream.loads.empty())
    {
        if (aStream.point)
        {
            for (const auto& clip : aStream.point->clips)
                aStream.loads.push_back(m_clips.Request(aKey, clip));
        }
        else if (const auto& input = aStream.inputs.front().input; input.kind == GraphOperation::Load)
            aStream.loads.push_back(m_clips.Request(aKey, input.clip));
    }
    for (const auto& ticket : aStream.loads)
    {
        if (ticket->result == ClipResult::Pending)
            return false;
        if (ticket->result != ClipResult::Bound)
        {
            Interrupt(aStream);
            return false;
        }
    }
    aStream.loads.clear();
    return true;
}

void Animation::Submit(Stream& aStream, const PlaybackActor& aActor, PlaybackFrame aFrame)
{
    uint64_t tick = aStream.point ? aStream.point->tick : aStream.played;
    std::vector<GraphInput> inputs;
    const auto count = DueInputs(aStream.inputs, aFrame);
    inputs.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        auto& input = aStream.inputs.front().input;
        if (input.kind == GraphOperation::Update)
            tick = input.tick;
        inputs.push_back(std::move(input));
        aStream.inputs.pop_front();
    }
    aStream.job = std::make_shared<GraphJob>(aActor, std::exchange(aStream.point, {}), std::move(inputs), tick);
    m_pPort->Submit(aActor, aStream.job);
}

void Animation::BetweenFrames(GameLoop)
{
    if (m_pPort)
    {
        (void)m_pPort->PollClipReaders();
        m_clips.BetweenFrames(*m_pPort);
    }
}

void Animation::Shutdown(GameLoop)
{
    m_streams.clear();
    if (m_pPort)
        m_clips.Shutdown(*m_pPort);
}
} // namespace Coop
