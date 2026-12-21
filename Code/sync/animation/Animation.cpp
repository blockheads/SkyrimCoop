#include <Messages/CopyMessages.h>
#include <Messages/PlaybackMessages.h>
#include <algorithm>
#include <animation/Animation.h>
#include <animation/rules/Replay.h>
#include <animation/rules/Variables.h>
#include <copy/CopyTypes.h>
#include <core/Lookup.h>
#include <utility>

namespace Coop
{
bool Animation::SendPoint(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, const GraphPoint& aPoint)
{
    if (!CanCapture(m_session.World(), aKey, aGraph, aPoint.next.stream) || !aGraph ||
        aGraph->project != aPoint.project || !AcceptPoint(Find(m_refresh, aKey.body.actor), aPoint))
        return false;
    m_recordings[aKey.body.actor] = {aKey, aPoint.next.stream};
    m_session.Send(MessageFrom<RequestGraphPoint>(aPoint));
    return true;
}

void Animation::Writer(GameLoop, ActorLife aBody, PlayerId aWriter, PlayerId aHost)
{
    const auto id = aBody.actor;
    const auto* old = Find(m_writers, id);
    if ((old ? *old : aHost) == aWriter)
        return;
    if (aWriter == aHost)
        m_writers.erase(id);
    else
        m_writers[id] = aWriter;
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
                Play(aLoop, PlaybackActor(graph->key), source.playback, false);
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

void Animation::OnNotice(GameLoop, const NotifyMessage& aNotice, const CopyView& aActors, bool aHidden)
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
        OnPoint(*point, aHidden);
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
    if (actor && actor->record.actor.body == body && stream && stream->position.state == GraphPhase::Playing)
    {
        const auto* writer = Find(m_writers, body.actor);
        m_clock.Graph(body.actor, writer ? *writer : actor->record.owner, {stream->position.tick});
    }
}

void Animation::OnPoint(const GraphPoint& aPoint, bool aHidden)
{
    const auto id = aPoint.next.stream.body.actor;
    const auto* old = Find(m_streams, id);
    const auto* position = old ? &old->position : nullptr;
    // A refresh at the received cursor can still be ahead of the job on the worker.
    const bool ahead = aHidden && old && old->retryAfter && aPoint.tick > old->played &&
                       (!old->point || aPoint.tick > old->point->tick) &&
                       (!old->job || aPoint.tick > old->job->tick);
    const bool paired = std::ranges::find(m_paired, aPoint.next.stream.body) != m_paired.end();
    const auto* waiting = !aHidden && old ? WaitingPoint(*old) : nullptr;
    const bool asked = waiting && old->idleAsked && waiting->tick == old->idleAsked;
    const bool idle = asked && ReplacesWaitingIdle(*waiting, old->inputs, old->position.tick, aPoint, paired);
    // A new generation or a cursor ahead of what arrived still replaces the stream (NeedsPoint).
    const bool accepted = AcceptPoint(position, aPoint) && (ahead || idle || NeedsPoint(position, aPoint));
    if (asked && m_pPort)
        m_pPort->NoteWaitingIdle(aPoint.next.stream.body, old->idleAsked, aPoint.tick,
                                 idle && accepted ? IdleRefresh::Taken
                                 : accepted       ? IdleRefresh::Recovered
                                                  : IdleRefresh::Refused);
    if (!accepted)
        return;
    const auto retry = old && old->position.next.stream == aPoint.next.stream ? old->retryAfter : 0;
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
            times.push_back({*stream.installed, stream.played, stream.due, stream.level});
    return times;
}

void Animation::Play(GameLoop, const PlaybackActor& aActor, PlayerId aOwner, bool aHidden)
{
    const auto& key = aActor.Key();
    auto* stream = Find(m_streams, key.body.actor);
    if (!stream || !m_pPort || stream->position.next.stream.body != key.body)
        return;
    if (stream->position.state == GraphPhase::Ended || std::ranges::find(m_paired, key.body) != m_paired.end())
        return;
    const bool interrupted = stream->position.state == GraphPhase::Interrupted;
    const bool behind = aHidden && NeedsArrivalPoint(stream->inputs, stream->position.tick);
    const auto* waiting = aHidden ? nullptr : WaitingPoint(*stream);
    const bool quiet = waiting && QuietBacklog(*waiting, stream->inputs, stream->position.tick, false);
    if (interrupted || behind || quiet)
    {
        if (const auto retry = RetryPoint(m_clock.Tick(), stream->retryAfter))
        {
            m_session.Send(MessageFrom<RequestGraphRefresh>(stream->position.next.stream));
            stream->retryAfter = *retry;
            if (quiet)
            {
                stream->idleAsked = waiting->tick;
                m_pPort->NoteWaitingIdle(key.body, stream->idleAsked, stream->position.tick, IdleRefresh::Asked);
            }
        }
        // Keep replaying until the owner answers. A quiet graph might never step again.
        if (interrupted)
            return;
    }
    const auto* writer = Find(m_writers, key.body.actor);
    const auto frame = m_clock.Frame(key.body.actor, writer ? *writer : aOwner);
    // The pose timeline is stamped in the writer's clock. Reverse the same origin used by Due.
    const ClockOrigin inverse{{frame.origin.writer.value}, {frame.origin.local.value}};
    m_pPort->PresentAt(aActor, inverse.Local({frame.through.value}).value);
    for (;;)
    {
        if (const auto& job = stream->job)
        {
            if (job->actor != key || job->Result() == GraphResult::Failed)
                return Interrupt(*stream);
            if (job->Result() != GraphResult::Applied)
                return;
            if (const auto event = job->BodyEvent(); event != GraphEvent::Missing)
                m_bodyEvents.emplace_back(key, event);
            stream->installed = key;
            stream->played = job->tick;
            if (!aHidden)
                stream->retryAfter = 0;
            stream->job.reset();
        }
        stream->due = DueThrough(stream->inputs, frame, stream->played);
        stream->level = LevelWithPlayback(stream->inputs, frame);
        const auto graph = m_pPort->ObserveGraph(key.world, key.body);
        const auto* point = stream->point ? &*stream->point : nullptr;
        const auto* front = stream->inputs.empty() ? nullptr : &stream->inputs.front();
        const auto step = DecideReplay(key, graph, stream->installed, point, front, frame);
        // A visible copy still plays the action whose files a new point's would replace.
        if (step == ReplayStep::Wait || (step == ReplayStep::Prepare && !aHidden))
            return;
        if (step == ReplayStep::Refresh)
            return Interrupt(*stream);
        // The engine reads one file set per update (63980), so an unused one delays every other copy.
        if (point && AwaitsFreshPoint(behind, !stream->loads.empty(), *point))
            return;
        if (!Ready(*stream, key) || step == ReplayStep::Prepare)
            return;
        stream->loads.clear();
        if (!point && front && front->input.kind == GraphOperation::Load)
            stream->inputs.pop_front();
        else
            Submit(*stream, aActor, frame);
    }
}

const GraphPoint* Animation::WaitingPoint(const Stream& aStream)
{
    const bool loading =
        std::ranges::any_of(aStream.loads, [](const auto& aTicket) { return aTicket->result == ClipResult::Pending; });
    return loading && aStream.point ? &*aStream.point : nullptr;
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
        if (input.kind == GraphOperation::Generate)
            input.tick = tick;
        if (input.kind == GraphOperation::Update || input.kind == GraphOperation::Event)
        {
            if (input.incremental)
            {
                auto expanded = ApplyChanges(std::move(aStream.words), input.changes);
                if (!expanded)
                    return Interrupt(aStream);
                aStream.words = std::move(*expanded);
                input.variables.words = aStream.words;
            }
            else
                aStream.words = input.variables.words;
        }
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
    // Drop jobs on entry and any inputs received during the scene on exit. The two
    // peers can leave on different frames, so resume from a fresh owner point.
    const auto interrupt = [this](ActorLife aBody) {
        auto* stream = Find(m_streams, aBody.actor);
        if (stream && stream->position.next.stream.body == aBody && stream->position.state != GraphPhase::Ended)
        {
            Interrupt(*stream);
            stream->retryAfter = 0;
        }
    };
    for (const auto body : aPaired)
        if (std::ranges::find(m_paired, body) == m_paired.end())
        {
            interrupt(body);
            m_pPort->ResumeNative(m_session.World(), body);
        }
    for (const auto body : m_paired)
        if (std::ranges::find(aPaired, body) == aPaired.end())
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
