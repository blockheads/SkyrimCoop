#pragma once
#include <Values/ActorMotion.h>
#include <optional>
#include <string>

namespace Coop
{
struct SelectedPair
{
    uint32_t type{};
    uint32_t action{};
    uint32_t idle{};
    uint32_t random{};
    std::string lead;
    std::string partner;
    template <class T> void Fields(T& a) noexcept
    {
        a(type, action, idle, random, lead, partner);
    }
    bool operator==(const SelectedPair&) const = default;
};

struct Attack
{
    ActorLife attacker;
    ActorLife victim;
    uint64_t swing{};
    SelectedPair selection;
    template <class T> void Fields(T& a) noexcept
    {
        a(attacker, victim, swing, selection);
    }
    bool operator==(const Attack&) const = default;
};

struct PairLayout
{
    Location lead;
    Location partner;
    uint64_t tick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(lead, partner, tick);
    }
    bool operator==(const PairLayout&) const = default;
};

enum class PairPhase : uint8_t
{
    Starting,
    Playing,
    Finishing,
    Retired
};
struct Pair
{
    ActionId id{};
    PlayerId starter{};
    Attack attack;
    PairPhase phase{};
    PairLayout layout;
    template <class T> void Fields(T& a) noexcept
    {
        a(id, starter, attack, phase, layout);
    }
    bool operator==(const Pair&) const = default;
};

struct PairStep
{
    ActionId pair{};
    ActorLife attacker;
    ActorLife victim;
    uint64_t swing{};
    PairPhase phase{};
    PairLayout layout;
    template <class T> void Fields(T& a) noexcept
    {
        a(pair, attacker, victim, swing, phase);
        if (phase == PairPhase::Playing)
            a(layout);
    }
    bool operator==(const PairStep&) const = default;
};

struct Blow
{
    ActionId pair{};
    ActorLife attacker;
    ActorLife victim;
    ActorSample fall;
    template <class T> void Fields(T& a) noexcept
    {
        a(pair, attacker, victim, fall);
    }
    bool operator==(const Blow&) const = default;
};

struct Fatality
{
    Blow blow;
    PlayerId writer{};
    std::optional<PlayerId> reward;
    template <class T> void Fields(T& a) noexcept
    {
        a(blow, writer, reward);
    }
    bool operator==(const Fatality&) const = default;
};

struct BodyDrag
{
    ActorLife body;
    ActorLife dragger;
    ActionId seen{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, dragger, seen);
    }
    bool operator==(const BodyDrag&) const = default;
};
} // namespace Coop
