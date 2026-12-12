#pragma once
#include <Values/ActorPresentation.h>
#include <Values/StackKey.h>
#include <Wire/Archive.h>
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace Coop
{
struct HandCast
{
    ActorLife caster;
    uint32_t spell{}; // zero ends this hand
    uint8_t hand{};
    bool dual{};
    bool channel{};
    ActorLife target;
    template <class T> void Fields(T& a) noexcept
    {
        a(caster, spell, hand, dual, channel, target);
    }
    bool operator==(const HandCast&) const = default;
};

enum class LandingKind : uint8_t
{
    Ordinary,
    Summon,
    Raise,
    HitSpell // 38766 casts the selected spell through the victim's instant caster
};
enum class RecipeKind : uint8_t
{
    Weapon,
    Armor,
    Potion,
    Poison
};

struct SpellRecipe
{
    RecipeKind kind{};
    std::vector<StackEffect> effects;
    template <class T> void Fields(T& a) noexcept
    {
        a(kind, Wire::List(effects, 256));
    }
    bool operator==(const SpellRecipe&) const = default;
};

struct SpellLanding
{
    ActorLife caster;
    ActorLife target;
    uint32_t spell{};
    uint32_t effect{};
    uint16_t entry{};
    float magnitude{};
    float strength{1.f};
    std::array<float, 3> point{};
    uint8_t hand{};
    bool dual{};
    bool area{};
    LandingKind kind{};
    uint32_t source{}; // static staff, scroll or other source used by resistance checks
    std::optional<SpellRecipe> crafted;
    bool sourceIsSpell{}; // the created form was itself the source
    uint32_t object{}; // placed caster of a host script's direct add, instead of an actor
    template <class T> void Fields(T& a) noexcept
    {
        a(caster, target, spell, effect, entry, magnitude, strength, point, hand, dual, area, kind, source,
          crafted, sourceIsSpell, object);
    }
    bool operator==(const SpellLanding&) const = default;
};

// The recipient observed the fraction used by its effect. Only the caster computes skill experience.
struct HealUse
{
    ActorLife caster, target;
    uint32_t spell{}, effect{};
    uint16_t entry{};
    float scale{};
    uint64_t number{};
    template <class T> void Fields(T& a) noexcept
    {
        a(caster, target, spell, effect, entry, scale, number);
    }
    bool operator==(const HealUse&) const = default;
};

struct SpellFlight
{
    ActorLife shooter;
    uint32_t object{};
    uint32_t projectile{};
    uint32_t cell{};
    uint32_t world{};
    uint32_t weapon{};
    uint32_t ammo{};
    uint32_t spell{};
    std::array<float, 3> origin{};
    std::array<float, 3> angles{};
    uint8_t hand{};
    int32_t area{};
    float power{};
    float scale{};
    bool alwaysHit{}, noDamageOutsideCombat{}, autoAim{}, cone{}, flag1{}, flag2{};
    bool remote{}; // shooter is the blamed actor, origin belongs to the casting object
    bool scripted{}; // guest script launch with no shooter on other games
    template <class T> void Fields(T& a) noexcept
    {
        a(shooter, object, projectile, cell, world, weapon, ammo, spell, origin, angles, hand, area, power, scale,
          alwaysHit, noDamageOutsideCombat, autoAim, cone, flag1, flag2, remote, scripted);
    }
    bool operator==(const SpellFlight&) const = default;
};

inline constexpr uint32_t kUsageMonitor = 0x14b;

struct HeldEffect
{
    uint32_t spell{};
    uint32_t effect{};
    bool dispelled{};
    template <class T> void Fields(T& a) noexcept
    {
        a(spell, effect, dispelled);
    }
    bool operator==(const HeldEffect&) const = default;
};
using PerkRanks = std::map<uint32_t, uint8_t>;
// Character level already travels on ActorCondition. Only players supply training.
struct PlayerTraining
{
    std::array<Attribute, 18> skills{};
    PerkRanks perks;
    std::vector<uint32_t> spells;
    std::vector<uint32_t> shouts;
    template <class T> void Fields(T& a) noexcept
    {
        a(skills, Wire::List(perks, 65535), Wire::List(spells, 65535), Wire::List(shouts, 65535));
    }
    bool operator==(const PlayerTraining&) const = default;
};

struct AuraState
{
    ActorLife body;
    ActorLife commander;
    bool raised{};
    std::vector<HeldEffect> held;
    std::vector<uint32_t> drawn;
    float invisibility{};
    std::optional<PlayerTraining> training;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, commander, raised, Wire::List(held, 256), Wire::List(drawn, 128), invisibility, training);
    }
    bool operator==(const AuraState&) const = default;
};
struct EffectBurst
{
    ActorLife body;
    uint32_t effect{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, effect);
    }
    bool operator==(const EffectBurst&) const = default;
};
} // namespace Coop
