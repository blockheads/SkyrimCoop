#pragma once
#include <Values/Sorcery.h>
#include <copy/CopyTypes.h>
#include <map>
#include <span>
#include <variant>

namespace Coop
{
enum class SpellSide : uint8_t
{
    World,
    Player,
    OtherPlayer,
    Npc,
    NpcCopy,
    Hidden
};
enum class ControlEffect : uint8_t
{
    None,
    Mind,
    Command
};
struct LandingFacts
{
    SpellSide from{};
    SpellSide to{};
    bool same{};
    bool guest{};
    bool privateEffect{};
    bool together{};
    LandingKind kind{};
    bool direct{};
};
enum class SpellLandingStep : uint8_t
{
    Native,
    Ignore,
    AskOwner,
    ShareSuccess
};
enum class ShotStep : uint8_t
{
    Native,
    Suppress,
    Visual,
    Send
};
struct CasterArguments
{
    uint16_t function{};
    bool aliases{}, package{};
    [[nodiscard]] bool SubstitutePlayer() const;
    [[nodiscard]] bool ReadsBase() const;
    [[nodiscard]] bool UseSingleton(bool aPlayerBase) const;
};
struct ImmediateCast
{
    bool channel{}, current{};
    [[nodiscard]] bool ReadDelivery() const;
    [[nodiscard]] bool Finish(bool aLocation) const;
};

enum class CastingStep : uint8_t
{
    None,
    Once,
    Hold
};
struct CastFacts
{
    bool concentration{}, ward{}, invisible{}, personal{};
};
// Night eye, detect life and the keyword 0xad7c6 change only the caster's own view.
struct PrivacyFacts
{
    bool nightEye{}, detectLife{}, sightKeyword{};
};
struct EffectQuery
{
    std::optional<uint32_t> spell;
    uint32_t effect{};
    std::span<const uint32_t> withKeyword; // Held effects that carry the keyword asked about.
};
struct HeldAnswer
{
    bool found{};
    uint32_t spell{}; // A keyword query also names the spell.
};
struct TrainingChanges
{
    bool skills{}, perks{}, spells{}, shouts{};
    [[nodiscard]] static TrainingChanges All()
    {
        return {true, true, true, true};
    }
    [[nodiscard]] bool Any() const
    {
        return skills || perks || spells || shouts;
    }
};
struct LandingCounts
{
    uint64_t unsupported{}; // sender
    uint64_t rejected{};    // host
    uint64_t stale{}, expired{}, refused{}, applied{}; // target owner
    uint64_t trained{}, skippedPerks{};
};
enum class SpellResult : uint8_t
{
    Missing,
    Refused,
    Applied,
    Attacked
};
// Read immediately before the native add.
struct LandingTarget
{
    LandingKind kind{};
    ActorMode mode{};
    bool present{}, dead{}, protect{}, here{};
    bool byObject{}, object{};
    bool caster{}, casterDead{};
    SpellSide from{};
    bool together{}, trained{};

    [[nodiscard]] bool MatchesLife() const;
    [[nodiscard]] bool ReadSource() const;
    [[nodiscard]] bool RemoteCaster() const;
    [[nodiscard]] bool ReadTraining() const;
};
enum class LandingCheck : uint8_t
{
    Ready,
    Wait,
    Refuse
};
struct HealFacts
{
    float applied{}, scale{}, seconds{};
    bool health{}, here{}, hostile{}, concentration{};
    bool shared{}; // The same spell form exists on every game.
    SpellSide caster{};
};
struct PracticeFacts
{
    bool alive{}, hostile{}, healing{}, byEffect{}, restoration{};
    float amount{}, share{};
};
using MagicEvent = std::variant<HandCast, SpellFlight, SpellLanding, EffectBurst, HealUse>;
using SpellBook = std::map<SubjectId, AuraState>;
using SpellHand = std::pair<SubjectId, uint8_t>;
} // namespace Coop
