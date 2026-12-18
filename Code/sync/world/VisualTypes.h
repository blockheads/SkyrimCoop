#pragma once
#include <Values/WorldVisual.h>
#include <core/ActorTypes.h>
#include <optional>

namespace Coop
{
// Local handles never cross the wire. Only the host turns these into lives and births.
struct VisualCue
{
    uint32_t target{}, facing{}, form{};
    float lifetime{}, age{};
    bool stop{}, finished{}, camera{}, rotate{};
    bool clear{}; // Game.ClearTempEffects (41398): every temp effect, no target
    std::optional<ActorLife> viewer;
    std::string subgraph;
};

struct VisualAnchor
{
    uint32_t form{};
    bool character{};
    ActorLife copy{};
};

struct VisualAddress
{
    ActorLife copy{};
    bool player{};
    uint32_t form{}, handle{};
    bool operator==(const VisualAddress&) const = default;
};

struct Showing
{
    WorldVisual visual;
    uint64_t since{};
    bool shown{};
    uint64_t model{}, retry{};
};
} // namespace Coop
