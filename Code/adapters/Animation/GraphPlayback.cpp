#include <AI/AIProcess.h>
#include <Actor.h>
#include <Animation/BSAnimationUpdateData.h>
#include <AnimationObjects.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/BShkbHkxDB.h>
#include <Havok/Ragdoll.h>
#include <Havok/bhkWorldM.h>
#include <Havok/hkEventContext.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Misc/BSFixedString.h>
#include <ScopedSet.h>
#include <adapters/Animation/ActorAnimation.h>
#include <adapters/Animation/GraphInternalState.h>
#if COOP_TEST_HARNESS
#include <adapters/Animation/GraphObserver.h>
#endif
#include <adapters/Animation/GraphPicks.h>
#include <animation/ReplayTypes.h>
#include <limits>
#include <optional>
#include <utility>

namespace Coop::Native
{
namespace
{
struct OwnerStep
{
    const ActorAnimation& source;
    GraphRecorder& recorder;
    BShkbAnimationGraph& graph;
    const void* manager{};
    uint64_t tick{};
    bool recorded{};
};
thread_local OwnerStep* s_owner{};
thread_local BShkbAnimationGraph* s_replaying{};

// A name's value in one of the project's tables (hkxDB +0x7C variables, +0xAC events), as 63591 looks an event up:
// the hash of the pooled string (68221), then the bucket's chain.
const hkHashTable::Entry* Find(const hkHashTable& acTable, const char* acpName)
{
    if (!acTable.buckets || !acTable.bucketCount || !acpName)
        return nullptr;
    ENGINE_FUNCTION(s_hash, 68221);
    uint32_t hash = 0; // NOLINT(misc-const-correctness): 68221 writes it
    s_hash(hash, acpName);
    const auto* pEntry = &acTable.buckets[hash & (acTable.bucketCount - 1)];
    if (!pEntry->next)
        return nullptr;
    while (pEntry->key.data != acpName)
    {
        pEntry = pEntry->next;
        if (pEntry == acTable.end)
            return nullptr;
    }
    return pEntry;
}

std::optional<uint16_t> EventId(const BShkbAnimationGraph& acGraph, const BSFixedString& acEvent)
{
    if (!acGraph.hkxDB)
        return std::nullopt;
    const auto* pEntry = Find(acGraph.hkxDB->hashTable, acEvent.data);
    return pEntry && pEntry->value >= 0 && pEntry->value <= UINT16_MAX ? std::optional(uint16_t(pEntry->value))
                                                                       : std::nullopt;
}

// The event of that id (both games load the same behaviour files): its pooled name, from the event table.
const BSFixedString* EventName(const BShkbAnimationGraph& acGraph, uint16_t aEventId)
{
    if (!acGraph.hkxDB || !acGraph.hkxDB->hashTable.buckets)
        return nullptr;
    const auto& cTable = acGraph.hkxDB->hashTable;
    for (uint32_t i = 0; i < cTable.bucketCount; ++i)
    {
        const auto* pEntry = &cTable.buckets[i];
        if (!pEntry->next)
            continue;
        for (; pEntry && pEntry != cTable.end; pEntry = pEntry->next)
            if (pEntry->value == aEventId)
                return &pEntry->key;
    }
    return nullptr;
}

// The events raised since the graph's last update, for the log.
std::string EventNames(const BShkbAnimationGraph& acGraph, const hkbEventQueue& acQueue)
{
    std::string names;
    for (int32_t i = 0; acQueue.data && i < acQueue.count && acQueue.capacity > 0; ++i)
    {
        const int32_t id = acQueue.data[(acQueue.head + i) % acQueue.capacity].id;
        const auto* name = id >= 0 && id <= UINT16_MAX ? EventName(acGraph, uint16_t(id)) : nullptr;
        names += std::format("{}{}", i ? ", " : "", name && name->data ? name->data : std::to_string(id));
    }
    return names;
}

// Its behaviour project ("WolfProject"), hashed: never 0.
uint32_t Project(const BShkbAnimationGraph& acGraph)
{
    uint32_t hash = 2166136261u;
    for (const char* p = acGraph.projectName; p && *p; ++p)
        hash = (hash ^ uint8_t(*p)) * 16777619u;
    return hash ? hash : 1;
}

GraphVariables ReadVariables(const BShkbAnimationGraph& aGraph)
{
    GraphVariables result;
    result.sit = aGraph.holder->actorState.GetSitSleepState();
    if (const auto* set = aGraph.behaviorGraph->animationVariables; set && set->data)
        result.words.assign(set->data, set->data + set->size);
    if (const auto* random = aGraph.behaviorGraph->random)
    {
        result.seed = random->seed;
        result.random = random->current;
    }
    return result;
}

std::vector<GraphProp> ReadProps(const Actor& aActor)
{
    std::vector<GraphProp> result;
    for (const auto& prop : AnimationObjects::Of(aActor))
        result.push_back({prop.AnimObject, prop.Drawn});
    return result;
}

// A target exists for one invocation of 63587. Its scratch space belongs to that call.
class SkyrimGraph final : public GraphTarget
{
  public:
    SkyrimGraph(EngineGraphCalls aCalls, BShkbAnimationGraph& aGraph, BSAnimationUpdateData& aData, void* apScratch,
                PoseTimeline& aPoses, CopyExits& aExits)
        : m_calls(aCalls), m_graph(aGraph), m_data(aData), m_pScratch(apScratch), m_poses(aPoses), m_exits(aExits)
    {
    }

    bool RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint) override
    {
        const auto* words = m_graph.behaviorGraph->animationVariables;
        if (!words || !words->data || words->size != aPoint.variables.words.size() ||
            Project(m_graph) != aPoint.project)
        {
            spdlog::warn("Graph of {:X} refused a sync point: {} variables here, {} in it, {} project",
                         m_graph.holder->formID, words && words->data ? words->size : 0, aPoint.variables.words.size(),
                         Project(m_graph) == aPoint.project ? "the same" : "another");
            return false;
        }
        hkEventContext context(&m_graph.character, m_graph.hkWorldM ? m_graph.hkWorldM->GetWorld() : nullptr);
        if (!GraphInternalState::Give(m_graph, context, aPoint.state, aPoint.variables.words))
            return false;
        m_poses.Clear();
        m_graph.behaviorGraph->stateOrTransitionChanged = aPoint.activeNodesChanged;
        SetInputs(aActor, aPoint.variables);
#if COOP_TEST_HARNESS
        if (const auto* observe = g_graphObserver.load())
            observe->restored(m_poses, aPoint.next);
#endif
        return true;
    }

    [[nodiscard]] std::vector<GraphProp> Props(const ActorKey&) const override
    {
        return ReadProps(*m_graph.holder);
    }
    void Unload(const ActorKey&, uint32_t aForm) override
    {
        AnimationObjects::Unload(*m_graph.holder, aForm);
    }
    void Hold(const ActorKey&, GraphProp aProp) override
    {
        AnimationObjects::Hold(*m_graph.holder, {aProp.form, aProp.drawn});
    }

    GraphEvent SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables) override
    {
        const auto* name = EventName(m_graph, aEvent);
        if (!name || !Write(aActor, aVariables))
            return GraphEvent::Missing;
        const auto event = name->Is("Ragdoll")      ? GraphEvent::Ragdoll
                           : name->Is("GetUpBegin") ? GraphEvent::GetUpBegin
                                                    : GraphEvent::Sent;
        // Refusal by the graph is a valid outcome of replaying this input.
        m_calls.event(&m_graph, name);
        return event;
    }

    bool StepGraph(const ActorKey& aActor, const GraphInput& aStep) override
    {
        if (!Write(aActor, aStep.variables))
            return false;
        auto data = m_data;
        const ScopedSet choices(g_picks, GraphPicks{&m_graph.character, nullptr, &aStep.picks});
        data.deltaTime = aStep.step;
        data.force = false;
        data.interpAllowed = false;
        // A far graph's countdown from before its replay would make 63587 skip this update. Unset, as a step leaves it.
        m_graph.interpCountdown[0] = 0.f;
        m_graph.interpCountdown[1] = std::numeric_limits<float>::lowest();
#if COOP_TEST_HARNESS
        if (const auto* observe = g_graphObserver.load())
            observe->begin(m_poses);
#endif
        m_result = m_calls.update(&m_graph, &data, m_pScratch);
        m_updated = true;
#if COOP_TEST_HARNESS
        if (const auto* observe = g_graphObserver.load())
            observe->end();
#endif
        return true;
    }

    bool Generate(const ActorKey&, uint64_t aTick) override
    {
        m_calls.generate(&m_graph, 0); // Inline. The replay already occupies the graph job.
        m_poses.Add(aTick, Bones());
        return true;
    }

    char Present(uint64_t aTick)
    {
        // Only 63587 lists a graph for the ragdoll passes. Without them its bodies move and its bones stay.
        if (NeedsRagdollPass(m_updated, m_graph.character.ragdollDriver != nullptr, m_graph.noRagdollPasses))
            ListForPhysicsStep(m_graph);
        // 63589 must not generate again. With an empty pose, 63581's foot IK reads invalid scratch.
        m_graph.behaviourUpdated = false;
        if (!m_poses.Show(aTick, Bones()))
            m_graph.lod = 0;
        return m_result;
    }

  private:
    [[nodiscard]] std::span<std::byte> Bones() const
    {
        static_assert(sizeof(hkQsTransform) == sizeof(PoseBone));
        const auto* output = m_graph.generatorOutputs[0];
        if (!output || !output->tracks || output->tracks->numTracks <= 2 ||
            !(output->tracks->headers[2].onFraction > 0.f))
            return {};
        return std::as_writable_bytes(output->Pose());
    }

    void SetInputs(const ActorKey& aActor, const GraphVariables& aVariables)
    {
        // A copy that left its saddle keeps its sit until its exit clip's end restores its bones (CopyExits).
        auto& holder = *m_graph.holder;
        const auto* process = holder.currentProcess;
        const auto shown = holder.actorState.GetSitSleepState();
        if (m_exits.Write(aActor, shown, aVariables.sit, process && process->processLevel <= 1, CellOf(holder)))
            holder.actorState.SetSitSleepStateFlags(aVariables.sit);
        if (auto* random = m_graph.behaviorGraph->random)
            *random = {aVariables.seed, aVariables.random};
    }

    bool Write(const ActorKey& aActor, const GraphVariables& aVariables)
    {
        const auto* words = m_graph.behaviorGraph->animationVariables;
        if (!words || !words->data || words->size != aVariables.words.size())
            return false;
        std::copy(aVariables.words.begin(), aVariables.words.end(), words->data);
        SetInputs(aActor, aVariables);
        return true;
    }

    EngineGraphCalls m_calls;
    BShkbAnimationGraph& m_graph;
    BSAnimationUpdateData& m_data;
    void* m_pScratch;
    PoseTimeline& m_poses;
    CopyExits& m_exits;
    char m_result{};
    bool m_updated{};
};
} // namespace

char ActorAnimation::Update(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch) const
{
    const auto channel = Find(apGraph);
    if (!channel || !apGraph->behaviorGraph || !apData || s_replaying == apGraph ||
        m_engine.paired(channel->binding.key))
        return m_engine.update(apGraph, apData, apScratch);
    channel->project.store(Project(*apGraph));
    if (channel->recorder)
    {
        OwnerStep owner{*this, *channel->recorder, *apGraph, channel->binding.graph->manager, channel->tick.load()};
        const ScopedSet current(s_owner, &owner);
        apData->interpAllowed = false;
        return m_engine.update(apGraph, apData, apScratch);
    }

    // 37905 starts the local transition synchronously, before a writer change can arrive.
    if (m_engine.driving(channel->binding.holder))
        return m_engine.update(apGraph, apData, apScratch);
    const auto job = channel->replay.load().lock();
    if (!job && !channel->active.load())
        return m_engine.update(apGraph, apData, apScratch);
    SkyrimGraph target(m_engine, *apGraph, *apData, apScratch, channel->poses, m_exits);
    if (job && job->Result() == GraphResult::Waiting)
    {
        const ScopedSet replay(s_replaying, apGraph);
        const auto result = job->Execute(channel->binding.key, target);
        // A failed later operation leaves the copy on its last pose until a fresh point.
        // ResumeNative replaces the channel when this registration really leaves replay.
        if (result == GraphResult::Applied)
            channel->active.store(true);
    }
    return target.Present(channel->tick.load(std::memory_order_relaxed));
}

void ActorAnimation::Step(hkbBehaviorGraph* apGraph, hkEventContext* apContext, float aStep,
                          Engine::SignatureOf<58329>* apReal)
{
    // 58329 also steps sub-behaviours. Only the outer graph records inputs and node choices.
    auto* owner = s_owner && !s_owner->recorded && s_owner->graph.behaviorGraph == apGraph ? s_owner : nullptr;
    std::vector<NodePick> picks;
    std::optional<ScopedSet<GraphPicks>> choices;
    if (owner)
    {
        owner->recorded = true;
        std::optional<GraphPoint> point;
        auto& actor = *owner->graph.holder;
        // Query bIsSynced only after the native pair and kill flags have both cleared.
        const auto* queue = owner->graph.character.eventQueue;
        const int32_t waiting = queue ? queue->count : 0;
        if (owner->recorder.WantsPoint() && CanTakePoint(actor.InPair(), actor.IsInKillMove(), waiting) &&
            !actor.InPairClip())
        {
            point.emplace();
            point->state = GraphInternalState::Take(owner->graph);
            point->project = Project(owner->graph);
            point->activeNodesChanged = apGraph->stateOrTransitionChanged != 0;
            point->clips = owner->source.m_clips.Held(owner->manager);
            point->props = ReadProps(actor);
        }
        else if (owner->recorder.WantsPoint() && waiting)
            spdlog::debug("Graph stream: {:X}'s sync point waits for {} raised events: {}", actor.formID, waiting,
                          EventNames(owner->graph, *queue));
        owner->recorder.BeginUpdate(owner->tick, aStep, ReadVariables(owner->graph), std::move(point));
        choices.emplace(g_picks, GraphPicks{&owner->graph.character, &picks});
    }
#if COOP_TEST_HARNESS
    if (const auto* observe = g_graphObserver.load())
        observe->enter(s_replaying, apGraph);
#endif
    apReal(apGraph, apContext, aStep);
#if COOP_TEST_HARNESS
    if (const auto* observe = g_graphObserver.load())
        observe->leave(s_replaying);
#endif
    if (owner)
    {
        // EndUpdate makes these inputs available to the serial drain.
#if COOP_TEST_HARNESS
        if (const auto* observe = g_graphObserver.load())
            observe->recorded(owner->recorder, owner->graph, owner->tick);
#endif
        owner->recorder.EndUpdate(std::move(picks));
    }
}

bool ActorAnimation::Event(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent) const
{
    if (!apGraph || !apEvent || !apGraph->behaviorGraph || apGraph == s_replaying)
        return false;
    const auto channel = Find(apGraph);
    if (!channel || m_engine.paired(channel->binding.key))
        return false;
    if (!channel->recorder)
        return channel->active.load() && !m_engine.driving(channel->binding.holder);
    if (const auto id = EventId(*apGraph, *apEvent))
        channel->recorder->Event(*id, ReadVariables(*apGraph));
    return false;
}

void ActorAnimation::Generate(BShkbAnimationGraph* apGraph) const
{
    if (const auto channel = Find(apGraph); channel && channel->recorder && !m_engine.paired(channel->binding.key))
        channel->recorder->Generate();
}

void ActorAnimation::Clone(hkbEventsFromRangeModifier* apClone, const hkbEventsFromRangeModifier* apTemplate)
{
    // 59723 otherwise leaves these fields uninitialized. Range events must see the same template values.
    if (apClone && apTemplate)
    {
        apClone->inputValue = apTemplate->inputValue;
        apClone->lowerBound = apTemplate->lowerBound;
    }
}
} // namespace Coop::Native
