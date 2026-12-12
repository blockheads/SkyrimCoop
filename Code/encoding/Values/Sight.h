#pragma once
#include <Values/Identity.h>

namespace Coop
{
// A tracked actor (including a created actor), or an ordinary placed reference such as a word wall marker.
struct SightTarget
{
    ActorLife body{};
    uint32_t placed{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, placed);
    }
    bool operator==(const SightTarget&) const = default;
};

struct SightCheck
{
    ActionId ticket{};
    ActorLife viewer{};
    SightTarget target;
    template <class T> void Fields(T& a) noexcept
    {
        a(ticket, viewer, target);
    }
    bool operator==(const SightCheck&) const = default;
};

struct SightReport
{
    SightCheck check;
    bool ready{}, sees{};
    template <class T> void Fields(T& a) noexcept
    {
        a(check, ready, sees);
    }
    bool operator==(const SightReport&) const = default;
};
} // namespace Coop
