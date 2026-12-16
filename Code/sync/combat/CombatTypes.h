#pragma once
#include <Values/Fight.h>
#include <copy/CopyTypes.h>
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
struct ContactSample
{
    bool victim{}, hitter{};
    uint32_t source{}, projectile{};
    uint8_t flags{};

    [[nodiscard]] std::optional<WeaponContact> Evidence(HitRoute aRoute, bool aRecorded) const;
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
    bool dead{};
    bool unavailable{}; // No model, or Skyrim's own target check refuses it.
};
// What Skyrim's selector was doing when it chose a target.
struct Retarget
{
    ActorLife npc;
    CombatSide side{};
    CombatSide chosen{};
    bool dead{};
    bool inScene{};
    bool attacking{};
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
enum class GroupWork : uint8_t
{
    Done,
    Fill
};
struct GroupHolder
{
    ActorLife body;
    uint64_t group{};
    bool native{}; // Skyrim still lists this actor in a group.
};

enum class CombatStep : uint8_t
{
    Native,
    Search, // Skip the fight and keep the detection pass that follows it.
    Skip
};
struct AttackQuery
{
    bool allowed{};
    uint8_t flags{};
};

enum class DamageStep : uint8_t
{
    Native,
    Block,
    Relay
};
struct DamageFacts
{
    HitRoute route{};
    ActorMode mode{};
    bool playing{};
    bool effect{}; // An active effect that AddTarget already judged.
    bool protect{};
    bool killMove{};
    bool invulnerable{};
};
struct StrikeTarget
{
    ActorMode mode{};
    bool current{}; // Both actors still belong to the published world.
    bool dead{};
    bool protect{};
    bool killMove{};
    bool invulnerable{};
    bool god{};
    bool together{};
};
enum class KillNotice : uint8_t
{
    Native,
    Suppress,
    Report
};

struct ToleranceFacts
{
    int32_t relation{}; // FIGHT_REACTION. 2 is an ally, 3 a friend.
    bool commanded{};   // The attacker commands the victim.
    bool forgiving{};   // Form flag 0x100000 ignores friendly hits.
    bool fighting{};
};
enum class ToleranceSource : uint8_t
{
    None,
    Fixed,
    FriendFighting,
    Friend,
    AllyFighting,
    Ally
};
struct HitTolerance
{
    ToleranceSource source{};
    int32_t hits{};
};

struct HealthMeter
{
    ActorLife body;
    float before{};
    uint64_t until{};
    bool shown{};
};
} // namespace Coop
