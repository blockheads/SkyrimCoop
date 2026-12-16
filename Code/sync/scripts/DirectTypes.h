#pragma once
#include <scripts/SpatialTypes.h>

namespace Coop
{
enum class ConditionProbe : uint8_t { Original, Story, Evaluate };
enum class ConditionRoute : uint8_t { Original, Fail, Spatial, Character };
enum class ConditionSubject : uint8_t { Topic, Player, Copy };
struct ConditionPlan
{
    ScriptCause cause;
    bool package{};
    ConditionRoute route{};
    const ScriptMember* member{};
    ConditionSubject subject{};
    [[nodiscard]] bool Bound(PlayerId aLocal, bool aPlayer, bool aActor, std::optional<ActorKey> aKey) const;
};

struct ConditionInput
{
    uint16_t function{};
    bool global{}, line{}, event{}, package{};
    const ScriptCause* script{};
    [[nodiscard]] bool Counter() const;
    [[nodiscard]] bool Inspect(SpatialTest aTest) const;
    [[nodiscard]] ConditionProbe Probe(const ScriptView& aView) const;
    [[nodiscard]] ConditionPlan Direct(const ScriptView& aView, SpatialTest aTest, std::optional<ScriptCause> aLine,
                                       std::optional<ScriptCause> aEvent) const;
};

struct CounterGlobal
{
    uint32_t form{};
    bool constant{}, deleted{}, temporary{}, calendar{};
    [[nodiscard]] std::optional<float> Read(const ScriptView& aView, const ScriptCause& aCause,
                                             std::optional<ActorKey> aPackage) const;
    [[nodiscard]] static std::optional<float> Personal(std::optional<float> aValue, bool aPointPool);
};

struct Judgement
{
    uint16_t function{};
    bool runOnCharacter{};
    std::optional<float> value;
};

struct DirectTest
{
    uint16_t function{};
    bool onPlayer{}, onCharacter{}, playerBase{};
    uint32_t argument{};
    WatchedItem watch;
    [[nodiscard]] static bool Shared(uint16_t aFunction);
    [[nodiscard]] std::optional<float> Bribe(const ScriptView& aView, const ScriptCause& aCause, int32_t aPrice) const;
    [[nodiscard]] Judgement Redirect() const;
    [[nodiscard]] Judgement Judge(const ScriptView& aView, const ScriptCause& aCause) const;
    [[nodiscard]] static std::optional<float> Counter(const ScriptView& aView, const ScriptCause& aCause,
                                                       uint32_t aForm, ActorLife aPackage = {});
    [[nodiscard]] static bool CanPay(const ScriptView& aView, uint32_t aBounty);
    [[nodiscard]] static bool Passes(float aValue, uint8_t aOp, float aComparison);
};

struct SpeechCheck
{
    float speech{}, level{}, npcSpeech{}, npcLevel{};
    [[nodiscard]] float Strength(float aCurve) const;
    [[nodiscard]] float Intimidate(float aStrength, size_t aConfidence, const std::array<float, 5>& aFactors) const;
    [[nodiscard]] float Bribe(float aMorality, float aMoralityMult, float aNpcMult, float aSpeechMult,
                              float aCurve, float aScale) const;
    [[nodiscard]] static int32_t Cost(float aAmount);
};
} // namespace Coop
