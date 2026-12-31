#include <adapters/Animation/GraphInternalState.h>

#include <Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkEventContext.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/hkbCharacter.h>
#include <Havok/hkbNode.h>
#include <ScopedSet.h>
#include <Values/GraphState.h>
#include <Values/NodeMemory.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <iterator>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace
{
// An hkStringPtr's text: its lowest bit flags a string it owns.
const char* Text(const char* apStringPtr) noexcept
{
    return reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(apStringPtr) & ~uintptr_t(1));
}

std::string_view ClassName(const hkbNode& acNode)
{
    const hkClass* pClass = acNode.GetClassType();
    return pClass && pClass->name ? std::string_view(pClass->name) : std::string_view{};
}

uint32_t CheckOf(const hkbNode& acNode)
{
    return GraphState::Check(ClassName(acNode), acNode.name ? Text(acNode.name) : "");
}

void AddReference(void* apObject)
{
    ENGINE_FUNCTION(s_add, 57010);
    s_add.Get()(apObject);
}

void RemoveReference(void* apObject)
{
    ENGINE_FUNCTION(s_remove, 57011);
    s_remove.Get()(apObject);
}

// hkContainerAllocators::singleton: the allocator Havok's arrays use (bufFree: vtable 4).
void* Containers()
{
    POINTER_SKYRIMSE(uint8_t, s_containers, 383828);
    return s_containers.Get();
}

void FreeArray(void* apData, int32_t aCapacityAndFlags, uint32_t aElementSize)
{
    if (!apData || aCapacityAndFlags < 0) // DONT_DEALLOCATE
        return;
    using TFree = void(void*, void*, int32_t);
    void* pAllocator = Containers();
    (*reinterpret_cast<TFree***>(pAllocator))[4](pAllocator, apData,
                                                 int32_t(aElementSize * uint32_t(aCapacityAndFlags & 0x3FFFFFFF)));
}

// A running transition's: its effect remade by setInternalStateUser (59343), its effect's own state carried (59342).
NodeMemory::Pointer PointerKind(std::string_view aClass, std::string_view aMember)
{
    if (aClass == "hkbStateMachineActiveTransitionInfo")
    {
        if (aMember == "transitionEffect")
            return NodeMemory::Pointer::kSkip;
        if (aMember == "transitionEffectInternalStateInfo")
            return NodeMemory::Pointer::kNested;
    }
    return NodeMemory::Pointer::kUnknown;
}

// A class's reflection for NodeMemory, built once (its own members; hkReferencedObject's are not memory).
const NodeMemory::Class* Reflected(const hkClass* apClass, int aDepth = 0)
{
    static std::recursive_mutex s_lock;
    static std::unordered_map<const hkClass*, std::unique_ptr<NodeMemory::Class>> s_classes;
    if (!apClass || aDepth > 4)
        return nullptr;
    std::scoped_lock _{s_lock};
    if (const auto it = s_classes.find(apClass); it != s_classes.end())
        return it->second.get();
    auto pClass = std::make_unique<NodeMemory::Class>();
    pClass->Size = uint32_t(std::max(apClass->objectSize, 0));
    for (int32_t i = 0; i < apClass->numDeclaredMembers; ++i)
    {
        const hkClassMember& cMember = apClass->declaredMembers[i];
        const bool cStruct = cMember.type == NodeMemory::kStruct ||
                             (cMember.type == NodeMemory::kArray && cMember.subtype == NodeMemory::kStruct);
        pClass->Members.push_back({cMember.offset, cMember.type, cMember.subtype,
                                   uint16_t(std::max<int16_t>(cMember.cArraySize, 0)),
                                   cStruct ? Reflected(cMember.klass, aDepth + 1) : nullptr,
                                   PointerKind(apClass->name ? apClass->name : "", cMember.name ? cMember.name : "")});
    }
    return s_classes.emplace(apClass, std::move(pClass)).first->second.get();
}

// Every class the game links, by name (hkBuiltinTypeRegistry::StaticLinkedClasses 239939).
const hkClass* ClassNamed(const std::string& acName)
{
    static std::mutex s_lock;
    static std::unordered_map<std::string, const hkClass*> s_byName;
    std::scoped_lock _{s_lock};
    if (s_byName.empty())
    {
        POINTER_SKYRIMSE(const hkClass*, s_linked, 239939);
        for (const hkClass* const* ppClass = s_linked.Get(); ppClass && *ppClass; ++ppClass)
            if ((*ppClass)->name)
                s_byName.emplace((*ppClass)->name, *ppClass);
    }
    const auto it = s_byName.find(acName);
    return it == s_byName.end() ? nullptr : it->second;
}

// A node class's internal state class (<class>InternalState): a state object's own getClassType returns 0.
const NodeMemory::Class* StateOf(std::string_view aNodeClass)
{
    const auto* pReflected = Reflected(ClassNamed(std::string(aNodeClass) + "InternalState"));
    return pReflected && !NodeMemory::HasPointers(*pReflected) ? pReflected : nullptr;
}

// A node's plain members, of its class and its parents up to the node bases: a BS node's runtime ones, which have no
// internal state (BSTimerModifier::secondsElapsed), and the ones another node writes (a blender's blendParameter,
// frozen by BSCyclicBlendTransitionGenerator 63132). The rest equal the template's on every game. What a class's
// carried state names stays the activation's, for a pose matcher's blender too (59586 restores none of it).
const NodeMemory::Class* RuntimeOf(const hkClass* apNodeClass)
{
    static std::mutex s_lock;
    static std::unordered_map<const hkClass*, std::unique_ptr<NodeMemory::Class>> s_classes;
    if (!apNodeClass)
        return nullptr;
    std::scoped_lock _{s_lock};
    if (const auto it = s_classes.find(apNodeClass); it != s_classes.end())
        return it->second.get();
    auto pClass = std::make_unique<NodeMemory::Class>();
    pClass->Size = uint32_t(std::max(apNodeClass->objectSize, 0));
    for (const hkClass* pLevel = apNodeClass; pLevel && pLevel->name; pLevel = pLevel->parent)
    {
        const std::string_view cName = pLevel->name;
        if (cName == "hkbNode" || cName == "hkbGenerator" || cName == "hkbModifier" || cName == "hkbTransitionEffect" ||
            cName == "hkbBindable" || cName == "hkReferencedObject")
            break;
        std::vector<NodeMemory::NamedMember> declared;
        for (int32_t i = 0; i < pLevel->numDeclaredMembers; ++i)
        {
            const hkClassMember& cMember = pLevel->declaredMembers[i];
            declared.push_back({cMember.name ? cMember.name : "",
                                {cMember.offset, cMember.type, cMember.subtype,
                                 uint16_t(std::max<int16_t>(cMember.cArraySize, 0)),
                                 cMember.type == NodeMemory::kStruct ? Reflected(cMember.klass) : nullptr}});
        }
        std::vector<std::string_view> state;
        const hkClass* pState = StateOf(cName) ? ClassNamed(std::string(cName) + "InternalState") : nullptr;
        for (int32_t i = 0; pState && i < pState->numDeclaredMembers; ++i)
            if (const char* pName = pState->declaredMembers[i].name)
                state.emplace_back(pName);
        std::ranges::copy(NodeMemory::RuntimeMembers(declared, state), std::back_inserter(pClass->Members));
    }
    if (pClass->Members.empty())
        pClass.reset();
    return s_classes.emplace(apNodeClass, std::move(pClass)).first->second.get();
}

std::string Bytes(const Wire::Buffer& acBuffer, const Wire::Buffer::Writer& acWriter)
{
    return acBuffer.ToString(acWriter.Size());
}

Wire::Buffer::Reader ReaderOf(const std::string& acBytes)
{
    return Wire::Buffer::Reader{std::string_view(acBytes)};
}

using Nodes = std::unordered_map<uint16_t, hkbNode*>;

// Where setInternalStateUser (59343) finds a running transition's effect: a state's transitions or a machine's
// wildcards (another machine's, by id).
const hkbNode* EffectTemplate(const hkbStateMachineTransitions& acMachine,
                              const hkbStateMachineTransitionInfoReference& acReference, const Nodes& acTemplates)
{
    const hkbStateMachineTransitionInfoArray* pTransitions = nullptr;
    if (acReference.fromStateIndex == -1)
    {
        const hkbStateMachineTransitions* pMachine = &acMachine;
        if (acReference.stateMachineId != -1)
        {
            const auto it = acTemplates.find(uint16_t(acReference.stateMachineId));
            if (it == acTemplates.end() || ClassName(*it->second) != "hkbStateMachine")
                return nullptr;
            pMachine = static_cast<const hkbStateMachineTransitions*>(it->second);
        }
        pTransitions = pMachine->wildcardTransitions;
    }
    else if (acReference.fromStateIndex >= 0 && acReference.fromStateIndex < acMachine.states.size &&
             acMachine.states.data[acReference.fromStateIndex])
        pTransitions = acMachine.states.data[acReference.fromStateIndex]->transitions;
    if (!pTransitions || acReference.transitionIndex < 0 ||
        acReference.transitionIndex >= pTransitions->transitions.size)
        return nullptr;
    return pTransitions->transitions.data[acReference.transitionIndex].transition;
}

// Skyrim's updateActiveNodes (60079) walks with 59319, which drops its restore map; while a restore runs, that walk
// goes to Havok's own 59318 instead, whose 59326 gives each node its state as it activates.
thread_local bool s_restoring = false;

// Its active clips' local times (hkbClipGenerator +0xF0), for the logs.
std::string ClipTimes(const hkbBehaviorGraphNode& acGraph)
{
    std::string times;
    for (int32_t i = 0; acGraph.activeNodes && i < acGraph.activeNodes->size; ++i)
        if (const hkbNode* pNode = acGraph.activeNodes->data[i].nodeClone;
            pNode && ClassName(*pNode) == "hkbClipGenerator")
            times += std::format("{}={:08X} ", pNode->name ? Text(pNode->name) : "",
                                 std::bit_cast<uint32_t>(static_cast<const hkbClipGenerator*>(pNode)->localTime));
    return times;
}

// Its templates by id: numbered alike from the same behaviour files (setNodeIds 58369).
Nodes TemplatesOf(hkbNode& aRoot)
{
    Nodes templates{{aRoot.id, &aRoot}};
    hkbNodeIterator nodesOf(0, &aRoot);
    while (hkbNode* pNode = nodesOf.Next())
        templates.emplace(pNode->id, pNode);
    return templates;
}

Nodes ActiveOf(const hkbBehaviorGraphNode& aGraph)
{
    Nodes active;
    for (int32_t i = 0; aGraph.activeNodes && i < aGraph.activeNodes->size; ++i)
        if (hkbNode* pClone = aGraph.activeNodes->data[i].nodeClone)
            active.emplace(pClone->id, pClone);
    return active;
}

// The state its owner sent for a node, in an object the node makes. Null: this game's node takes none of it.
hkReferencedObject* MakeState(const GraphState::Node& acNode, hkbNode& aNode, NodeMemory::Hooks& aHooks)
{
    const auto* pClass = acNode.State ? StateOf(ClassName(aNode)) : nullptr;
    hkReferencedObject* pState = pClass ? aNode.CreateInternalState() : nullptr;
    if (!pState)
        return nullptr;
    auto reader = ReaderOf(*acNode.State); // NOLINT(bugprone-unchecked-optional-access): pClass needs it
    if (NodeMemory::Read(reader, reinterpret_cast<uint8_t*>(pState), *pClass, &aHooks))
        return pState;
    RemoveReference(pState);
    return nullptr;
}

std::unique_ptr<hkbNodeInternalStateInfo> MakeInfo(const GraphState::Node& acNode, hkReferencedObject* apState)
{
    auto pInfo = std::make_unique<hkbNodeInternalStateInfo>();
    std::memcpy(pInfo->syncInfo, &acNode.Sync, sizeof(pInfo->syncInfo));
    pInfo->hasActivateBeenCalled = acNode.Activated;
    pInfo->internalState = apState;
    return pInfo;
}

struct StateHooks;
GraphState::Node NodeOf(const hkbNodeInternalStateInfo& acInfo, const hkbNode& acNode, StateHooks& aHooks);

// A state's arrays and its machine's running transitions' effect states, on each side.
struct StateHooks final : NodeMemory::Hooks
{
    // Copy: the machine whose state is read and its game's templates by id.
    const hkbStateMachineTransitions* Machine = nullptr;
    const Nodes* Templates = nullptr;
    struct Pending
    {
        hkbStateMachineActiveTransitionInfo* Transition;
        GraphState::Node Effect;
    };
    std::vector<Pending> Waiting;
    std::vector<std::unique_ptr<hkbNodeInternalStateInfo>> Infos; // ours: Havok never frees them
    std::vector<hkReferencedObject*> States;                      // made here, released after the restore
    std::vector<hkbNodeInternalStateInfo**> Slots;                // ours in machines' states: nulled before those go
    uint32_t Effects = 0, LostEffects = 0;

    bool Reserve(NodeMemory::ArrayView& aArray, uint32_t aCount, uint32_t aElementSize) override
    {
        ENGINE_FUNCTION(s_reserve, 57048);
        s_reserve.Get()(Containers(), &aArray, int32_t(aCount), int32_t(aElementSize));
        return aArray.Data && (aArray.CapacityAndFlags & 0x3FFFFFFF) >= int32_t(aCount);
    }

    void WriteNested(Wire::Buffer::Writer& aWriter, const uint8_t* acpObject, const NodeMemory::Member&) override
    {
        const auto& cTransition = *reinterpret_cast<const hkbStateMachineActiveTransitionInfo*>(acpObject);
        const bool cPresent = cTransition.transitionEffectInternalStateInfo && cTransition.transitionEffect;
        aWriter.WriteBits(cPresent ? 1 : 0, 1);
        if (cPresent)
        {
            const std::string cEffect = GraphState::Encode(
                {NodeOf(*cTransition.transitionEffectInternalStateInfo, *cTransition.transitionEffect, *this)});
            Wire::Serialization::WriteVarInt(aWriter, cEffect.size());
            aWriter.WriteBytes(std::span<const char>(cEffect));
        }
    }

    bool ReadNested(Wire::Buffer::Reader& aReader, uint8_t* apObject, const NodeMemory::Member&) override
    {
        auto& transition = *reinterpret_cast<hkbStateMachineActiveTransitionInfo*>(apObject);
        transition.transitionEffectInternalStateInfo = nullptr;
        uint64_t present = 0, size = 0;
        if (!aReader.ReadBits(present, 1))
            return false;
        if (!present)
            return true;
        if (!Wire::Serialization::TryReadVarInt(aReader, size) || size > (1u << 20))
            return false;
        std::string bytes(size, '\0');
        std::vector<GraphState::Node> effect;
        if (!aReader.ReadBytes({reinterpret_cast<uint8_t*>(bytes.data()), bytes.size()}) ||
            !GraphState::Decode(bytes, effect) || effect.size() != 1)
            return false;
        Waiting.push_back({&transition, std::move(effect[0])}); // its effect's references come after it in the state
        return true;
    }

    // After a machine's state read: each running transition's effect state, made by the effect its machine will
    // clone, behind an info of ours.
    void Resolve()
    {
        for (const auto& pending : Waiting)
        {
            ++Effects;
            const hkbNode* pEffect =
                Machine && Templates
                    ? EffectTemplate(*Machine, pending.Transition->transitionInfoReferenceForTE, *Templates)
                    : nullptr;
            hkReferencedObject* pState = pEffect && CheckOf(*pEffect) == pending.Effect.Check
                                             ? MakeState(pending.Effect, *const_cast<hkbNode*>(pEffect), *this)
                                             : nullptr;
            if (!pState)
            {
                ++LostEffects;
                continue;
            }
            auto pInfo = MakeInfo(pending.Effect, pState);
            pending.Transition->transitionEffectInternalStateInfo = pInfo.get();
            Slots.push_back(&pending.Transition->transitionEffectInternalStateInfo);
            States.push_back(pState);
            Infos.push_back(std::move(pInfo));
        }
        Waiting.clear();
    }
};

// One node's entry from getInternalState's info: its id, its node's check, sync, and its state's bytes.
GraphState::Node NodeOf(const hkbNodeInternalStateInfo& acInfo, const hkbNode& acNode, StateHooks& aHooks)
{
    GraphState::Node node;
    node.Id = uint16_t(acInfo.nodeId);
    node.Check = CheckOf(acNode);
    std::memcpy(&node.Sync, acInfo.syncInfo, sizeof(node.Sync));
    node.Activated = acInfo.hasActivateBeenCalled;
    if (acInfo.internalState)
        if (const auto* pClass = StateOf(ClassName(acNode)))
        {
            Wire::Buffer buffer;
            Wire::Buffer::Writer writer(&buffer);
            NodeMemory::Write(writer, reinterpret_cast<const uint8_t*>(acInfo.internalState), *pClass, &aHooks);
            node.State = Bytes(buffer, writer);
        }
    return node;
}

// Deactivated, then activated with each node's state: a machine's restored state, a blender's restored children
// (59326). Its variable set is kept (released with discard-when-inactive, 58331), the owner's words in it.
void Reactivate(hkbBehaviorGraph& aGraph, hkEventContext& aContext, std::span<const uint32_t> aWords,
                std::span<hkbNodeInternalStateInfo*> aNodes)
{
    auto* pSet = aGraph.animationVariables;
    AddReference(pSet);
    reinterpret_cast<hkbNode&>(aGraph).Deactivate(aContext);
    if (!aGraph.animationVariables)
        aGraph.animationVariables = pSet;
    else
        RemoveReference(pSet);
    auto* pWords = aGraph.animationVariables;
    std::copy_n(aWords.begin(), std::min<size_t>(aWords.size(), pWords->size), pWords->data);

    ENGINE_FUNCTION(s_setInternalState, 58373);
    const auto cCount = int32_t(aNodes.size());
    hkbBehaviorGraphInternalState state{};
    state.nodeInternalStateInfos = {aNodes.data(), cCount, cCount | int32_t(0x80000000)};
    state.variableValueSet = pWords; // copied onto itself
    const ScopedSet restoring(s_restoring, true);
    s_setInternalState.Get()(&aGraph, &aContext, &state);
}

// Not in the state its owner's machine is.
bool InOtherState(const hkbNode& acClone, const hkbNodeInternalStateInfo& acInfo)
{
    return acInfo.internalState && ClassName(acClone) == "hkbStateMachine" &&
           static_cast<const hkbStateMachineNode&>(acClone).currentStateId !=
               static_cast<const hkbStateMachineInternalState*>(acInfo.internalState)->currentStateId;
}

// A machine whose entered index (+0x102) is past its states, what a later exit (59411) reads (docs/bugs.md,
// guest-rides-host-horse). Reads no pointer it finds.
void WarnOfLostStates(const Nodes& acClones, uint32_t aForm)
{
    for (const auto& [cId, pClone] : acClones)
    {
        if (ClassName(*pClone) != "hkbStateMachine")
            continue;
        const auto& cMachine = *static_cast<const hkbStateMachineNode*>(pClone);
        const uint32_t cIndex = cMachine.currentStateIndexAndEntered >> 1;
        if (cIndex >= uint32_t(std::max(cMachine.states.size, 0)) || !cMachine.states.data)
            spdlog::warn("Graph stream: {:X}'s machine {} after its restore: index {} (entered {}) of {} states at {}, "
                         "current state {}",
                         aForm, cId, cIndex, cMachine.currentStateIndexAndEntered & 1, cMachine.states.size,
                         static_cast<const void*>(cMachine.states.data), cMachine.currentStateId);
    }
}
} // namespace

namespace GraphInternalState
{
Engine::SignatureOf<59318>* RestoreWalk() noexcept
{
    ENGINE_FUNCTION(activate, 59318);
    return s_restoring ? activate.Get() : nullptr;
}

std::string Take(const BShkbAnimationGraph& acGraph)
{
    auto* pGraph = reinterpret_cast<hkbBehaviorGraphNode*>(acGraph.behaviorGraph);
    if (!pGraph || !pGraph->activeNodes)
        return {};
    std::unordered_map<uint16_t, const hkbNode*> active;
    for (int32_t i = 0; i < pGraph->activeNodes->size; ++i)
        if (const hkbNode* pClone = pGraph->activeNodes->data[i].nodeClone)
        {
            // A cross-blend's effect and second blender are no point's to carry: none until it ends.
            if (ClassName(*pClone) == "BSCyclicBlendTransitionGenerator" &&
                !GraphState::CarriesCyclicMode(
                    static_cast<const BSCyclicBlendTransitionGenerator*>(pClone)->currentMode))
            {
                spdlog::debug("Graph stream: {:X}'s sync point waits for {}'s cross-blend",
                              acGraph.holder ? acGraph.holder->formID : 0, pClone->name ? Text(pClone->name) : "");
                return {};
            }
            active.emplace(pClone->id, pClone);
        }
    ENGINE_FUNCTION(s_getInternalState, 58372);
    hkbBehaviorGraphInternalState state{};
    state.nodeInternalStateInfos = {nullptr, 0, int32_t(0x80000000)};
    s_getInternalState.Get()(pGraph, &state);

    StateHooks hooks;
    std::vector<GraphState::Node> nodes;
    uint32_t states = 0, runtimes = 0;
    for (int32_t i = 0; i < state.nodeInternalStateInfos.size; ++i)
    {
        hkbNodeInternalStateInfo* pInfo = state.nodeInternalStateInfos.data[i];
        if (!pInfo)
            continue;
        if (const auto it = active.find(uint16_t(pInfo->nodeId)); it != active.end())
        {
            auto node = NodeOf(*pInfo, *it->second, hooks);
            states += node.State.has_value();
            if (const auto* pRuntime = RuntimeOf(it->second->GetClassType()))
            {
                Wire::Buffer buffer;
                Wire::Buffer::Writer writer(&buffer);
                NodeMemory::Write(writer, reinterpret_cast<const uint8_t*>(it->second), *pRuntime);
                node.Runtime = Bytes(buffer, writer);
                ++runtimes;
            }
            nodes.push_back(std::move(node));
        }
        RemoveReference(pInfo); // its state with it (58398)
    }
    FreeArray(state.nodeInternalStateInfos.data, state.nodeInternalStateInfos.capacity, sizeof(void*));
    if (state.variableValueSet)
        RemoveReference(state.variableValueSet);
    const auto* pQueue = acGraph.character.eventQueue;
    spdlog::debug("Graph stream: {:X}'s sync point of {} active nodes ({} states, {} runtime members), {} events "
                  "waiting; clips {}",
                  acGraph.holder ? acGraph.holder->formID : 0, nodes.size(), states, runtimes,
                  pQueue ? pQueue->count : -1, ClipTimes(*pGraph));
    return GraphState::Encode(nodes);
}

bool Give(const BShkbAnimationGraph& aGraph, hkEventContext& aContext, const std::string& acState,
          std::span<const uint32_t> aWords)
{
    auto* pBehaviour = aGraph.behaviorGraph;
    const auto* pGraph = reinterpret_cast<hkbBehaviorGraphNode*>(pBehaviour);
    const uint32_t cForm = aGraph.holder ? aGraph.holder->formID : 0;
    std::vector<GraphState::Node> nodes;
    const char* pMissing = !pGraph || !pGraph->rootGenerator     ? "no root generator"
                           : !pBehaviour->animationVariables     ? "no variables"
                           : !GraphState::Decode(acState, nodes) ? "its state does not decode"
                                                                 : nullptr;
    if (pMissing)
    {
        spdlog::debug("Graph stream: {:X} takes no sync point: {}", cForm, pMissing);
        return false;
    }

    const auto cTemplates = TemplatesOf(*pGraph->rootGenerator);
    StateHooks hooks;
    hooks.Templates = &cTemplates;
    std::vector<std::unique_ptr<hkbNodeInternalStateInfo>> infos;
    std::vector<hkbNodeInternalStateInfo*> list;
    std::vector<const GraphState::Node*> runtime;
    uint32_t unmatched = 0, otherNode = 0, notFitting = 0, states = 0;
    for (const auto& cNode : nodes)
    {
        const auto it = cTemplates.find(cNode.Id);
        if (it == cTemplates.end() || CheckOf(*it->second) != cNode.Check)
        {
            ++(it == cTemplates.end() ? unmatched : otherNode);
            continue;
        }
        hkbNode& node = *it->second;
        hooks.Machine =
            ClassName(node) == "hkbStateMachine" ? static_cast<const hkbStateMachineTransitions*>(&node) : nullptr;
        hooks.Waiting.clear();
        hkReferencedObject* pState = MakeState(cNode, node, hooks);
        if (pState)
        {
            hooks.Resolve();
            hooks.States.push_back(pState);
            ++states;
        }
        else if (cNode.State)
            ++notFitting;
        auto pInfo = MakeInfo(cNode, pState);
        pInfo->nodeId = int16_t(cNode.Id);
        if (!cNode.Runtime.empty())
            runtime.push_back(&cNode);
        list.push_back(pInfo.get());
        infos.push_back(std::move(pInfo));
    }

    Reactivate(*pBehaviour, aContext, aWords, list);
    // The events its deactivation and its nodes' activations raised (start states entered before their states were
    // set, 59365): its owner's queue was empty after its update.
    int32_t dropped = 0;
    if (auto* pQueue = aGraph.character.eventQueue)
    {
        dropped = pQueue->count;
        pQueue->head = pQueue->tail = pQueue->count = 0;
    }

    // Readout: its owner's nodes not active after the restore, its machines not in their restored state.
    const auto cClones = ActiveOf(*pGraph);
    uint32_t inactive = 0, otherState = 0;
    for (const auto* pInfo : list)
    {
        const auto it = cClones.find(uint16_t(pInfo->nodeId));
        inactive += it == cClones.end();
        otherState += it != cClones.end() && InOtherState(*it->second, *pInfo);
    }
    for (auto** ppSlot : hooks.Slots)
        *ppSlot = nullptr;
    for (auto* pState : hooks.States)
        RemoveReference(pState);

    // The nodes' plain members, onto their new clones.
    uint32_t runtimes = 0;
    for (const auto* pNode : runtime)
    {
        const auto it = cClones.find(pNode->Id);
        const auto* pRuntime = it != cClones.end() && CheckOf(*it->second) == pNode->Check
                                   ? RuntimeOf(it->second->GetClassType())
                                   : nullptr;
        auto reader = ReaderOf(pNode->Runtime);
        runtimes += pRuntime && NodeMemory::Read(reader, reinterpret_cast<uint8_t*>(it->second), *pRuntime);
    }
    WarnOfLostStates(cClones, cForm);
    spdlog::debug("Graph stream: {:X} restored {} of {} nodes with a state, {} runtime of {} (no node {}, other node "
                  "{}, not fitting {}; "
                  "transition effects {}, lost {}); then {} active, {} of its owner's not, {} machines in another "
                  "state; {} events dropped; clips {}",
                  cForm, states, nodes.size(), runtimes, runtime.size(), unmatched, otherNode, notFitting,
                  hooks.Effects, hooks.LostEffects, cClones.size(), inactive, otherState, dropped, ClipTimes(*pGraph));
    return true;
}
} // namespace GraphInternalState
