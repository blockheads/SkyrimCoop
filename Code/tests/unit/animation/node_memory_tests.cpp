#include <Values/NodeMemory.h>
#include <Wire/Serialization.h>

#include <catch2/catch.hpp>

#include <array>
#include <cstddef>
#include <cstring>
#include <memory>
#include <span>

using namespace NodeMemory;

namespace
{
// Laid out as the engine's (hkReferencedObject's 16 bytes first): hkbEventsFromRangeModifierInternalState and
// hkbDampingModifierInternalState (offsets from their hkClassMembers, read in IDA), and one with an array of structs.
struct RangeState
{
    std::array<uint8_t, 16> Header;
    ArrayView WasActive; // 10: hkArray<hkBool>
};
struct alignas(16) DampingState
{
    std::array<uint8_t, 16> Header;
    std::array<float, 4> DampedVector;     // 10
    std::array<float, 4> VecErrorSum;      // 20
    std::array<float, 4> VecPreviousError; // 30
    float DampedValue;                     // 40
    float ErrorSum;                        // 44
    float PreviousError;                   // 48
    void* Pointer;                         // a pointer: left out
};
struct Expression
{
    int8_t Raised;
    std::array<uint8_t, 3> Pad;
    float Value;
};
struct ExpressionsState
{
    std::array<uint8_t, 16> Header;
    ArrayView Expressions; // 10: hkArray<struct>
};

const Class cRange{32, {{0x10, kArray, kBool}}};
const Class cDamping{80,
                     {{0x10, kVector4},
                      {0x20, kVector4},
                      {0x30, kVector4},
                      {0x40, kReal},
                      {0x44, kReal},
                      {0x48, kReal},
                      {offsetof(DampingState, Pointer), kPointer}}};
const Class cExpression{8, {{0, kEnum, kInt8}, {4, kReal}}};
const Class cExpressions{32, {{0x10, kArray, kStruct, 0, &cExpression}}};

// An object's raw memory, as NodeMemory reads and writes the engine's.
template <class T> const uint8_t* Raw(const T& acObject)
{
    return reinterpret_cast<const uint8_t*>(
        &acObject); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): raw layout under test
}
template <class T> uint8_t* Raw(T& aObject)
{
    return reinterpret_cast<uint8_t*>(
        &aObject); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): raw layout under test
}

// What a writer wrote.
std::vector<uint8_t> Written(Wire::Buffer& aBuffer, const Wire::Buffer::Writer& acWriter)
{
    const auto cData = aBuffer.First(acWriter.Size());
    return {cData.begin(), cData.end()};
}

template <class T> std::vector<uint8_t> Bytes(const T& acObject, const Class& acClass)
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Write(writer, Raw(acObject), acClass);
    return Written(buffer, writer);
}

template <class T> bool Apply(const std::vector<uint8_t>& acBytes, T& aObject, const Class& acClass)
{
    Wire::Buffer::Reader reader{std::span<const uint8_t>(acBytes)};
    return Read(reader, Raw(aObject), acClass);
}

// A member's bytes in an object NodeMemory hands to the hooks.
template <class T> T* MemberOf(T* apObject, const Member& acMember)
{
    return apObject + acMember.Offset; // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): the hooks' raw object
}

// hkArrayUtil::_reserve's part, on the heap; nested objects as one int each.
struct TestHooks final : Hooks
{
    std::vector<std::vector<uint8_t>> Blocks;
    std::vector<std::unique_ptr<int32_t>> Nested;
    bool Reserve(ArrayView& aArray, uint32_t aCount, uint32_t aElementSize) override
    {
        Blocks.emplace_back(size_t(aCount) * aElementSize);
        aArray.Data = Blocks.back().data();
        aArray.CapacityAndFlags = int32_t(aCount);
        return true;
    }
    void WriteNested(Wire::Buffer::Writer& aWriter, const uint8_t* acpObject, const Member& acMember) override
    {
        const int32_t* pValue = nullptr;
        std::memcpy(static_cast<void*>(&pValue), MemberOf(acpObject, acMember), sizeof(pValue));
        aWriter.WriteBits(pValue ? 1 : 0, 1);
        if (pValue)
            aWriter.WriteBits(uint32_t(*pValue), 32);
    }
    bool ReadNested(Wire::Buffer::Reader& aReader, uint8_t* apObject, const Member& acMember) override
    {
        uint64_t present = 0, value = 0;
        if (!aReader.ReadBits(present, 1) || (present && !aReader.ReadBits(value, 32)))
            return false;
        const int32_t* pValue = nullptr;
        if (present)
            pValue = Nested.emplace_back(std::make_unique<int32_t>(int32_t(value))).get();
        std::memcpy(MemberOf(apObject, acMember), static_cast<const void*>(&pValue), sizeof(pValue));
        return true;
    }
};

// As hkbStateMachineActiveTransitionInfo: its effect (into its graph), its effect's state info (its own), a state id.
struct Transition
{
    void* Effect;
    int32_t* EffectState;
    int32_t ToStateId;
    std::array<uint8_t, 4> Pad;
};
struct MachineState
{
    std::array<uint8_t, 16> Header;
    ArrayView Transitions;  // 10
    ArrayView Flags;        // 20: hkArray<uint8>
    int32_t CurrentStateId; // 30
};
const Class cTransition{
    24,
    {{0, kPointer, 0, 0, nullptr, Pointer::kSkip}, {8, kPointer, kStruct, 0, nullptr, Pointer::kNested}, {16, kInt32}}};
const Class cMachine{56, {{0x10, kArray, kStruct, 0, &cTransition}, {0x20, kArray, kUint8}, {0x30, kInt32}}};
} // namespace

TEST_CASE("A range modifier's last ranges cross to a copy's node of the same ranges", "[node-memory]")
{
    std::array owner{true, false, true};
    std::array copy{false, true, false};
    const RangeState from{{}, {Raw(owner), 3, 3}};
    RangeState to{{}, {Raw(copy), 3, 3}};
    REQUIRE(Apply(Bytes(from, cRange), to, cRange));
    CHECK((copy[0] && !copy[1] && copy[2]));
    // Another count: a different node, not written.
    std::array<bool, 2> other{};
    RangeState wrong{{}, {Raw(other), 2, 2}};
    CHECK_FALSE(Apply(Bytes(from, cRange), wrong, cRange));
}

TEST_CASE("A damping modifier's values cross exactly; pointers stay the copy's", "[node-memory]")
{
    DampingState from{};
    from.DampedVector[2] = 0.1f;
    from.VecPreviousError[3] = -7.f;
    from.DampedValue = 1.25f;
    from.PreviousError = std::numeric_limits<float>::denorm_min();
    from.Pointer = &from;
    DampingState to{};
    to.Pointer = &to;
    REQUIRE(Apply(Bytes(from, cDamping), to, cDamping));
    CHECK(to.DampedVector[2] == 0.1f);
    CHECK(to.VecPreviousError[3] == -7.f);
    CHECK(to.DampedValue == 1.25f);
    CHECK(to.PreviousError == std::numeric_limits<float>::denorm_min());
    CHECK(to.Pointer == &to);
}

TEST_CASE("An array of structs crosses member by member", "[node-memory]")
{
    std::array<Expression, 2> owner{{{1, {}, 0.5f}, {0, {}, 2.f}}};
    std::array<Expression, 2> copy{};
    const ExpressionsState from{{}, {Raw(owner), 2, 2}};
    ExpressionsState to{{}, {Raw(copy), 2, 2}};
    REQUIRE(Apply(Bytes(from, cExpressions), to, cExpressions));
    CHECK(copy[0].Raised == 1);
    CHECK(copy[1].Value == 2.f);
    // Truncated bytes: refused.
    auto bytes = Bytes(from, cExpressions);
    bytes.pop_back();
    CHECK_FALSE(Apply(bytes, to, cExpressions));
}

TEST_CASE("A state holding a pointer it cannot carry is not carried", "[node-memory]")
{
    CHECK_FALSE(HasPointers(cRange));
    CHECK_FALSE(HasPointers(cExpressions));
    const Class cTransition{16, {{0, kInt32}, {8, kPointer}}};
    const Class cMachine{104, {{0x10, kArray, kStruct, 0, &cTransition}, {0x50, kReal}}};
    CHECK(HasPointers(cMachine));
    CHECK(HasPointers(cDamping)); // its pointer member, here
    // A running transition's: its effect remade by the restore, its effect's state carried.
    const Class cKnown{
        16, {{0, kPointer, 0, 0, nullptr, Pointer::kSkip}, {8, kPointer, kStruct, 0, nullptr, Pointer::kNested}}};
    CHECK_FALSE(HasPointers(Class{104, {{0x10, kArray, kStruct, 0, &cKnown}}}));
}

TEST_CASE(
    "A new state's empty arrays are sized for its owner's; its transitions' effect states cross through the hooks",
    "[node-memory]")
{
    int32_t effectState = 7;
    int ownerEffect = 0;
    std::array<Transition, 2> transitions{{{&ownerEffect, &effectState, 3, {}}, {&ownerEffect, nullptr, 5, {}}}};
    std::array<uint8_t, 3> flags{1, 0, 2};
    MachineState owner{{}, {Raw(transitions), 2, 2}, {flags.data(), 3, 3}, 5};
    TestHooks hooks;
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Write(writer, Raw(owner), cMachine, &hooks);
    const std::vector<uint8_t> cBytes = Written(buffer, writer);

    MachineState copy{{}, {nullptr, 0, int32_t(0x80000000)}, {nullptr, 0, int32_t(0x80000000)}, 0};
    Wire::Buffer::Reader reader{std::span<const uint8_t>(cBytes)};
    REQUIRE(Read(reader, Raw(copy), cMachine, &hooks));
    REQUIRE(copy.Transitions.Size == 2);
    std::array<Transition, 2> copied{};
    std::memcpy(static_cast<void*>(copied.data()), copy.Transitions.Data, sizeof(copied));
    CHECK(copied[0].Effect == nullptr); // the restore makes its own
    REQUIRE(copied[0].EffectState);
    CHECK(*copied[0].EffectState == 7);
    CHECK(copied[1].EffectState == nullptr);
    CHECK(copied[1].ToStateId == 5);
    REQUIRE(copy.Flags.Size == 3);
    CHECK(std::span(copy.Flags.Data, 3)[2] == 2);
    CHECK(copy.CurrentStateId == 5);

    // Without the hooks, another count does not fit.
    MachineState unsized{{}, {nullptr, 0, int32_t(0x80000000)}, {nullptr, 0, int32_t(0x80000000)}, 0};
    Wire::Buffer::Reader again{std::span<const uint8_t>(cBytes)};
    CHECK_FALSE(Read(again, Raw(unsized), cMachine));
}

TEST_CASE("An array longer than any state's is refused before its storage is asked for", "[node-memory]")
{
    // A few bytes naming a million elements: no Reserve, so a guest's point cannot make a game allocate for it.
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Serialization::WriteVarInt(writer, 1u << 20);
    const std::vector<uint8_t> cBytes = Written(buffer, writer);
    TestHooks hooks;
    MachineState copy{{}, {nullptr, 0, int32_t(0x80000000)}, {nullptr, 0, int32_t(0x80000000)}, 0};
    Wire::Buffer::Reader reader{std::span<const uint8_t>(cBytes)};
    CHECK_FALSE(Read(reader, Raw(copy), cMachine, &hooks));
    CHECK(hooks.Blocks.empty());
}

TEST_CASE("A pose matcher's active child count stays its activation's, not its owner's", "[node-memory]")
{
    // hkbBlenderGenerator's plain members and the names in hkbBlenderGeneratorInternalState (offsets read in IDA).
    // A pose matcher's own state leaves them out. Two children over a node list of one read a null pose (60039).
    struct Blender
    {
        std::array<uint8_t, 0x4C> Node;
        float BlendParameter; // 4C
        std::array<uint8_t, 0x90 - 0x50> Children;
        float EndIntervalWeight;   // 90
        int32_t NumActiveChildren; // 94
    };
    const std::array<NamedMember, 4> cDeclared{
        {{"blendParameter", {offsetof(Blender, BlendParameter), kReal}},
         {"children", {0x60, kArray, kPointer}},
         {"endIntervalWeight", {offsetof(Blender, EndIntervalWeight), kReal}},
         {"numActiveChildren", {offsetof(Blender, NumActiveChildren), kInt32}}}};
    constexpr std::array<std::string_view, 4> cState{"childrenInternalStates", "sortedChildren", "endIntervalWeight",
                                                     "numActiveChildren"};
    const Class cBlender{sizeof(Blender), RuntimeMembers(cDeclared, cState)};
    const Blender owner{{}, 0.5f, {}, 0.25f, 2};
    Blender copy{{}, 0.f, {}, 1.f, 1};
    REQUIRE(Apply(Bytes(owner, cBlender), copy, cBlender));
    CHECK(copy.BlendParameter == 0.5f);
    CHECK(copy.NumActiveChildren == 1);
    CHECK(copy.EndIntervalWeight == 1.f);
}

TEST_CASE("A node without an internal state carries its runtime members, pointers left out", "[node-memory]")
{
    const Class cPlain{4, {{0, kReal}}};
    const Class cPointing{8, {{0, kPointer}}};
    const std::array<NamedMember, 5> cDeclared{{{"secondsElapsed", {0x58, kReal}},
                                                {"mode", {0x5C, kEnum, kInt8}},
                                                {"target", {0x60, kPointer}},
                                                {"time", {0x68, kStruct, 0, 0, &cPlain}},
                                                {"link", {0x70, kStruct, 0, 0, &cPointing}}}};
    const auto cMembers = RuntimeMembers(cDeclared, {});
    REQUIRE(cMembers.size() == 3);
    CHECK(cMembers[0].Offset == 0x58);
    CHECK(cMembers[1].Offset == 0x5C);
    CHECK(cMembers[2].Offset == 0x68);
}
