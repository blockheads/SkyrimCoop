#include <AI/AIProcess.h>
#include <Animation/GraphModel.h>
#include <Functions/Actor.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Misc/BSFixedString.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Animation/ActorAnimation.h>
#if COOP_TEST_HARNESS
#include <adapters/Animation/GraphObserver.h>
#endif
#include <adapters/World/Loaded.h>
#include <algorithm>
#include <iterator>

namespace Coop::Native
{
namespace
{
constexpr auto byAddress = [](const auto& aChannel) { return aChannel->binding.graph->address; };
constexpr auto bySubject = [](const auto& aChannel) { return aChannel->binding.key.body.actor; };
} // namespace

std::shared_ptr<ActorAnimation::Channel> ActorAnimation::Find(const BShkbAnimationGraph* apGraph) const
{
    if (!apGraph || !apGraph->holder || apGraph->holder->formType != Actor::Type)
        return {};
    const auto* view = m_channels.Published();
    if (!view)
        return {};
    const auto& rows = view->byGraph;
    const auto it = std::ranges::lower_bound(rows, apGraph, std::less<const void*>{}, byAddress);
    if (it == rows.end())
        return {};
    const auto& [key, holder, graph] = (*it)->binding;
    if (graph->address != apGraph || holder != apGraph->holder || key.form != apGraph->holder->formID ||
        graph->retired.load())
        return {};
    return *it;
}

std::shared_ptr<ActorAnimation::Channel> ActorAnimation::Find(WorldId aWorld, ActorLife aBody) const
{
    const auto* view = m_channels.Published();
    if (!view)
        return {};
    const auto& rows = view->byActor;
    const auto it = std::ranges::lower_bound(rows, aBody.actor, {}, bySubject);
    if (it == rows.end())
        return {};
    const auto& binding = (*it)->binding;
    if (binding.key.world != aWorld || binding.key.body != aBody || binding.graph->retired.load())
        return {};
    return *it;
}

std::shared_ptr<ActorAnimation::Channel> ActorAnimation::MakeChannel(const CopyGraph& aBinding, const void* apModel,
                                                                    bool aRecord)
{
    auto channel = std::make_shared<Channel>(aBinding);
    channel->model = apModel;
    if (aRecord)
        channel->recorder = std::make_unique<GraphRecorder>(aBinding.key);
#if COOP_TEST_HARNESS
    if (const auto* observe = g_graphObserver.load())
        observe->created(channel, aBinding.key, channel->recorder.get(), channel->poses);
#endif
    return channel;
}

std::shared_ptr<ActorAnimation::Channel> ActorAnimation::Record(WorldId aWorld, const ActorSource& aSource,
                                                                uint64_t aNow, const RegisteredActor* apCopy)
{
    const auto body = aSource.body;
    if (body.actor == SubjectId{} || body.life == LifeId{})
        return {};
    const Reference ref(aSource);
    auto* actor = ref.Get();
    if (!actor || (aSource.handle && (!actor->currentProcess || actor->currentProcess->processLevel != 0)))
        return {};
    const auto* model = Engine::GraphModel(*actor);
    const void* manager{};
    const auto* graph = model ? actor->GraphKey(0, &manager) : nullptr;
    if (!graph)
        return {};
    if (apCopy && (!apCopy->graph || apCopy->graph->retired.load() || apCopy->graph->manager != manager ||
                   apCopy->graph->address != graph || apCopy->identity != actor || apCopy->model != model))
        return {};
    auto owner = Find(aWorld, body);
    const bool record = aSource.playback == PlayerId{};
    if (!owner || owner->binding.graph->address != graph || owner->model != model ||
        owner->binding.graph->manager != manager || owner->binding.holder != actor ||
        (apCopy && owner->binding.key != apCopy->key))
    {
        const auto generation = ++m_generation;
        const auto key =
            apCopy ? apCopy->key : ActorKey{aWorld, body, actor->formID, generation, generation, generation};
        auto lifetime = apCopy ? apCopy->graph : std::make_shared<GraphLifetime>(manager, graph);
        owner = MakeChannel({key, actor, std::move(lifetime)}, model, record);
    }
    else if (owner->reset || static_cast<bool>(owner->recorder) != record)
    {
        // Keep the native saddle registration across writer changes. Workers retain their own channel.
        owner = MakeChannel(owner->binding, model, record);
    }
    if (record)
        owner->tick.store(aNow);
    return owner;
}

std::vector<GraphRecording> ActorAnimation::Collect(WorldId aWorld, std::span<const ActorSource> aSources,
                                                    uint64_t aNow)
{
    auto view = std::make_shared<View>();
    std::vector<GraphRecording> result;
    auto copies = m_copies.Registrations(aWorld);
    view->byGraph.reserve(copies.size() + aSources.size());
    if (InWorld())
        for (const auto& source : aSources)
        {
            // The driver's game can record a horse that is still registered as a copy.
            const auto it = std::ranges::lower_bound(copies, source.body.actor, {},
                                                     [](const RegisteredActor& aRow) { return aRow.key.body.actor; });
            auto* copy = it != copies.end() && it->key.body == source.body ? &*it : nullptr;
            if (auto owner = Record(aWorld, source, aNow, copy))
            {
                if (copy)
                    copy->graph.reset();
                if (owner->recorder)
                {
                    auto batch = owner->recorder->Drain();
#if COOP_TEST_HARNESS
                    if (const auto* observe = g_graphObserver.load())
                        observe->published(*owner->recorder, batch);
#endif
                    result.insert(result.end(), std::make_move_iterator(batch.begin()),
                                  std::make_move_iterator(batch.end()));
                }
                view->byGraph.push_back(std::move(owner));
            }
        }
    for (const auto& binding : copies)
    {
        if (!binding.graph || binding.graph->retired.load())
            continue;
        const auto& key = binding.key;
        auto channel = Find(key.world, key.body);
        if (!channel || channel->recorder || channel->reset || channel->binding.key != key)
            channel = MakeChannel({key, binding.identity, binding.graph}, binding.model, false);
        view->byGraph.push_back(std::move(channel));
    }
    view->byActor = view->byGraph;
    std::ranges::sort(view->byGraph, std::less<const void*>{}, byAddress);
    std::ranges::sort(view->byActor, {}, bySubject);
    m_channels.Publish(std::move(view));
    return result;
}

std::optional<NativeGraph> ActorAnimation::ObserveGraph(WorldId aWorld, ActorLife aBody) const
{
    if (const auto channel = Find(aWorld, aBody))
        return NativeGraph{channel->binding.key, channel->project.load()};
    return {};
}

std::optional<RegisteredActor> ActorAnimation::Registration(WorldId aWorld, ActorLife aBody, uint32_t aHandle) const
{
    if (const auto channel = Find(aWorld, aBody))
        return RegisteredActor{channel->binding.key, aHandle, channel->binding.holder, channel->model,
                               channel->binding.graph};
    return {};
}

void ActorAnimation::RequestPoint(const ActorKey& aActor)
{
    const auto channel = Find(aActor.world, aActor.body);
    if (channel && channel->binding.key == aActor && channel->recorder)
        channel->recorder->RequestPoint();
}

void ActorAnimation::NoteWaitingIdle(ActorLife aBody, uint64_t aWaiting, uint64_t aAnswer, IdleRefresh aStep)
{
    static constexpr const char* s_steps[] = {"asks its owner again", "takes the owner's newer point",
                                              "keeps its order and refuses the answer",
                                              "is replaced by the ordinary rule"};
    spdlog::debug("Graph stream: {:X}'s idle waiting on files since tick {} {} (tick {})",
                  static_cast<uint64_t>(aBody.actor), aWaiting, s_steps[static_cast<size_t>(aStep)], aAnswer);
}

void ActorAnimation::ResumeNative(WorldId aWorld, ActorLife aBody)
{
    // A worker may still own the previous channel. Never let that worker reactivate the new one.
    if (const auto channel = Find(aWorld, aBody); channel && !channel->recorder)
        channel->reset = true;
}

void ActorAnimation::FollowBodyEvent(const PlaybackActor& aActor, GraphEvent aEvent)
{
    const auto& key = aActor.Key();
    const auto graph = Registration(key.world, key.body, 0);
    const auto ref = m_copies.Resolve(key);
    auto* actor = ref.Get();
    if (!actor || !graph || graph->key != key || !graph->Matches(actor) || !actor->currentProcess ||
        actor->IsDead() || actor->IsInKillMove() ||
        !NeedsBodyChange(aEvent, actor->actorState.GetKnockState()))
        return;
    if (aEvent == GraphEvent::Ragdoll)
        m_copies.KnockDown(*actor, key.body);
    else
    {
        // Its graph already got the input. BeginGetUp must not send another action.
        ENGINE_FUNCTION(beginGetUp, 40150);
        beginGetUp(actor, false);
    }
}

void ActorAnimation::PresentAt(const PlaybackActor& aActor, uint64_t aTick)
{
    const auto& key = aActor.Key();
    if (const auto channel = Find(key.world, key.body);
        channel && channel->binding.key == key && !channel->recorder)
        channel->tick.store(aTick, std::memory_order_relaxed);
}

void ActorAnimation::Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob)
{
    const auto& key = aActor.Key();
    const auto channel = Find(key.world, key.body);
    if (channel && channel->binding.key == key && !channel->recorder)
        channel->replay.store(std::move(aJob));
}

void ActorAnimation::Load(Actor* apActor, const void* apManager, uint32_t aSlot, const BSFixedString* apEvent)
{
    if (!apEvent || !apEvent->data || !*apEvent->data || (aSlot != 3 && aSlot != 4 && aSlot != 47))
        return;
    if (apActor)
    {
        if (m_copies.Mode(apActor) != ActorMode::Local)
            return;
        apManager = apActor->GraphManagerKey();
    }
    if (!apManager)
        return;
    const ClipSet clip{static_cast<uint8_t>(aSlot), apEvent->data};
    m_clips.Record(apManager, clip);
    if (const auto view = m_channels.Read())
        for (const auto& channel : view->byGraph)
            if (channel->recorder && channel->binding.graph->manager == apManager &&
                !channel->binding.graph->retired.load() && !m_engine.paired(channel->binding.key))
                channel->recorder->Load(clip);
}

void ActorAnimation::Forget(const void* apManager)
{
    if (const auto view = m_channels.Read())
        for (const auto& channel : view->byGraph)
            if (channel->binding.graph->manager == apManager)
                channel->binding.graph->retired.store(true);
    m_clips.Forget(apManager);
}
} // namespace Coop::Native
