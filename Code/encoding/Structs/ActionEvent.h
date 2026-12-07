#pragma once

#include <Wire/Buffer.h>

#include <cstdint>
#include <string>

// An action an actor took (TESActionData), for its copies to take too.
struct ActionEvent
{
    uint64_t Tick{0};
    uint32_t ActorId{0}; // this game's, filled in by it: not on the wire
    uint32_t ActionId{0};
    uint32_t TargetId{0};
    // An actor target between games: its session id + 1 (0 none), as its form id names nothing in the other game.
    uint32_t TargetActor{0};
    uint32_t IdleId{0};
    uint32_t State1{0};
    uint32_t State2{0};
    // Its actor state once the action was taken (sneaking is toggled by it): what a copy on its stream takes.
    uint32_t StateAfter1{0};
    uint32_t StateAfter2{0};
    uint32_t Type{0};
    std::string EventName{};
    std::string TargetEventName{};
    uint32_t GraphRandom{0}; // the seed of its graph's picks (hkbBehaviorGraph's generator); 0: none read
    // The resulting graph for an unpaired action, used if a copy cannot take its event.
    std::string GraphState{};

    // Equal on the wire: ActorId aside.
    bool operator==(const ActionEvent& acRhs) const noexcept
    {
        return Tick == acRhs.Tick && ActionId == acRhs.ActionId && TargetId == acRhs.TargetId && TargetActor == acRhs.TargetActor &&
               IdleId == acRhs.IdleId && State1 == acRhs.State1 && State2 == acRhs.State2 && StateAfter1 == acRhs.StateAfter1 &&
               StateAfter2 == acRhs.StateAfter2 && Type == acRhs.Type && EventName == acRhs.EventName && TargetEventName == acRhs.TargetEventName &&
               GraphRandom == acRhs.GraphRandom && GraphState == acRhs.GraphState;
    }
};

// The codec (Wire/ActionEventCodec.cpp): an action as its difference from the one before it (its tick's step, then
// the fields that changed), and read onto that one. As a field: its difference from an empty action.
void WriteActionDiff(Wire::Buffer::Writer& aWriter, const ActionEvent& acAction, const ActionEvent& acPrevious) noexcept;
void ReadActionDiff(Wire::Buffer::Reader& aReader, ActionEvent& aAction) noexcept;
void WriteValue(Wire::Buffer::Writer& aWriter, const ActionEvent& acAction) noexcept;
void ReadValue(Wire::Buffer::Reader& aReader, ActionEvent& aAction) noexcept;
