#pragma once
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
struct Appearance
{
    uint32_t base{};
    uint32_t race{};
    std::string name;
    bool female{};
    float weight{};
    std::string face;
    std::vector<uint32_t> tints;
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

struct Hands
{
    ItemId left{};
    ItemId right{};
    bool both{};
    uint32_t leftSpell{};
    uint32_t rightSpell{};
    template <class T> void Fields(T& a) noexcept
    {
        a(left, right, both, leftSpell, rightSpell);
    }
    bool operator==(const Hands&) const = default;
};

struct Gaze
{
    std::optional<ActorLife> target;
    float yaw{};
    float pitch{};
    template <class T> void Fields(T& a) noexcept
    {
        a(target, yaw, pitch);
    }
    bool operator==(const Gaze&) const = default;
};

struct ActorCondition
{
    uint32_t level{};
    float health{};
    float magicka{};
    float stamina{};
    float alpha{1};
    bool drawn{};
    bool sneaking{};
    bool seated{};
    bool blocking{};
    bool dead{};
    Gaze gaze;
    template <class T> void Fields(T& a) noexcept
    {
        a(level, health, magicka, stamina, alpha, drawn, sneaking, seated, blocking, dead, gaze);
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
