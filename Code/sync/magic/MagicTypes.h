#pragma once
#include <Values/Sorcery.h>
#include <map>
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
using MagicEvent = std::variant<HandCast, SpellFlight, SpellLanding, EffectBurst, HealUse>;
using SpellBook = std::map<SubjectId, AuraState>;
using SpellHand = std::pair<SubjectId, uint8_t>;
} // namespace Coop
