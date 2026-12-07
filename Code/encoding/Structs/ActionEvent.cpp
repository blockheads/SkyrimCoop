#include <Structs/ActionEvent.h>
#include <Wire/Serialization.h>
#include <sstream>

using Wire::Serialization;

enum DifferentialFlags
{
    kActionId = 1 << 0,
    kTargetId = 1 << 1,
    kIdleId = 1 << 2,
    kState = 1 << 3,
    kType = 1 << 4,
    kEventName = 1 << 5,
    kTargetEventName = 1 << 6,
    kGraphRandom = 1 << 7,
    kTargetActor = 1 << 8,
    kGraphState = 1 << 9,
    kStateAfter = 1 << 10
};
constexpr uint32_t cFlagBits = 11;

bool ActionEvent::operator==(const ActionEvent& acRhs) const noexcept
{
    return Tick == acRhs.Tick &&
           // ActorId == acRhs.ActorId && // ActorId is a local field as it is filled up latter by the game client
           ActionId == acRhs.ActionId && State1 == acRhs.State1 && State2 == acRhs.State2 && Type == acRhs.Type && TargetId == acRhs.TargetId && TargetActor == acRhs.TargetActor && IdleId == acRhs.IdleId && EventName == acRhs.EventName && TargetEventName == acRhs.TargetEventName && GraphRandom == acRhs.GraphRandom && GraphState == acRhs.GraphState && StateAfter1 == acRhs.StateAfter1 && StateAfter2 == acRhs.StateAfter2;
}

bool ActionEvent::operator!=(const ActionEvent& acRhs) const noexcept
{
    return !operator==(acRhs);
}

void ActionEvent::GenerateDifferential(const ActionEvent& aPrevious, Wire::Buffer::Writer& aWriter) const noexcept
{
    uint16_t flags = 0;

    if (ActionId != aPrevious.ActionId)
        flags |= kActionId;

    if (TargetId != aPrevious.TargetId)
        flags |= kTargetId;

    if (IdleId != aPrevious.IdleId)
        flags |= kIdleId;

    if (State1 != aPrevious.State1 || State2 != aPrevious.State2)
        flags |= kState;
    if (StateAfter1 != aPrevious.StateAfter1 || StateAfter2 != aPrevious.StateAfter2)
        flags |= kStateAfter;

    if (Type != aPrevious.Type)
        flags |= kType;

    if (EventName != aPrevious.EventName)
        flags |= kEventName;

    if (TargetEventName != aPrevious.TargetEventName)
        flags |= kTargetEventName;

    if (GraphRandom != aPrevious.GraphRandom)
        flags |= kGraphRandom;

    if (TargetActor != aPrevious.TargetActor)
        flags |= kTargetActor;

    if (GraphState != aPrevious.GraphState)
        flags |= kGraphState;

    aWriter.WriteBits(flags, cFlagBits);

    {
        const auto tickDiff = Tick - aPrevious.Tick;
        Serialization::WriteVarInt(aWriter, tickDiff);
    }

    if (flags & kActionId)
    {
        Serialization::WriteVarInt(aWriter, ActionId);
    }

    if (flags & kTargetId)
    {
        Serialization::WriteVarInt(aWriter, TargetId);
    }

    if (flags & kIdleId)
    {
        Serialization::WriteVarInt(aWriter, IdleId);
    }

    if (flags & kState)
    {
        aWriter.WriteBits(State1, 32);
        aWriter.WriteBits(State2, 32);
    }

    if (flags & kType)
    {
        Serialization::WriteVarInt(aWriter, Type);
    }

    if (flags & kEventName)
    {
        Serialization::WriteString(aWriter, EventName);
    }

    if (flags & kTargetEventName)
    {
        Serialization::WriteString(aWriter, TargetEventName);
    }

    if (flags & kGraphRandom)
        Serialization::WriteVarInt(aWriter, GraphRandom);

    if (flags & kTargetActor)
    {
        Serialization::WriteVarInt(aWriter, TargetActor);
    }
    if (flags & kGraphState)
        Serialization::WriteString(aWriter, GraphState);
    if (flags & kStateAfter)
    {
        aWriter.WriteBits(StateAfter1, 32);
        aWriter.WriteBits(StateAfter2, 32);
    }
}

void ActionEvent::ApplyDifferential(Wire::Buffer::Reader& aReader) noexcept
{
    uint64_t flags = 0;

    aReader.ReadBits(flags, cFlagBits);

    {
        const auto tickDiff = Serialization::ReadVarInt(aReader);
        Tick += tickDiff;
    }

    if (flags & kActionId)
    {
        ActionId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    if (flags & kTargetId)
    {
        TargetId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    if (flags & kIdleId)
    {
        IdleId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    if (flags & kState)
    {
        uint64_t tmp = 0;
        aReader.ReadBits(tmp, 32);
        State1 = tmp & 0xFFFFFFFF;
        aReader.ReadBits(tmp, 32);
        State2 = tmp & 0xFFFFFFFF;
    }

    if (flags & kType)
    {
        Type = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }

    if (flags & kEventName)
    {
        EventName = Serialization::ReadString(aReader);
    }

    if (flags & kTargetEventName)
    {
        TargetEventName = Serialization::ReadString(aReader);
    }

    if (flags & kGraphRandom)
        GraphRandom = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    if (flags & kTargetActor)
    {
        TargetActor = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    }
    if (flags & kGraphState)
        GraphState = Serialization::ReadString(aReader);
    if (flags & kStateAfter)
    {
        uint64_t after = 0;
        aReader.ReadBits(after, 32);
        StateAfter1 = after & 0xFFFFFFFF;
        aReader.ReadBits(after, 32);
        StateAfter2 = after & 0xFFFFFFFF;
    }
}
