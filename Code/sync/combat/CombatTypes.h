#pragma once
#include <Values/Fight.h>
#include <map>
#include <span>

namespace Coop
{
enum class CombatSide : uint8_t
{
    World,
    Here,
    OtherPlayer,
    Npc,
    NpcCopy,
    UnboundCopy // Registered with the engine before the first combat publication.
};
enum class HitRoute : uint8_t
{
    Native,
    Relay,
    Ignore
};
struct Harm
{
    ActorLife player;
    float amount{};
    uint64_t tick{};
    bool operator==(const Harm&) const = default;
};
struct Enemy
{
    ActorLife npc;
    std::vector<Harm> injuries;
    bool hostile{};
    ActorLife angeredBy;
    uint64_t angerUntil{};
    bool operator==(const Enemy&) const = default;
};
using Opponents = std::map<SubjectId, Enemy>;

struct Candidate
{
    ActorLife player;
    float distance{};
    bool known{};
    bool lost{};
    float detection{};
    float stealth{};
    bool invisible{};
    bool sneaking{};
    bool visible{};
};
enum class HitReaction : uint8_t
{
    None,
    Native,
    Anger
};
enum class HitResult : uint8_t
{
    Unavailable,
    Refused,
    Applied
};

struct CombatLosses
{
    uint32_t strikes{};
    uint32_t groups{};
    uint32_t credits{};
};

struct FriendlyHits
{
    uint64_t last{};
    uint32_t count{};
};

enum class GroupStep : uint8_t
{
    Keep,
    Stop,
    Join,
    Start,
    Empty
};
} // namespace Coop
