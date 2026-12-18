#pragma once
#include <scripts/ScriptTypes.h>

namespace Coop
{
struct Judgement
{
    uint16_t function{};
    bool runOnCharacter{};
    std::optional<float> value;
};

// Which of a condition's two references Skyrim's player replaces.
struct PlayerSwap
{
    bool subject{}, target{};
    bool operator==(const PlayerSwap&) const = default;
};

struct DirectTest
{
    uint16_t function{};
    bool onPlayer{}, onCharacter{}, playerBase{};
    uint32_t argument{};
    WatchedItem watch;
    [[nodiscard]] static bool Shared(uint16_t aFunction);
    // Skyrim's player stands in for another player's character as a shared read's subject or target.
    [[nodiscard]] static PlayerSwap PlayerStandsIn(uint16_t aFunction, bool aLocalCharacter, bool aSubject,
                                                   bool aTarget);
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
    [[nodiscard]] float Bribe(float aMorality, float aMoralityMult, float aNpcMult, float aSpeechMult,
                              float aCurve, float aScale) const;
    [[nodiscard]] static int32_t Cost(float aAmount);
};
} // namespace Coop
