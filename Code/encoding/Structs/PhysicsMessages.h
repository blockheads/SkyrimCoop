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
// Bodies' states on the stream (docs/design/physics-authority-plan.md), unreliable both ways: a guest's of the bodies
// it has authority over, to the host; the host's of every other body near a game, each as that game hears it.
struct BodyStates
{
    bool operator==(const BodyStates&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Tick, Wire::List(States, kMaxBodies)); }

    uint64_t Tick{};
    std::vector<BodyState> States;
    static constexpr uint64_t kMaxBodies = 4096; // a packet carries ~30
};
} // namespace Payloads

struct BodyStatesRequest final : MessageOf<Payloads::BodyStates, kBodyStatesRequest> {};
struct NotifyBodyStates final : MessageOf<Payloads::BodyStates, kNotifyBodyStates> {};
