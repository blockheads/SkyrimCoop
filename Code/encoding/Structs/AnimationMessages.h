#pragma once

#include <Wire/Message.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
// An owner game's graph inputs for its actors since its last batch (docs/design/graph-input-stream.md).
struct GraphOpsBatch
{
    bool operator==(const GraphOpsBatch&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Ops); }

    GraphOps Ops{}; // emptied if it does not decode
};

// A copy's game asks the owner for a sync point: its copy has none yet, or its stream had a gap.
struct GraphSync
{
    bool operator==(const GraphSync&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id); }

    uint32_t Id{};
};

// An owner's graph right after one of its updates: where its copies' replay starts.
struct GraphSyncPoint
{
    bool operator==(const GraphSyncPoint&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Id, Update, Tick, State, Wire::List(Words, 65536, [](auto& aWords, uint32_t& aWord) { aWords(Wire::Bits<32>(aWord)); }),
                 Wire::Bits<32>(Seed.Seed), Wire::Bits<32>(Seed.Current), Wire::Bits<1>(ActiveNodesChanged), Wire::Bits<32>(Project),
                 Wire::List(ClipSets, 8, [](auto& aSets, auto& aSet) { aSets(Wire::Bits<8>(aSet.first), Wire::Bits<16>(aSet.second)); }),
                 Wire::List(AnimObjects, 16, [](auto& aObjects, auto& aObject) { aObjects(Wire::Bits<32>(aObject.first), Wire::Bits<1>(aObject.second)); }),
                 Wire::Bits<4>(Sit));
    }

    uint32_t Id{};
    uint32_t Update{};  // its updates so far: the ops from this update index on follow it
    uint64_t Tick{};    // the owner's frame tick then
    std::string State;  // its whole graph (Skyrim: Havok's internal state, sync/animation/GraphState.h)
    std::vector<uint32_t> Words; // its variables, exact
    GraphSeed Seed{};
    // Its next update walks its active nodes again (stateOrTransitionChanged: its last generate pass changed a
    // blender's children). Not node state: Havok's restore clears it.
    bool ActiveNodesChanged{};
    uint32_t Project{}; // its behaviour project's name hashed: a copy with another graph (a leveled base not yet its owner's) waits
    // Each clip set its process holds: (the set, ActionClips::Set; the event loaded into it). Its clips play them.
    std::vector<std::pair<uint8_t, uint16_t>> ClipSets;
    // The props its graph shows (AnimationObjects: ANIO form id, drawn): loaded by triggers the point skips past.
    std::vector<std::pair<uint32_t, bool>> AnimObjects;
    // Its actor's sit state then (ActorState1 bits 14-17): an enter before the point (ChairEnterHandler 42831) is
    // no event its copy replays.
    uint8_t Sit{};
};
} // namespace Payloads

struct GraphOpsRequest final : MessageOf<Payloads::GraphOpsBatch, kGraphOpsRequest> {};
struct NotifyGraphOps final : MessageOf<Payloads::GraphOpsBatch, kNotifyGraphOps> {};
struct GraphSyncRequest final : MessageOf<Payloads::GraphSync, kGraphSyncRequest> {};
struct NotifyGraphSync final : MessageOf<Payloads::GraphSync, kNotifyGraphSync> {};
struct GraphSyncPointRequest final : MessageOf<Payloads::GraphSyncPoint, kGraphSyncPointRequest> {};
struct NotifyGraphSyncPoint final : MessageOf<Payloads::GraphSyncPoint, kNotifyGraphSyncPoint> {};
