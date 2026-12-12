#pragma once
#include <Values/ActorMotion.h>
#include <Values/Identity.h>
#include <Values/StackKey.h>
#include <Values/Tints.h>
#include <Values/WorldObject.h>
#include <Wire/Archive.h>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
// A player's editable face, without engine pointers or serialized save records.
struct Face
{
    std::vector<uint32_t> parts;
    std::array<float, 19> sliders{};
    std::array<uint32_t, 4> presets{};
    std::array<uint8_t, 3> skin{};
    uint32_t hairColor{};
    uint32_t texture{};
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::List(parts, 64), sliders, presets, skin, hairColor, texture);
    }
    bool operator==(const Face&) const = default;
};

struct Appearance
{
    uint32_t base{};
    uint32_t race{};
    std::string name;
    bool female{};
    float weight{};
    Face face;
    std::vector<Tints::Entry> tints;
    template <class T> void Fields(T& a) noexcept
    {
        a(base, race, name, female, weight, face, Wire::List(tints, 256));
    }
    bool operator==(const Appearance&) const = default;
};

struct Garment
{
    ItemId item{};
    uint32_t count{};
    bool worn{};
    template <class T> void Fields(T& a) noexcept
    {
        a(item, count, worn);
    }
    bool operator==(const Garment&) const = default;
};

struct WeaponPoison
{
    ItemId base{};
    uint32_t count{};
    std::optional<Mixture> mixture;

    [[nodiscard]] StackKey Item() const
    {
        StackKey item{base};
        item.mixture = mixture;
        return item;
    }
    [[nodiscard]] bool WellFormed() const
    {
        return count && (base < ItemId{0xff000000} || base == kBrewed) &&
               (!mixture || mixture->poison) && Item().WellFormed();
    }
    template <class T> void Fields(T& a) noexcept
    {
        a(base, count, mixture);
    }
    bool operator==(const WeaponPoison&) const = default;
};

struct Hands
{
    ItemId left{};
    ItemId right{};
    bool both{};
    uint32_t leftSpell{};
    uint32_t rightSpell{};
    uint32_t voice{};
    std::optional<WeaponPoison> leftPoison, rightPoison;
    template <class T> void Fields(T& a) noexcept
    {
        a(left, right, both, leftSpell, rightSpell, voice, leftPoison, rightPoison);
    }
    bool operator==(const Hands&) const = default;
};

struct Gaze
{
    std::optional<ActorLife> target;
    uint32_t marker{}; // Only a placed non-actor reference.
    uint8_t slot{};
    bool aiming{};
    template <class T> void Fields(T& a) noexcept
    {
        a(target, marker, slot, aiming);
    }
    bool operator==(const Gaze&) const = default;
};

struct ActorPool
{
    float permanent{};
    float temporary{};
    float current{};
    template <class T> void Fields(T& a) noexcept
    {
        a(permanent, temporary, current);
    }
    bool operator==(const ActorPool&) const = default;
};

struct Attribute
{
    // The three modifiers are deltas, including damage. None is a running total.
    float base{}, permanent{}, temporary{}, damage{};
    [[nodiscard]] float Current() const { return base + (permanent + temporary + damage); }
    [[nodiscard]] bool Finite() const
    {
        return std::isfinite(base + permanent) && std::isfinite(Current());
    }
    template <class T> void Fields(T& a) noexcept
    {
        a(base, permanent, temporary, damage);
    }
    bool operator==(const Attribute&) const = default;
};

inline constexpr std::size_t kAttributeCount = 164;
using Attributes = std::map<uint8_t, Attribute>;
struct AttributeChanges
{
    ActorLife body;
    Attributes values;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, Wire::List(values, kAttributeCount));
    }
    bool operator==(const AttributeChanges&) const = default;
};

struct FactionRank
{
    uint32_t faction{};
    int8_t rank{};
    template <class T> void Fields(T& a) noexcept
    {
        a(faction, rank);
    }
    bool operator==(const FactionRank&) const = default;
};

struct ActorFactions
{
    ActorLife body;
    // An empty list explicitly leaves every faction.
    std::vector<FactionRank> ranks;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, Wire::List(ranks, 1024));
    }
    bool operator==(const ActorFactions&) const = default;
};

// Capsule collision travels with motion. The biped and its graph can change while standing still.
struct BipedState
{
    uint8_t layer{};
    bool graphsStep{true};
    bool operator==(const BipedState&) const = default;
};

struct ActorCondition
{
    uint32_t level{};
    ActorPool health;
    ActorPool magicka;
    ActorPool stamina;
    float alpha{1};
    bool drawn{};
    bool sneaking{};
    bool seated{};
    bool blocking{};
    bool dead{};
    Gaze gaze;
    // Missing for non-mounts and private owners. Zero explicitly clears a previous owner.
    std::optional<uint32_t> mountOwner;
    bool raised{};
    uint8_t down{}; // Only essential down (7) and bleedout (8) travel here.
    uint32_t scene{}, package{};
    BipedState biped;
    ObjectId furniture;
    template <class T> void Fields(T& a) noexcept
    {
        a(level, health, magicka, stamina, alpha, drawn, sneaking, seated, blocking, dead, gaze, mountOwner,
          raised, down, scene, package, biped.layer, biped.graphsStep);
        if (seated)
            a(furniture);
    }
    bool operator==(const ActorCondition&) const = default;
};

struct ActorReport
{
    ActorLife body{};
    Appearance looks;
    std::vector<Garment> inventory;
    Hands hands;
    ActorCondition state;
    template <class T> void Fields(T& a) noexcept
    {
        a(body, looks, Wire::List(inventory, 4096), hands, state);
    }
    bool operator==(const ActorReport&) const = default;
};

// Only the host can retire an NPC. A vanished handle has neither an observed
// disable nor a known destination. Never turn it into a deletion on a guest.
struct NpcDeparture
{
    bool disabled{};
    std::optional<Location> place; // A placed quest alias can still be an objective after retirement.
    template <class T> void Fields(T& a) noexcept
    {
        a(disabled, place);
    }
    bool operator==(const NpcDeparture&) const = default;
};

struct ActorRetirement : ActorLife
{
    NpcDeparture departure;
    template <class T> void Fields(T& a) noexcept
    {
        a(actor, life, departure);
    }
    bool operator==(const ActorRetirement&) const = default;
};

struct ActorRecord
{
    PlayerId owner{};
    bool player{};
    ActorReport actor;
    template <class T> void Fields(T& a) noexcept
    {
        a(owner, player, actor);
    }
    bool operator==(const ActorRecord&) const = default;
};
} // namespace Coop
