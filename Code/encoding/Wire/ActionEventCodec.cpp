#include <Structs/ActionEvent.h>
#include <Wire/Serialization.h>

using Wire::Serialization;

namespace
{
// Which fields changed, in the order they follow.
enum Changed : uint32_t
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
    kStateAfter = 1 << 10,
};
constexpr uint32_t kChangedBits = 11;

uint32_t ReadVarInt32(Wire::Buffer::Reader& aReader) noexcept
{
    return static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
}

uint32_t ReadBits32(Wire::Buffer::Reader& aReader) noexcept
{
    uint64_t bits = 0;
    aReader.ReadBits(bits, 32);
    return static_cast<uint32_t>(bits);
}
} // namespace

void WriteActionDiff(Wire::Buffer::Writer& aWriter, const ActionEvent& acAction, const ActionEvent& acPrevious) noexcept
{
    const auto& a = acAction;
    const auto& p = acPrevious;
    uint32_t changed = 0;
    changed |= a.ActionId != p.ActionId ? kActionId : 0;
    changed |= a.TargetId != p.TargetId ? kTargetId : 0;
    changed |= a.IdleId != p.IdleId ? kIdleId : 0;
    changed |= a.State1 != p.State1 || a.State2 != p.State2 ? kState : 0;
    changed |= a.Type != p.Type ? kType : 0;
    changed |= a.EventName != p.EventName ? kEventName : 0;
    changed |= a.TargetEventName != p.TargetEventName ? kTargetEventName : 0;
    changed |= a.GraphRandom != p.GraphRandom ? kGraphRandom : 0;
    changed |= a.TargetActor != p.TargetActor ? kTargetActor : 0;
    changed |= a.GraphState != p.GraphState ? kGraphState : 0;
    changed |= a.StateAfter1 != p.StateAfter1 || a.StateAfter2 != p.StateAfter2 ? kStateAfter : 0;

    aWriter.WriteBits(changed, kChangedBits);
    Serialization::WriteVarInt(aWriter, a.Tick - p.Tick);
    if (changed & kActionId)
        Serialization::WriteVarInt(aWriter, a.ActionId);
    if (changed & kTargetId)
        Serialization::WriteVarInt(aWriter, a.TargetId);
    if (changed & kIdleId)
        Serialization::WriteVarInt(aWriter, a.IdleId);
    if (changed & kState)
    {
        aWriter.WriteBits(a.State1, 32);
        aWriter.WriteBits(a.State2, 32);
    }
    if (changed & kType)
        Serialization::WriteVarInt(aWriter, a.Type);
    if (changed & kEventName)
        Serialization::WriteString(aWriter, a.EventName);
    if (changed & kTargetEventName)
        Serialization::WriteString(aWriter, a.TargetEventName);
    if (changed & kGraphRandom)
        Serialization::WriteVarInt(aWriter, a.GraphRandom);
    if (changed & kTargetActor)
        Serialization::WriteVarInt(aWriter, a.TargetActor);
    if (changed & kGraphState)
        Serialization::WriteString(aWriter, a.GraphState);
    if (changed & kStateAfter)
    {
        aWriter.WriteBits(a.StateAfter1, 32);
        aWriter.WriteBits(a.StateAfter2, 32);
    }
}

void ReadActionDiff(Wire::Buffer::Reader& aReader, ActionEvent& aAction) noexcept
{
    uint64_t changed = 0;
    aReader.ReadBits(changed, kChangedBits);
    aAction.Tick += Serialization::ReadVarInt(aReader);
    if (changed & kActionId)
        aAction.ActionId = ReadVarInt32(aReader);
    if (changed & kTargetId)
        aAction.TargetId = ReadVarInt32(aReader);
    if (changed & kIdleId)
        aAction.IdleId = ReadVarInt32(aReader);
    if (changed & kState)
    {
        aAction.State1 = ReadBits32(aReader);
        aAction.State2 = ReadBits32(aReader);
    }
    if (changed & kType)
        aAction.Type = ReadVarInt32(aReader);
    if (changed & kEventName)
        aAction.EventName = Serialization::ReadString(aReader);
    if (changed & kTargetEventName)
        aAction.TargetEventName = Serialization::ReadString(aReader);
    if (changed & kGraphRandom)
        aAction.GraphRandom = ReadVarInt32(aReader);
    if (changed & kTargetActor)
        aAction.TargetActor = ReadVarInt32(aReader);
    if (changed & kGraphState)
        aAction.GraphState = Serialization::ReadString(aReader);
    if (changed & kStateAfter)
    {
        aAction.StateAfter1 = ReadBits32(aReader);
        aAction.StateAfter2 = ReadBits32(aReader);
    }
}

void WriteValue(Wire::Buffer::Writer& aWriter, const ActionEvent& acAction) noexcept
{
    WriteActionDiff(aWriter, acAction, ActionEvent{});
}

void ReadValue(Wire::Buffer::Reader& aReader, ActionEvent& aAction) noexcept
{
    aAction = ActionEvent{};
    ReadActionDiff(aReader, aAction);
}
