#pragma once
#include <Values/Followers.h>
#include <Values/Travel.h>
#include <Values/WorldSave.h>
#include <core/ActorTypes.h>
#include <dialogue/DialogueTypes.h>
#include <map>
#include <optional>

namespace Coop
{
struct CompanionRef
{
    uint32_t form{}, base{}, handle{};
    bool operator==(const CompanionRef&) const = default;
};

// A callback reports a completed Skyrim write, never a request to become a teammate.
enum class FollowerWrite : uint8_t
{
    Recruit,
    Dismiss,
    Wait,
    Follow,
    StartProcedure
};

// Borrowed from the synchronous write. Only the selected cause is posted with the event.
struct FollowerOrderSource
{
    const LineCause* line{};
    const LineCause* script{};
    WorldId world{};
};

struct FollowerEvent
{
    uint32_t form{}, handle{};
    FollowerWrite write{};
    LineCause cause;
    uint32_t package{};
    WorldId world{};
};

struct Leader
{
    PlayerId player{};
    CharacterId character{};
    ActorLife body;
    bool alive{};
    uint32_t handle{};
    bool sneaking{};
    Destination place;
    uint64_t registration{};
    bool ready{};
    bool operator==(const Leader&) const = default;
};

enum class CompanionMove : uint8_t
{
    Rider,
    Follower,
    Horse
};

struct Companion
{
    CompanionRef ref;
    ActorLife body; // empty while out of the host's population
    bool teammate{}, waiting{}, dead{}, disabled{}, commanded{};
    bool mount{}, ridden{}, owned{};
    uint32_t package{}, target{};
    bool follow{}, combat{}, favor{}, active{}, talks{};
    Destination place;
    [[nodiscard]] static CompanionMove ArrivalMove(bool aInteracting, bool aMount);
};

struct CompanionScene
{
    std::map<uint32_t, Companion> actors;
    uint32_t lastHorse{};
};

struct FollowRetry
{
    uint64_t due{};
    unsigned remaining{};
};

struct FollowStep
{
    bool restart{};
    FollowRetry retry;
};

struct FollowTarget
{
    CompanionRef follower;
    uint32_t leader{};
    bool sneaking{};
    uint32_t storyPackage{}; // only this observed Follow procedure, never a teammate order
    bool operator==(const FollowTarget&) const = default;
    [[nodiscard]] std::optional<uint32_t> Original() const;
    [[nodiscard]] std::optional<uint32_t> Substitute(const FollowerEvent& aStart, bool aTeammate) const;
    [[nodiscard]] bool Sneaking(uint32_t aHandle, bool aPlayer) const;
};
using FollowTargets = std::map<uint32_t, FollowTarget>;

struct FollowerRequest
{
    PlayerId sender{};
    FollowerPress press;
};
} // namespace Coop
