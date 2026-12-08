#include <Actor.h>
#include <ActorExtension.h>
#include <Animation/BSAnimationUpdateData.h>
#include <animation/ActorClipSets.h>
#include <animation/ActorStateRules.h>
#include <animation/DeferredClips.h>
#include <animation/GraphStream.h>
#include <animation/PoseMatch.h>
#include <animation/ReplayState.h>
#include <ActionClips.h>
#include <AnimationObjects.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/BShkbHkxDB.h>
#include <Havok/BSSynchronizedClipGenerator.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/GraphInternalState.h>
#include <Havok/hkbNode.h>
#include <Havok/hkbVariableValueSet.h>
#include <Havok/hkEventContext.h>
#include <Havok/bhkWorldM.h>
#include <Hooks/Sides.h>
#include <Misc/BSFixedString.h>
#include <core/World.h>
#include <core/WorldGate.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <ScopedSet.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>

// The graph input stream's hooks (docs/design/graph-input-stream.md): an owned actor's graph inputs recorded; a copy on
// the stream driven by its owner's ops instead of its own update and events.
namespace
{
// The stream's own calls into the engine (the replayer's, LoadState's zero-step update 63602): passed through.
thread_local bool s_inStream = false;

// Its variables' words, in place.
std::span<const uint32_t> Words(const BShkbAnimationGraph& acGraph)
{
    const auto* pSet = acGraph.behaviorGraph ? acGraph.behaviorGraph->animationVariables : nullptr;
    return pSet && pSet->data ? std::span<const uint32_t>(pSet->data, pSet->size) : std::span<const uint32_t>{};
}

// The generator output's pose track as the stream's bones (the same 48-byte hkQsTransform).
static_assert(sizeof(PoseBone) == sizeof(hkQsTransform));
std::span<PoseBone> PoseOf(const hkbGeneratorOutput& acOutput)
{
    const auto cPose = acOutput.Pose();
    return {reinterpret_cast<PoseBone*>(cPose.data()), cPose.size()};
}

// Its owner's match (GraphPick): the first takes the child's whole weight at once, as 59583's own first match.
void TakeMatch(hkbPoseMatchingGenerator& aNode, int32_t aMatch) noexcept
{
    if (PoseMatch::Snaps(aNode.currentMatch))
        for (int32_t i = 0; i < aNode.childCount; ++i)
            aNode.children[i]->weight = i == aMatch ? 1.f : 0.f;
    aNode.currentMatch = aMatch;
}

GraphSeed Seed(const BShkbAnimationGraph& acGraph)
{
    const auto* pRandom = acGraph.behaviorGraph ? acGraph.behaviorGraph->random : nullptr;
    return pRandom ? GraphSeed{pRandom->seed, pRandom->current} : GraphSeed{};
}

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
    return pEntry && pEntry->value >= 0 && pEntry->value <= UINT16_MAX ? std::optional(uint16_t(pEntry->value)) : std::nullopt;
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

std::optional<uint16_t> TimeDeltaIndex(const BShkbAnimationGraph& acGraph)
{
    if (!acGraph.hkxDB)
        return std::nullopt;
    BSFixedString name("TimeDelta");
    const auto* pEntry = Find(acGraph.hkxDB->animationVariables, name.data);
    name.Release();
    return pEntry && pEntry->value >= 0 && pEntry->value <= UINT16_MAX ? std::optional(uint16_t(pEntry->value)) : std::nullopt;
}

// Each actor's clip sets, by its graph manager: a save's reload names no actor (43624).
ActorClipSets s_clipSets;

bool Mirrored(uint32_t aSet) noexcept
{
    return aSet == ActionClips::kAction || aSet == ActionClips::kInstant || aSet == ActionClips::kMovement;
}

void RecordClipLoad(const void* apManager, uint32_t aSet, const char* acpEvent)
{
    if (!apManager || !acpEvent || !Mirrored(aSet))
        return;
    s_clipSets.Record(apManager, uint8_t(aSet), acpEvent);
}

// Its loads since the last op into its stream, before the op that follows them (on its owner's game, the action is
// performed once its files are in).
void SendClipLoads(GraphStreams& aStreams, uint32_t aFormId, const BShkbAnimationGraph& acGraph)
{
    for (const auto& [cSet, cEvent] : s_clipSets.TakeUnsent(acGraph.holder ? acGraph.holder->GraphManagerKey() : nullptr))
    {
        BSFixedString event(cEvent.c_str());
        if (const auto cId = EventId(acGraph, event))
            aStreams.OnClips(aFormId, aStreams.Tick(), cSet, *cId);
        event.Release();
    }
}

std::vector<std::pair<uint8_t, uint16_t>> HeldClipSets(const BShkbAnimationGraph& acGraph)
{
    std::vector<std::pair<uint8_t, uint16_t>> sets;
    for (const auto& [cSet, cEvent] : s_clipSets.TakeHeld(acGraph.holder ? acGraph.holder->GraphManagerKey() : nullptr))
    {
        BSFixedString event(cEvent.c_str());
        if (const auto cId = EventId(acGraph, event))
            sets.emplace_back(cSet, *cId);
        event.Release();
    }
    return sets;
}

// Its behaviour project ("WolfProject"), hashed: never 0.
uint32_t Project(const BShkbAnimationGraph& acGraph)
{
    uint32_t hash = 2166136261u;
    for (const char* p = acGraph.projectName; p && *p; ++p)
        hash = (hash ^ uint8_t(*p)) * 16777619u;
    return hash ? hash : 1;
}

// The graph of an actor its copies have: any NPC's; of this game's player the third-person one (its manager's first).
// Its first-person graph, updated and sent events beside it under the same holder, is no copy's.
// Only an actor's: furniture and weapons hold graphs too (a forge's), and are no Actor to read.
bool CopiesHave(const BShkbAnimationGraph& acGraph)
{
    return acGraph.holder->formType == Actor::Type && (acGraph.holder->formID != 0x14 || acGraph.holder->GraphKey(0) == &acGraph);
}

// An owner on its own body, off its stream: in a pair's instance (32808), in a kill move, or in a pair's clip
// (bIsSynced: an attacker's or a rider's runs on after the instance ends). A sync point taken in a synchronized clip
// starts it over on the copy.
bool OwnBody(Actor& aHolder)
{
    return aHolder.InPair() || aHolder.IsInKillMove() || aHolder.InPairClip();
}

// An owner's 63587 under way, for its behaviour graph's update under it.
thread_local BShkbAnimationGraph* s_owner = nullptr;
// A copy's replayed update on this thread: its owner's picks in it.
thread_local std::span<const GraphPick> s_picks;

// coop_BShkbAnimationGraph_Generate (63568), from 63589 when the graph updated this frame: an owner's, for its copies.
struct GraphGenerate : Hooks::Detour<63568>
{
    static uint64_t Hook(BShkbAnimationGraph* apGraph, char aQueued)
    {
        if (const WorldGate::Reader cWorld; cWorld && !s_inStream && apGraph && apGraph->holder && CopiesHave(*apGraph))
        {
            auto& streams = World::Streams();
            if (streams.Recording(apGraph->holder->formID))
                streams.OnGenerate(apGraph->holder->formID, streams.Tick());
        }
        return Real(apGraph, aQueued);
    }

    // Skyrim's own generate, past this hook: a copy's replayed pass (SkyrimGraphTarget).
    static uint64_t Plain(BShkbAnimationGraph* apGraph, char aQueued) { return Real(apGraph, aQueued); }
};

// BShkbAnimationGraph::SendEvent (63591): every input event of a graph, before it handles it.
struct GraphSendEvent : Hooks::Detour<63591>
{
    static bool Hook(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent)
    {
        const WorldGate::Reader cWorld;
        if (!cWorld || s_inStream || !apGraph || !apGraph->holder || !apEvent || !CopiesHave(*apGraph))
            return Real(apGraph, apEvent);
        auto& streams = World::Streams();
        const uint32_t cFormId = apGraph->holder->formID;
        // A copy on the stream takes its owner's events alone, but in a pair on this game (a kill move's half, 32803):
        // that one plays on its own body, off the stream.
        if (streams.OnStream(cFormId) && !streams.HoldWhile(cFormId, apGraph->holder->InPair()))
            return false;
        // An owner's half of a pair comes through here too (both already in the instance: 32803).
        if (streams.Recording(cFormId))
        {
            streams.HoldPointsWhile(cFormId, OwnBody(*apGraph->holder));
            SendClipLoads(streams, cFormId, *apGraph);
            if (const auto cId = EventId(*apGraph, *apEvent))
                streams.OnEvent(cFormId, streams.Tick(), *cId, Words(*apGraph), Seed(*apGraph));
        }
        return Real(apGraph, apEvent);
    }

    // Skyrim's own send, past this hook: a copy's replayed event (SkyrimGraphTarget).
    static bool Plain(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent) { return Real(apGraph, apEvent); }
};

// The replayer's surface over a copy's graph, inside its update (63587).
struct SkyrimGraphTarget final : IGraphTarget
{
    BShkbAnimationGraph& Graph;
    BSAnimationUpdateData Data;
    void* Scratch;
    char Result = 0;
    SkyrimGraphTarget(BShkbAnimationGraph& aGraph, const BSAnimationUpdateData& acData, void* apScratch)
        : Graph(aGraph), Data(acData), Scratch(apScratch)
    {
    }

    std::vector<uint32_t> Words() override
    {
        const auto cWords = ::Words(Graph);
        return {cWords.begin(), cWords.end()};
    }
    void WriteWords(std::span<const uint32_t> aWords) override
    {
        const auto* pSet = Graph.behaviorGraph ? Graph.behaviorGraph->animationVariables : nullptr;
        if (pSet && pSet->data)
            std::copy_n(aWords.begin(), std::min<size_t>(aWords.size(), pSet->size), pSet->data);
    }
    void SetSeed(const GraphSeed& acSeed) override
    {
        if (Graph.behaviorGraph && Graph.behaviorGraph->random)
            *Graph.behaviorGraph->random = {acSeed.Seed, acSeed.Current};
    }
    bool LoadPoint(const Payloads::GraphSyncPoint& acPoint) override
    {
        if (!Graph.holder || !Graph.behaviorGraph)
            return false;
        // Its owner's whole graph through Havok's own restore (58373): each node's state, and the children those
        // states choose; not Skyrim's save, which leaves generators to choose again (Faendal's turn blend).
        hkEventContext context(&Graph.character, Graph.hkWorldM ? Graph.hkWorldM->GetWorld() : nullptr);
        if (!GraphInternalState::Give(Graph, context, acPoint.State, acPoint.Words))
            return false;
        // Its owner's walk to come: the restore's own walk cleared it (60079).
        Graph.behaviorGraph->stateOrTransitionChanged = acPoint.ActiveNodesChanged;
        SetSeed(acPoint.Seed);
        Graph.holder->actorState.flags1 = ActorStateRules::WithSit(Graph.holder->actorState.flags1, acPoint.Sit);
        return true;
    }
    void SendEvent(uint16_t aEventId) override
    {
        if (const auto* pName = EventName(Graph, aEventId))
            GraphSendEvent::Plain(&Graph, pName);
    }
    std::shared_ptr<std::atomic<bool>> RequestClips(uint8_t aSet, uint16_t aEventId) override
    {
        if (!Mirrored(aSet))
            return nullptr;
        const auto* pName = EventName(Graph, aEventId);
        if (!pName || !pName->data || !Graph.holder)
            return nullptr;
        // Between frames: this is the graph's update, its manager's lock held.
        const uint32_t cHandle = Graph.holder->GetHandle().handle.iBits;
        // Released since (the session ended): the actor is its own game's, its process's loads its own.
        const auto cCopy = [cHandle] {
            auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(cHandle));
            return pActor && pActor->GetExtension()->IsCopy() ? pActor : nullptr;
        };
        return DeferClipRequest([cCopy] { return cCopy() != nullptr; }, [cCopy, event = std::string(pName->data), aSet](const auto& acDone) {
            Actor* pActor = cCopy();
            const bool cLoading = pActor && ActionClips::Request(*pActor, event.c_str(), ActionClips::Set(aSet), acDone);
            spdlog::debug("Graph stream: copy {:X} loads {}'s clip files into set {}: {}", pActor ? pActor->formID : 0, event, aSet,
                          cLoading ? "loading" : "none");
            return cLoading;
        });
    }
    std::vector<GraphPick> OwnersPicks;
    void Picks(std::span<const GraphPick> aPicks) override { OwnersPicks.assign(aPicks.begin(), aPicks.end()); }
    void Update(float aStep) override;
    // Inline, not through the behaviour job queue (63568's second argument): the same pass.
    void Generate() override { GraphGenerate::Plain(&Graph, 0); }
    // The newer output (+0x220), which 63568 generated into and 63581 poses the skeleton from.
    std::span<const PoseBone> GeneratedPose() override
    {
        return Graph.generatorOutputs[0] ? PoseOf(*Graph.generatorOutputs[0]) : std::span<const PoseBone>{};
    }
    void ShowPose(std::span<const PoseBone> aPose) override
    {
        if (!Graph.generatorOutputs[0])
            return;
        const auto cPose = PoseOf(*Graph.generatorOutputs[0]);
        std::copy_n(aPose.begin(), std::min(aPose.size(), cPose.size()), cPose.begin());
    }
    // Its pose track is off (onFraction 0): 63581's foot IK branch would copy its scratch output's junk.
    bool HasPose() override
    {
        const auto* pTracks = Graph.generatorOutputs[0] ? Graph.generatorOutputs[0]->tracks : nullptr;
        return !pTracks || pTracks->numTracks <= 2 || pTracks->headers[2].onFraction > 0.f;
    }
    // LOD 0: 63589 poses no bone and writes none; its next update (63587) sets the LOD again.
    void KeepSkeleton() override { Graph.lod = 0; }
    void HoldAnimObjects(std::span<const std::pair<uint32_t, bool>> aObjects) override
    {
        if (!Graph.holder)
            return;
        for (const auto& [cObject, cDrawn] : aObjects)
            AnimationObjects::Hold(*Graph.holder, {cObject, cDrawn});
    }
};

// coop_BShkbAnimationGraph_UpdateInterpolated (63587): one graph's update, its channels already applied (63590).
struct GraphUpdate : Hooks::Detour<63587>
{
    static char Hook(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch)
    {
        const WorldGate::Reader cWorld;
        if (!cWorld || s_inStream || !apGraph || !apGraph->holder || !apGraph->behaviorGraph || !apData || !CopiesHave(*apGraph))
            return Real(apGraph, apData, apScratch);
        auto& streams = World::Streams();
        const uint32_t cFormId = apGraph->holder->formID;
        // On its own body (in a pair): off its owner's stream, and back from a new sync point after. Its own half of a
        // pair plays out after the instance: its kill move's end, getting on or off its mount.
        if (streams.Held(cFormId))
            streams.HoldWhile(cFormId, ReplayState::CopyOwnBody(apGraph->holder->InPair(), apGraph->holder->IsInKillMove(),
                                                                (apGraph->holder->flags2 & Actor::GETTING_ON_OFF_MOUNT) != 0,
                                                                apGraph->holder->actorState.GetSitSleepState()));
        streams.SeeGraph(cFormId, apGraph);
        if (streams.OnStream(cFormId))
        {
            if (streams.NeedsTimeDelta(cFormId))
                streams.SetTimeDelta(cFormId, TimeDeltaIndex(*apGraph));
            // Its owner's ops due by now instead of its own update; its pose is blended between them (PoseTimeline).
            const ScopedSet cInStream(s_inStream, true);
            SkyrimGraphTarget target(*apGraph, *apData, apScratch);
            streams.Replay(cFormId, target, apGraph, Project(*apGraph));
            // Its generate passes are its owner's, run in the replay: 63589 only interpolates its pose (63581).
            apGraph->behaviourUpdated = false;
            return target.Result;
        }
        if (!streams.Recording(cFormId))
            return Real(apGraph, apData, apScratch);
        // In a pair it is recorded on (its clip's wait at the mark is a pick, 63050), but gives no sync point.
        streams.HoldPointsWhile(cFormId, OwnBody(*apGraph->holder));
        if (streams.NeedsTimeDelta(cFormId))
            streams.SetTimeDelta(cFormId, TimeDeltaIndex(*apGraph));
        // No interpolation: it steps every frame, as its copies replay it, at the engine's own LOD (not `force`, whose
        // full LOD off camera made creatures hover). Its behaviour graph's update records each real step.
        apData->interpAllowed = false;
        const ScopedSet<BShkbAnimationGraph*> cOwner(s_owner, apGraph);
        return Real(apGraph, apData, apScratch);
    }

    // Skyrim's own update, past this hook: a copy's replayed step (SkyrimGraphTarget::Update).
    static char Plain(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch) { return Real(apGraph, apData, apScratch); }
};

void SkyrimGraphTarget::Update(float aStep)
{
    BSAnimationUpdateData data = Data;
    data.deltaTime = aStep;
    // Every op's step at once, at the engine's own LOD and foot IK: `force` also turns foot IK on for an actor
    // the engine would not solve it for, which held a dropped creature in the air.
    data.force = false;
    data.interpAllowed = false;
    s_picks = OwnersPicks;
    Result = GraphUpdate::Plain(&Graph, &data, Scratch);
    s_picks = {};
    OwnersPicks.clear();
}

// hkbBehaviorGraph's update (vfunc 5, 58329) under an owner's 63587: its real step, when it steps.
struct BehaviourUpdate : Hooks::Detour<58329>
{
    static void Hook(hkbBehaviorGraph* apBehaviour, hkEventContext* apContext, float aStep)
    {
        const BShkbAnimationGraph* pGraph = s_owner;
        const WorldGate::Reader cWorld;
        if (!cWorld || s_inStream || !pGraph || pGraph->behaviorGraph != apBehaviour)
            return Real(apBehaviour, apContext, aStep); // a sub-behaviour's, or no owner's
        s_owner = nullptr;
        auto& streams = World::Streams();
        const uint32_t cFormId = pGraph->holder->formID;
        SendClipLoads(streams, cFormId, *pGraph);
        // A sync point as this update begins: its graph after its generate pass, as this update will take it.
        if (streams.PointWanted(cFormId, pGraph))
        {
            Payloads::GraphSyncPoint point;
            point.Tick = streams.Tick();
            point.State = GraphInternalState::Take(*pGraph);
            const auto cWords = Words(*pGraph);
            point.Words.assign(cWords.begin(), cWords.end());
            point.Seed = Seed(*pGraph);
            point.ActiveNodesChanged = pGraph->behaviorGraph->stateOrTransitionChanged != 0;
            point.Project = Project(*pGraph);
            point.ClipSets = HeldClipSets(*pGraph);
            for (const auto& cHeld : AnimationObjects::Of(*pGraph->holder))
                point.AnimObjects.emplace_back(cHeld.AnimObject, cHeld.Drawn);
            point.Sit = ActorStateRules::SitOf(pGraph->holder->actorState.flags1);
            streams.AddPoint(cFormId, std::move(point));
        }
        streams.OnUpdate(cFormId, streams.Tick(), aStep, Words(*pGraph), Seed(*pGraph), pGraph);
        Real(apBehaviour, apContext, aStep);
        streams.OnUpdated(cFormId, Words(*pGraph));
    }
};

// hkbPoseMatchingGenerator's match step (59583), in its update: the get-up candidate its ragdoll lies closest to, the
// node's one read from outside its graph. An owner's pick goes with its update; a copy's node takes it and reads nothing.
struct MatchRagdollPose : Hooks::Detour<59583>
{
    static void Hook(hkbPoseMatchingGenerator* apNode, void* apContext, float aStep)
    {
        if (s_inStream)
        {
            for (const auto& cPick : s_picks)
                if (cPick.Node == apNode->id)
                {
                    spdlog::debug("Graph stream: a copy's node {} '{}' takes its owner's match {} (had {})", apNode->id,
                                  apNode->name ? apNode->name : "", cPick.Value, apNode->currentMatch);
                    TakeMatch(*apNode, cPick.Value);
                }
            const int8_t cMode = std::exchange(apNode->mode, hkbPoseMatchingGenerator::kPlaying); // no match of its own
            Real(apNode, apContext, aStep);
            apNode->mode = cMode;
            return;
        }
        const int32_t cBefore = apNode->currentMatch;
        Real(apNode, apContext, aStep);
        // Its match while it matches, each update: its recorder sends it when it changed or a copy may lack it.
        const auto* pContext = static_cast<const hkEventContext*>(apContext);
        if (apNode->mode != hkbPoseMatchingGenerator::kMatching || apNode->currentMatch < 0 || !pContext || !pContext->character)
            return;
        const auto* pGraph = reinterpret_cast<const BShkbAnimationGraph*>(reinterpret_cast<const uint8_t*>(pContext->character) -
                                                                          offsetof(BShkbAnimationGraph, character));
        const WorldGate::Reader cWorld;
        if (!cWorld || !pGraph->holder || !CopiesHave(*pGraph))
            return;
        if (apNode->currentMatch != cBefore)
            spdlog::debug("Graph stream: {:X}'s node {} '{}' matched {} (had {})", pGraph->holder->formID, apNode->id,
                          apNode->name ? apNode->name : "", apNode->currentMatch, cBefore);
        World::Streams().OnPick(pGraph->holder->formID, apNode->id, apNode->currentMatch);
    }
};

// Its owner's scene answers, standing in for a copy's default scene through one replayed update.
struct OwnersScene final : BSSynchronizedClipGenerator::Scene
{
    uint64_t SizeAndReferences = 0x1FFFF; // hkReferencedObject's, as the default scene's: never freed
    bool InScene = true;
    bool AtMarks = true;
    bool AllInScene() override { return InScene; }
    bool AllAtMarks() override { return AtMarks; }
};

enum ScenePick : int32_t
{
    kAllAtMarks = 1 << 0,
    kAllInScene = 1 << 1,
    kAtMark = 1 << 2,
};

// BSSynchronizedClipGenerator::Update (63050, vtable 5): a pair's clip, which advances only while its scene answers
// that every actor is at its mark, its one read outside its graph. An owner's answers go with its update; a copy
// replaying its stream takes them where its own scene (the default one, no instance here) says yes at once.
struct UpdateSynchronizedClip : Hooks::Detour<63050>
{
    static void Hook(BSSynchronizedClipGenerator* apThis, const hkbContext& acContext, float aTimestep)
    {
        const auto* pGraph = acContext.character
                                 ? reinterpret_cast<const BShkbAnimationGraph*>(reinterpret_cast<const uint8_t*>(acContext.character) -
                                                                                offsetof(BShkbAnimationGraph, character))
                                 : nullptr;
        if (s_inStream)
        {
            // Its owner's answers from this update's pick, else those of its last update (sent when they change).
            int32_t answers = (apThis->allAtMarks ? kAllAtMarks : 0) | (apThis->allInScene ? kAllInScene : 0) | (apThis->atMark ? kAtMark : 0);
            for (const auto& cPick : s_picks)
                if (cPick.Node == apThis->id)
                    answers = cPick.Value;
            OwnersScene scene;
            scene.AtMarks = (answers & kAllAtMarks) != 0;
            scene.InScene = (answers & kAllInScene) != 0;
            auto* pOwn = std::exchange(apThis->scene, &scene);
            Real(apThis, acContext, aTimestep);
            apThis->scene = pOwn;
            apThis->atMark = (answers & kAtMark) != 0;
            return;
        }
        Real(apThis, acContext, aTimestep);
        if (!pGraph || !pGraph->holder)
            return;
        // A copy's half in an instance on this game is at its mark: its owner's game placed it, and the engine cannot
        // walk a copy there (docs/re/systems/actor-ai-and-copies.md).
        if (pGraph->holder->formType == Actor::Type && pGraph->holder->GetExtension()->IsCopy())
        {
            apThis->atMark = true;
            return;
        }
        if (const WorldGate::Reader cWorld; cWorld && CopiesHave(*pGraph))
            World::Streams().OnPick(pGraph->holder->formID, apThis->id,
                                                  (apThis->allAtMarks ? kAllAtMarks : 0) | (apThis->allInScene ? kAllInScene : 0) |
                                                      (apThis->atMark ? kAtMark : 0));
    }
};


void LogOwnerLoad(Actor* apActor, const BSFixedString* apEvent, uint32_t aSet)
{
    if (const WorldGate::Reader cWorld; cWorld && apActor && apEvent && apEvent->data && World::Streams().Recording(apActor->formID))
        spdlog::debug("Graph stream: owner {:X} loads {}'s clip files into set {}", apActor->formID, apEvent->data, aSet);
}

// coop_LoadEventClips (43621) and its queued twin (43622): an actor's game loads an event's clip files into one of its
// sets (3 the action's, 4 an instant interaction's, 47 a movement idle's: 39625, 39291, 41694).
struct LoadEventClips : Hooks::Detour<43621>
{
    static void* Hook(BSFixedString* apEvent, Actor* apActor, uint32_t aSet, uint32_t aFlags, void* apCallback, void* apLock, bool aKeep)
    {
        LogOwnerLoad(apActor, apEvent, aSet);
        if (apActor && apEvent)
            RecordClipLoad(apActor->GraphManagerKey(), aSet, apEvent->data);
        return Real(apEvent, apActor, aSet, aFlags, apCallback, apLock, aKeep);
    }
};

struct LoadEventClipsQueued : Hooks::Detour<43622>
{
    static void* Hook(BSFixedString* apEvent, Actor* apActor, uint32_t aSet, uint32_t aFlags, void* apCallback, void* apLock,
                               void* apMore, bool aKeep)
    {
        LogOwnerLoad(apActor, apEvent, aSet);
        if (apActor && apEvent)
            RecordClipLoad(apActor->GraphManagerKey(), aSet, apEvent->data);
        return Real(apEvent, apActor, aSet, aFlags, apCallback, apLock, apMore, aKeep);
    }
};

// coop_LoadEventClipsForManager (43624): a process's sets reloaded as a save loads (AIProcess::FinishLoadGame).
struct LoadManagerClips : Hooks::Detour<43624>
{
    static void* Hook(BSFixedString* apEvent, void* apManager, uint32_t aSet, uint32_t aFlags, void* apCallback, void* apLock, void* apMore,
                           bool aKeep)
    {
        if (apEvent)
        {
            spdlog::debug("Graph stream: a save's reload loads {}'s clip files into set {}", apEvent->data ? apEvent->data : "", aSet);
            RecordClipLoad(apManager, aSet, apEvent->data);
        }
        return Real(apEvent, apManager, aSet, aFlags, apCallback, apLock, apMore, aKeep);
    }
};

// BSAnimationGraphManager's destructor (63355): its address can hold the next manager.
struct DestructManager : Hooks::Detour<63355>
{
    static void* Hook(void* apManager)
    {
        s_clipSets.Forget(apManager);
        return Real(apManager);
    }
};


Hooks::Initializer s_graphStreamHooks([] {
    Hooks::Install<GraphUpdate>();
    Hooks::Install<BehaviourUpdate>();
    Hooks::Install<GraphGenerate>();
    Hooks::Install<GraphSendEvent>();
    Hooks::Install<MatchRagdollPose>();
    Hooks::Install<UpdateSynchronizedClip>();
    Hooks::Install<LoadEventClips>();
    Hooks::Install<LoadEventClipsQueued>();
    Hooks::Install<LoadManagerClips>();
    Hooks::Install<DestructManager>();
});
} // namespace
