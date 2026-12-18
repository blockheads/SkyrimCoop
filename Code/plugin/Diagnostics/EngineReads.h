#pragma once

#include <array>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <vector>

struct Actor;

namespace Diagnostics
{
struct Visual
{
    uint32_t target{}, aim{}, form{};
    bool shader{}, finished{}, camera{}, attached{}, loaded{}, inScene{}, hidden{};
    std::array<float, 3> position{};
    uint32_t cell{};
    float age{}, lifetime{};
};

// Target and aim are handles. Resolve them only after releasing the effects lock.
[[nodiscard]] std::vector<Visual> Visuals(bool aPlayingOnly = false);

enum class ActorRead;
struct Attention
{
    uint32_t scene{}, package{}, packageTarget{}, follow{}, furniture{}, combatTarget{};
    std::array<uint32_t, 6> slots{};
    const char* shut{"no process"};
    bool alternates{};
};
[[nodiscard]] Attention ReadAttention(Actor& aActor, ActorRead aRead);
[[nodiscard]] bool HasPackageData(const Actor& aActor);
[[nodiscard]] nlohmann::json BodyPose(Actor& aActor);
[[nodiscard]] nlohmann::json Ragdoll(const Actor& aActor);
} // namespace Diagnostics
