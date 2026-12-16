#pragma once
#include <Values/BodyMotion.h>
#include <map>
#include <set>
#include <span>

namespace Coop
{
struct PileMember
{
    uint64_t stillSince{};
    uint64_t touched{};
    std::span<const BodyId> contacts;
};

// Only the current writer's unheld bodies are candidates. A contact in
// either direction joins them for this step, even across several links.
[[nodiscard]] std::set<BodyId> ReadyPiles(const std::map<BodyId, PileMember>& aMembers, uint64_t aNow);
} // namespace Coop
