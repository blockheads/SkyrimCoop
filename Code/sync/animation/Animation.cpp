#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <animation/Animation.h>
#include <animation/rules/Replay.h>
#include <animation/rules/Stream.h>
#include <animation/rules/Variables.h>
#include <copy/CopyTypes.h>
#include <core/Lookup.h>
#include <utility>

namespace Coop
{
bool Animation::SendPoint(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, const GraphPoint& aPoint)
{
    if (!OffersPoint(m_session.World(), aKey, aGraph, Find(m_refresh, aKey.body.actor), aPoint))
        return false;
    m_recordings[aKey.body.actor] = {aKey, aPoint.next.stream};
    m_session.Send(MessageFrom<RequestGraphPoint>(aPoint));
    return true;
}

void Animation::Writer(GameLoop, ActorLife aBody, PlayerId aWriter, PlayerId aHost)
{
    const auto id = aBody.actor;
    switch (DecideGraphWriter(Find(m_writers, id), aWriter, aHost))
    {
    case WriterStep::Keep:
        return;
    case WriterStep::Assign:
        m_writers[id] = aWriter;
        break;
    case WriterStep::Return:
        m_writers.erase(id);
        break;
    }
    m_recordings.erase(id);
    m_streams.erase(id);
    m_refresh.erase(id);
    if (m_pPort)
        m_pPort->ResumeNative(m_session.World(), aBody);
}

void Animation::Capture(GameLoop aLoop, std::span<const ActorSource> aSources, uint64_t aNow)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return;
    const auto world = m_session.World();
    const auto batch = m_pPort->Collect(world, aSources, aNow);
    for (const auto& source : aSources)
        if (source.playback != PlayerId{})
            if (const auto graph = m_pPort->ObserveGraph(world, source.body))
                Play(aLoop, PlaybackActor(graph->key), source.playback);
    // A copy can stay loaded and keep moving after its owner loses the high process.
    // Only an observed registration change ends a recording. A quiet frame is valid.
    std::erase_if(m_recordings, [&](const auto& aRow) {
        const auto& [key, stream] = aRow.second;
        if (CanBind(key, m_pPort->ObserveGraph(world, key.body)))
            return false;
        m_session.Send(MessageFrom<RequestGraphEnd>(stream));
        m_refresh.erase(key.body.actor);
        return true;
    });
    for (const auto& recording : batch)
    {
        const auto& key = recording.key;
        const auto graph = m_pPort->ObserveGraph(world, key.body);
        if (const auto* point = std::get_if<GraphPoint>(&recording.data))
        {
            if (SendPoint(key, graph, *point))
                m_refresh.erase(key.body.actor);
        }
        else if (const auto& run = std::get<GraphRun>(recording.data); CanCapture(world, key, graph, run.first.stream))
            m_session.Send(MessageFrom<RequestGraphRun>(run));
    }
    // Keep a request during a rebuild. A worker can only answer it at the next safe pre-step.
    for (const auto& [id, required] : m_refresh)
    {
        const auto body = required.next.stream.body;
        if (const auto graph = m_pPort->ObserveGraph(world, body);
            graph && graph->key.body == body && CanBind(graph->key, graph))
            m_pPort->RequestPoint(graph->key);
    }
}

void Animation::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aActors)
{
    if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_writers.erase(retired->actor);
        m_recordings.erase(retired->actor);
        m_streams.erase(retired->actor);
        m_refresh.erase(retired->actor);
    }
    if (const auto* end = MessageAs<NotifyGraphEnd>(aNotice))
    {
        auto* current = Find(m_streams, end->body.actor);
        if (!current || !CanEndGraph(current->position, *end))
            return;
        // Dropping the last tickets and job cancels pending work. Remember the generation
        // so an old input or sync point cannot take the graph back.
        *current = {{GraphCursor{*end}, 0, GraphPhase::Ended}};
        if (m_pPort)
            m_pPort->ResumeNative(m_session.World(), end->body);
        return;
    }
    if (const auto* refresh = MessageAs<NotifyGraphRefresh>(aNotice))
        m_refresh[refresh->next.stream.body.actor] = *refresh;
    if (const auto* gap = MessageAs<NotifyGraphGap>(aNotice))
    {
        auto& stream = m_streams[gap->body.actor];
        stream = {};
        stream.position.next.stream = *gap;
        stream.position.state = GraphPhase::Interrupted;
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
    if (stream && actor && AdvancesClock(&stream->position, &actor->record.actor.body, body))
        m_clock.Graph(body.actor, GraphWriter(Find(m_writers, body.actor), actor->record.owner),
                      {stream->position.tick});
}

void Animation::OnPoint(const GraphPoint& aPoint)
{
    const auto id = aPoint.next.stream.body.actor;
    const auto* old = Find(m_streams, id);
    const auto* position = old ? &old->position : nullptr;
    if (!AcceptPoint(position, aPoint) || !NeedsPoint(position, aPoint))
        return;
    const auto retry = KeptRetry(position, old ? old->retryAfter : 0, aPoint);
    auto& stream = m_streams[id];
    stream = {{aPoint.next, aPoint.tick}, aPoint};
    stream.retryAfter = retry;
}

void Animation::OnRun(const GraphRun& aRun)
{
    const auto id = aRun.first.stream.body.actor;
    auto* current = Find(m_streams, id);
    const auto decision = DecideRun(current ? &current->position : nullptr, aRun);
    if (decision.step == Feed::Reject)
        return;
    auto& stream = m_streams[id];
    const auto previous = stream.position.tick;
    stream.position = decision.after;
    if (LimitBacklog(decision.step, stream.inputs.size(), aRun.inputs.size()) == Feed::Interrupt)
        return Interrupt(stream);
    auto run = ScheduleRun(aRun, previous, stream.inputs);
    for (const auto index : run.waiting)
        stream.inputs[index].due = run.release;
    stream.inputs.insert(stream.inputs.end(), std::make_move_iterator(run.inputs.begin()),
                         std::make_move_iterator(run.inputs.end()));
}

void Animation::Interrupt(Stream& aStream)
{
    aStream.position.state = GraphPhase::Interrupted;
    aStream.job.reset();
    aStream.loads.clear();
    aStream.inputs.clear();
    aStream.point.reset();
    aStream.installed.reset();
}

std::vector<GraphTime> Animation::Played() const
{
    std::vector<GraphTime> times;
    for (const auto& [id, stream] : m_streams)
        if (stream.installed && stream.position.state == GraphPhase::Playing)
            times.push_back({*stream.installed, stream.played});
    return times;
}

void Animation::Play(GameLoop, const PlaybackActor& aActor, PlayerId aOwner)
{
    const auto& key = aActor.Key();
    auto* stream = Find(m_streams, key.body.actor);
    if (!stream || !m_pPort)
        return;
    const auto plan = DecidePlay(stream->position, key.body, std::ranges::find(m_paired, key.body) != m_paired.end(),
                                 m_clock.Tick(), stream->retryAfter);
    stream->retryAfter = plan.retryAfter;
    if (plan.step == PlayStep::AskAgain)
        m_session.Send(MessageFrom<RequestGraphRefresh>(stream->position.next.stream));
    if (plan.step != PlayStep::Play)
        return;
    const auto frame = m_clock.Frame(key.body.actor, GraphWriter(Find(m_writers, key.body.actor), aOwner));
    // The pose timeline is stamped in the writer's clock. Reverse the same origin used by Due.
    const ClockOrigin inverse{{frame.origin.writer.value}, {frame.origin.local.value}};
    m_pPort->PresentAt(aActor, inverse.Local({frame.through.value}).value);
    for (;;)
    {
        if (const auto& job = stream->job)
        {
            const auto result = DecideJob(job->actor, key, job->Result());
            if (result == JobStep::Interrupt)
                return Interrupt(*stream);
            if (result == JobStep::Wait)
                return;
            if (const auto event = job->BodyEvent(); event != GraphEvent::Missing)
                m_bodyEvents.emplace_back(key, event);
            stream->installed = key;
            stream->played = job->tick;
            stream->retryAfter = 0;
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
    std::vector<ClipResult> results;
    results.reserve(aStream.loads.size());
    for (const auto& ticket : aStream.loads)
        results.push_back(ticket->result);
    switch (DecideClips(results))
    {
    case ClipStep::Wait:
        return false;
    case ClipStep::Interrupt:
        Interrupt(aStream);
        return false;
    case ClipStep::Ready:
        aStream.loads.clear();
        return true;
    }
    return false;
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
        const auto stamp = StampInput(input, tick);
        tick = stamp.update;
        input.tick = stamp.input;
        auto decoded = DecodeInput(input, std::move(aStream.words));
        if (decoded.step == WordUpdate::Interrupt)
            return Interrupt(aStream);
        aStream.words = std::move(decoded.words);
        if (decoded.step == WordUpdate::Expand)
            input.variables.words = aStream.words;
        inputs.push_back(std::move(input));
        aStream.inputs.pop_front();
    }
    aStream.job = std::make_shared<GraphJob>(aActor, std::exchange(aStream.point, {}), std::move(inputs), tick);
    m_pPort->Submit(aActor, aStream.job);
}

void Animation::BetweenFrames(GameLoop, std::span<const ActorLife> aPaired)
{
    if (!m_pPort)
        return;
    const auto interrupt = [this](ActorLife aBody) {
        auto* stream = Find(m_streams, aBody.actor);
        if (stream && BreaksReplay(stream->position, aBody))
        {
            Interrupt(*stream);
            stream->retryAfter = 0;
        }
    };
    const auto change = ComparePairs(m_paired, aPaired);
    for (const auto body : change.entered)
    {
        interrupt(body);
        m_pPort->ResumeNative(m_session.World(), body);
    }
    for (const auto body : change.left)
    {
        interrupt(body);
        if (const auto* owner = Find(m_recordings, body.actor); owner && owner->key.body == body)
            m_pPort->RequestPoint(owner->key);
    }
    m_paired.assign(aPaired.begin(), aPaired.end());
    // 39895 can itself send a graph event. Never enter it under the worker's graph lock.
    for (const auto& [key, event] : m_bodyEvents)
        if (const auto* stream = Find(m_streams, key.body.actor);
            stream && stream->installed == key && m_session.AcceptingInput() &&
            CanBind(key, m_pPort->ObserveGraph(key.world, key.body)))
            m_pPort->FollowBodyEvent(PlaybackActor(key), event);
    m_bodyEvents.clear();
    m_clips.BetweenFrames(*m_pPort);
}

void Animation::Shutdown(GameLoop)
{
    m_streams.clear();
    if (m_pPort)
        m_clips.Shutdown(*m_pPort);
}
} // namespace Coop
