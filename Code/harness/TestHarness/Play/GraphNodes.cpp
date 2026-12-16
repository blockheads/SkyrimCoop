#include <Animation/GraphReference.h>
#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkbNode.h>
#include <TESObjectREFR.h>
#include <TestHarness/Play/GraphReads.h>
#include <Utils.h>
#include <algorithm>
#include <format>

namespace TestHarness::Graphs
{
namespace
{
const char* Name(const char* apString)
{
    // hkStringPtr carries an ownership bit.
    const auto* text = reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(apString) & ~uintptr_t{1});
    return text ? text : "";
}

std::string_view Type(const hkbNode* apNode)
{
    const auto* type = apNode ? apNode->GetClassType() : nullptr;
    return type && type->name ? type->name : "";
}

const hkbBehaviorGraphNode* Root(const BShkbAnimationGraph& aGraph)
{
    return reinterpret_cast<const hkbBehaviorGraphNode*>(aGraph.behaviorGraph);
}

const char* State(const hkbStateMachineNode& aMachine, int32_t aId)
{
    const auto& states = aMachine.states;
    for (int32_t i = 0; states.data && i < states.size; ++i)
        if (const auto* state = states.data[i]; state && state->stateId == aId)
            return Name(state->name);
    return "";
}

template <class F> void EachMachine(const hkbBehaviorGraphNode* apGraph, const F& aVisit, unsigned aDepth = 0)
{
    const auto* map = apGraph ? apGraph->nodeTemplateToCloneMap : nullptr;
    if (!map || !map->elements || aDepth > 8)
        return;
    for (int32_t i = 0; i <= map->hashMod; ++i)
    {
        const auto& pair = map->elements[i];
        if (!pair.key || pair.key == ~uintptr_t{} || !pair.value)
            continue;
        const auto* clone = reinterpret_cast<const hkbNode*>(pair.value);
        const auto type = Type(clone);
        if (type == "hkbBehaviorReferenceGenerator")
            EachMachine(static_cast<const hkbBehaviorReferenceGenerator*>(clone)->behavior, aVisit, aDepth + 1);
        else if (type == "hkbStateMachine" && clone->name)
            aVisit(Name(apGraph->name), *static_cast<const hkbStateMachineNode*>(clone),
                   *reinterpret_cast<const hkbStateMachineNode*>(pair.key));
    }
}

template <class F> void EachClip(const hkbBehaviorGraphNode* apGraph, const F& aVisit, unsigned aDepth = 0)
{
    const auto* nodes = apGraph ? apGraph->activeNodes : nullptr;
    if (!nodes || !nodes->data || aDepth > 8)
        return;
    for (int32_t i = 0; i < nodes->size; ++i)
    {
        const auto* node = nodes->data[i].nodeClone;
        const auto type = Type(node);
        if (type == "hkbBehaviorReferenceGenerator")
            EachClip(static_cast<const hkbBehaviorReferenceGenerator*>(node)->behavior, aVisit, aDepth + 1);
        else if (type.ends_with("ClipGenerator") && node->name)
        {
            const auto* clip = type == "hkbClipGenerator" ? static_cast<const hkbClipGenerator*>(node) : nullptr;
            const auto* binding = clip && clip->animationControl ? clip->animationControl->binding : nullptr;
            aVisit(Name(node->name), clip, binding ? binding->animation : nullptr);
        }
    }
}
} // namespace

Json Machines(TESObjectREFR& aRef, std::string_view aFilter)
{
    auto rows = Json::array();
    const bool found = WithGraphReference<BSAnimationGraphManager>(
        [&](auto** out) { return EngineVirtual(aRef.animationGraphHolder).GetBSAnimationGraph(out); },
        [&](auto* manager) {
            const BSScopedLock<BSRecursiveLock> guard(manager->lock);
            const auto* graph = manager->GetGraph();
            if (!graph || !graph->behaviorGraph)
                return false;
            EachMachine(Root(*graph), [&](const char* behavior, const auto& clone, const auto& source) {
                const auto* name = Name(clone.name);
                if (!std::string_view(name).contains(aFilter))
                    return;
                const auto index = clone.nextStartStateIndexOverride;
                const auto& states = clone.states;
                const auto* next = states.data && index >= 0 && index < states.size ? states.data[index] : nullptr;
                rows.push_back({{"behaviour", behavior},
                                {"name", name},
                                {"active", clone.isActive},
                                {"state", State(clone, clone.currentStateId)},
                                {"start_override", next ? Name(next->name) : ""},
                                {"clone", std::format("{:X}", reinterpret_cast<uintptr_t>(&clone))},
                                {"template_active", source.isActive},
                                {"template_state", State(clone, source.currentStateId)},
                                {"template_start", State(clone, source.startStateId)}});
            });
            return true;
        });
    if (!found)
        return Error("no behavior graph");
    return {{"ok", true}, {"machines", std::move(rows)}};
}

Json Clips(const BShkbAnimationGraph& aGraph)
{
    std::vector<std::string> names;
    auto detail = Json::object();
    EachClip(Root(aGraph), [&](const char* name, const hkbClipGenerator* clip, const hkaAnimation* animation) {
        names.emplace_back(name);
        if (clip)
            detail[name] = {{"loaded", animation != nullptr},
                            {"local_time", clip->localTime},
                            {"at_end", clip->atEnd},
                            {"duration", animation ? animation->duration : 0.f}};
    });
    std::ranges::sort(names);
    return {{"clips", std::move(names)}, {"detail", std::move(detail)}};
}

// The step still owns the graph. Never re-enter its manager from an animation worker.
std::vector<std::string> States(const BShkbAnimationGraph& aGraph)
{
    std::vector<std::string> rows;
    EachMachine(Root(aGraph), [&](const char* behavior, const auto& clone, const auto&) {
        rows.push_back(std::format("{}/{}={}{}", behavior, Name(clone.name), State(clone, clone.currentStateId),
                                   clone.isActive ? "" : " (inactive)"));
    });
    EachClip(Root(aGraph), [&](const char* name, const hkbClipGenerator* clip, const hkaAnimation* animation) {
        rows.push_back(std::format("clip {}{}", name, clip && !animation ? " (no file)" : ""));
    });
    std::ranges::sort(rows);
    return rows;
}
} // namespace TestHarness::Graphs
