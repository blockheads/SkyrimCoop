#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Havok/hkEventContext.h>
#include <Havok/hkbNode.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Graphs.h>
#if COOP_TEST_HARNESS
#include <Intercepts/Observers.h>
#endif

namespace Hooks
{
namespace
{
GraphCallbacks s_callbacks{};

struct GraphUpdate : Detour<63587>
{
    static char Hook(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch)
    {
        return s_callbacks.update ? s_callbacks.update(apGraph, apData, apScratch) : Real(apGraph, apData, apScratch);
    }
    static char Plain(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch)
    {
        return Real(apGraph, apData, apScratch);
    }
};

struct BehaviourUpdate : Detour<58329>
{
    static void Hook(hkbBehaviorGraph* apBehaviour, hkEventContext* apContext, float aStep)
    {
        if (s_callbacks.step)
            return s_callbacks.step(apBehaviour, apContext, aStep, &Real);
        Real(apBehaviour, apContext, aStep);
    }
};

// A clone made before its template was compiled has no set, which 59686 reads unchecked.
struct ExpressionUpdate : Detour<59686>
{
    static void Hook(hkbEvaluateExpressionModifier* apModifier, const hkEventContext* apContext, float aStep)
    {
        if (apModifier->expressions && !apModifier->compiledExpressionSet)
        {
            spdlog::warn("Compiling the expressions of {}, which had none", apModifier->name ? apModifier->name : "a modifier");
            apModifier->Precompute(*apContext);
        }
        Real(apModifier, apContext, aStep);
    }
};

struct MatchRagdollPose : Detour<59583>
{
    static void Hook(hkbPoseMatchingGenerator* apNode, void* apContext, float aStep)
    {
        if (s_callbacks.match)
            return s_callbacks.match(apNode, apContext, aStep, &Real);
        Real(apNode, apContext, aStep);
    }
};

struct SynchronizedClip : Detour<63050>
{
    static void Hook(BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep)
    {
        if (s_callbacks.scene)
            return s_callbacks.scene(apClip, aContext, aStep, &Real);
        Real(apClip, aContext, aStep);
    }
};

struct GraphGenerate : Detour<63568>
{
    static uint64_t Hook(BShkbAnimationGraph* apGraph, char aQueued)
    {
        if (s_callbacks.generate)
            s_callbacks.generate(apGraph);
        return Real(apGraph, aQueued);
    }
    static uint64_t Plain(BShkbAnimationGraph* apGraph, char aQueued)
    {
        return Real(apGraph, aQueued);
    }
};

struct GraphSendEvent : Detour<63591>
{
    static bool Hook(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent)
    {
        if (s_callbacks.event && s_callbacks.event(apGraph, apEvent))
            return false;
        return Plain(apGraph, apEvent);
    }
    static bool Plain(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent)
    {
        const bool taken = Real(apGraph, apEvent);
#if COOP_TEST_HARNESS
        if (const auto observe = g_eventObserver.load())
            observe(apGraph, apEvent, taken);
#endif
        return taken;
    }
};

struct LoadEventClips : Detour<43621>
{
    static void* Hook(BSFixedString* apEvent, Actor* apActor, uint32_t aSet, uint32_t aFlags, void* apCallback,
                      void* apLock, bool aKeep)
    {
        if (s_callbacks.load)
            s_callbacks.load(apActor, nullptr, aSet, apEvent);
        return Real(apEvent, apActor, aSet, aFlags, apCallback, apLock, aKeep);
    }
};

struct LoadEventClipsQueued : Detour<43622>
{
    static void* Hook(BSFixedString* apEvent, Actor* apActor, uint32_t aSet, uint32_t aFlags, void* apCallback,
                      void* apLock, void* apMore, bool aKeep)
    {
        if (s_callbacks.load)
            s_callbacks.load(apActor, nullptr, aSet, apEvent);
        return Real(apEvent, apActor, aSet, aFlags, apCallback, apLock, apMore, aKeep);
    }
};
struct LoadManagerClips : Detour<43624>
{
    static void* Hook(BSFixedString* apEvent, void* apManager, uint32_t aSet, uint32_t aFlags, void* apCallback,
                      void* apLock, void* apMore, bool aKeep)
    {
        if (s_callbacks.load)
            s_callbacks.load(nullptr, apManager, aSet, apEvent);
        return Real(apEvent, apManager, aSet, aFlags, apCallback, apLock, apMore, aKeep);
    }
};

// BSAnimationGraphManager's destructor (63355): its address can hold the next manager.
struct DestructManager : Detour<63355>
{
    static void* Hook(void* apManager)
    {
        if (s_callbacks.forget)
            s_callbacks.forget(apManager);
        return Real(apManager);
    }
};

struct CollectLeafFirst : Detour<59319>
{
    static void* Hook(hkbNode* apRoot, void* apGraph, uint32_t aFlags, void* apList, void* apMap, void* apChildren,
                      void* apOldList, void* apOldMap, void* apContext, uint8_t aSync, void* apRestore)
    {
        if (apRestore && s_callbacks.restoreWalk)
            if (const auto walk = s_callbacks.restoreWalk())
                return walk(apRoot, apGraph, aFlags, apList, apMap, apChildren, apOldList, apOldMap, apContext, aSync,
                            apRestore);
        return Real(apRoot, apGraph, aFlags, apList, apMap, apChildren, apOldList, apOldMap, apContext, aSync,
                    apRestore);
    }
};

struct CopyForClone : Detour<59723>
{
    static hkbEventsFromRangeModifier* Hook(hkbEventsFromRangeModifier* apClone,
                                            const hkbEventsFromRangeModifier* apTemplate)
    {
        hkbEventsFromRangeModifier* pClone = Real(apClone, apTemplate);
        if (s_callbacks.clone)
            s_callbacks.clone(pClone, apTemplate);
        return pClone;
    }
};

Initializer s_graphHooks([] {
    Install<GraphUpdate>();
    Install<BehaviourUpdate>();
    Install<ExpressionUpdate>();
    Install<MatchRagdollPose>();
    Install<SynchronizedClip>();
    Install<GraphGenerate>();
    Install<GraphSendEvent>();
    Install<LoadEventClips>();
    Install<LoadEventClipsQueued>();
    Install<LoadManagerClips>();
    Install<DestructManager>();
    Install<CollectLeafFirst>();
    Install<CopyForClone>();
});
} // namespace

char UpdateGraph(BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData, void* apScratch)
{
    return GraphUpdate::Plain(apGraph, apData, apScratch);
}

bool SendGraphEvent(BShkbAnimationGraph* apGraph, const BSFixedString* apEvent)
{
    return GraphSendEvent::Plain(apGraph, apEvent);
}

uint64_t GeneratePose(BShkbAnimationGraph* apGraph, char aQueued)
{
    return GraphGenerate::Plain(apGraph, aQueued);
}

void SetGraphCallbacks(GraphCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
