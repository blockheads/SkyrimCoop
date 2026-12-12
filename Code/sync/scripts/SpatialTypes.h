#pragma once
#include <Values/Sight.h>
#include <cstddef>
#include <scripts/ScriptTypes.h>

namespace Coop
{
enum class SpatialTest : uint8_t
{
    None,
    Distance,
    Sight,
    Place
};

struct SpatialQuestion
{
    SpatialTest test{};
    bool firstReference{}, secondReference{};
    [[nodiscard]] static SpatialQuestion Condition(uint16_t aFunction);
    [[nodiscard]] static bool Solo(const ScriptView& aView);
    [[nodiscard]] static bool Party(const ScriptCause& aCause);
    [[nodiscard]] static const ScriptMember* Player(const ScriptView& aView, uint32_t aForm);
    [[nodiscard]] static bool Includes(const ScriptMember& aPlayer, ActorLife aOnly);
    [[nodiscard]] static std::optional<ScriptCause> Event(const ScriptView& aView, uint32_t aLocalHandle,
                                                         std::span<const uint32_t> aReferences);
};

struct ScriptQuestion
{
    SpatialTest test{};
    bool subject{};
    ActorLife only{};
    [[nodiscard]] static bool Recognizes(NativeTask aTask);
    [[nodiscard]] static ScriptQuestion Ask(const ScriptView& aView, const ScriptCause& aCause, NativeTask aTask,
                                             uint32_t aSelf, uint32_t aOther);
    [[nodiscard]] static ActorLife Registration(const ScriptView& aView, uint64_t aOwner);
};

// A form-valued getter can return only one place. Prefer a named match, then the nearest comparable body.
struct PlaceChoice
{
    bool chosen{}, named{};
    float distance{};
    [[nodiscard]] bool Prefer(bool aNamed, float aDistance);
};

// One raw number for Skyrim to compare after the last eligible character.
struct SpatialAnswer
{
    explicit SpatialAnswer(SpatialTest aTest);
    void Include(double aReading);
    [[nodiscard]] bool Complete() const;
    SpatialTest test;
    double value{};
};

struct SightQuestion
{
    SightTarget target;
    ActorLife only{};
    [[nodiscard]] static SightTarget Target(const ScriptView& aView, uint32_t aForm);
    [[nodiscard]] bool Current(const ScriptView& aView) const;
    [[nodiscard]] bool Asks(const ScriptMember& aMember) const;
};

struct SightAnswer
{
    bool seen{}, waiting{};
    void Include(std::optional<bool> aReading);
    [[nodiscard]] std::optional<bool> Result() const;
};

struct ConditionKey
{
    uintptr_t head{}, package{}, context{};
    uint32_t subject{}, target{}, quest{}, event{};
    ActorLife character{};
    bool operator==(const ConditionKey&) const = default;
};

struct ConditionStep
{
    uintptr_t item{};
    bool passed{}, flag{};
};

// Only actual calls from the native list walk are recorded. Skyrim still chooses the next item.
struct ConditionPass
{
    std::vector<ConditionStep> prefix;
    std::size_t next{};
    bool waiting{};
    [[nodiscard]] std::optional<bool> Replay(uintptr_t aItem, bool& aFlag);
    bool Record(uintptr_t aItem, bool aPassed, bool aFlag);
};
} // namespace Coop
