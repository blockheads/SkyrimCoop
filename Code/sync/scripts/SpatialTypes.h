#pragma once
#include <Values/Sight.h>
#include <compare>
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

// A new life for either actor gets its own subscription.
struct SightKey
{
    SightKey(ActorLife aViewer, SightTarget aTarget)
        : viewer(aViewer.actor), life(aViewer.life), target(aTarget.body.actor), targetLife(aTarget.body.life),
          placed(aTarget.placed)
    {
    }
    SubjectId viewer;
    LifeId life;
    SubjectId target;
    LifeId targetLife;
    uint32_t placed;
    auto operator<=>(const SightKey&) const = default;
};

struct SightWatch
{
    SightCheck check;
    std::optional<bool> last;
    uint64_t renewed{};
    std::optional<uint64_t> sampled;
    [[nodiscard]] bool Sample(uint64_t aNow) const;
    [[nodiscard]] std::optional<SightReport> Changed(uint64_t aNow, std::optional<bool> aReading);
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


struct SightCamera
{
    PlayerId player{};
    SightCheck check;
    std::optional<bool> answer;
    uint64_t sent{};
    std::optional<uint64_t> used;
};

struct SightPending
{
    WaitingStack stack;
    SightQuestion question;
    std::optional<uint64_t> since;
};

enum class PlaceRecord : uint8_t { Done, WorldSpace, Cell, Location };
struct PlaceSearch
{
    NativeTask task{};
    [[nodiscard]] PlaceRecord Argument(bool aFound) const;
    [[nodiscard]] static bool Source(const ScriptView& aView, bool aFound, uint32_t aSelf);
};

enum class SightRoute : uint8_t { Guest, Original, Party, Camera };
struct SightPoll
{
    SightRoute route{};
    SightQuestion question;
    std::optional<ActorKey> copy;
    bool sample{};
    [[nodiscard]] static std::optional<ActorKey> Registration(const ScriptView& aView, uint32_t aViewer);
    [[nodiscard]] static SightPoll Check(const ScriptView& aView, uint64_t aOwner, uint32_t aViewer, uint32_t aTarget);
};

struct SightTransition
{
    bool sees{}, used{};
    std::optional<uint32_t> temporary;
    [[nodiscard]] static SightTransition Decide(std::optional<bool> aAnswer, uint32_t aPrevious);
};

struct SightCondition
{
    bool passed{}, hold{};
    [[nodiscard]] static SightCondition List(bool aPassed, bool aWaiting, bool aStart);
    [[nodiscard]] static bool Phase(bool aPassed, bool aWaiting);
};

struct SightPost
{
    bool pending{};
    std::optional<bool> answer;
    [[nodiscard]] static SightPost Finish(bool aWaiting, std::optional<ScriptPost> aPost);
};
} // namespace Coop
