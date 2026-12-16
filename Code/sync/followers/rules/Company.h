#pragma once
#include <followers/FollowerTypes.h>
#include <set>
#include <span>
#include <travel/TravelTypes.h>

namespace Coop
{
struct FollowMember
{
    CompanionRef ref;
    CharacterId prefers{};
    uint32_t package{};
    FollowRetry retry;
};
struct Pursuit
{
    CompanionRef ref;
    uint32_t package{};
    FollowRetry retry;
    ActorLife chosen;
};
using FollowMembers = std::map<uint32_t, FollowMember>;
using StoryPursuits = std::map<uint32_t, Pursuit>;

struct FollowPlan
{
    std::optional<PartyFollower> visible;
    std::optional<FollowTarget> target;
    ActorLife chosen;
    FollowStep step;
};

struct FollowerInput
{
    bool control{}, local{}, self{}, sneaking{}, otherPlayer{};
};

enum class FollowerPressStep : uint8_t
{
    Native,
    Block,
    Inspect,
    Resolve,
    Send
};

[[nodiscard]] FollowerPressStep DecideFollowerPress(FollowerInput aInput, const Companion* apActor = nullptr,
                                                    std::optional<ActorLife> aTarget = {});
[[nodiscard]] bool BlockFollowerInventory(bool aActor, bool aOtherPlayer);
[[nodiscard]] FollowerEvent AttributeOrder(FollowerEvent aEvent, FollowerOrderSource aSource);
[[nodiscard]] bool ValidFollowerEvent(const FollowerEvent& aEvent, WorldId aWorld);
[[nodiscard]] bool KeepPreference(std::span<const Character> aSaved, CharacterId aCharacter);
[[nodiscard]] std::optional<FollowMember> ObserveFollower(const Companion& aActor, const FollowMember* apOld);
struct FollowerActivation
{
    CompanionRef target;
    uint32_t player{}, form{};
};
[[nodiscard]] std::optional<FollowerActivation> ChooseActivation(const FollowerRequest& aRequest,
                                                                 const CompanionScene& aScene,
                                                                 std::span<const Leader> aParty,
                                                                 const std::set<uint32_t>& aPressed);
[[nodiscard]] FollowPlan DecideFollower(const Companion* apActor, const FollowMember& aMember,
                                        std::span<const Leader> aParty, PlayerId aHost, const FollowTarget* apPrevious,
                                        uint64_t aNow);
[[nodiscard]] std::optional<FollowPlan> DecidePursuit(const Companion* apActor, const Pursuit& aPursuit,
                                                      std::span<const Leader> aParty, const FollowTarget* apPrevious,
                                                      uint64_t aNow);
[[nodiscard]] std::optional<uint64_t> CheckFollowers(uint64_t aNow, uint64_t aCheckStory, const FollowMembers& aMembers,
                                                     const StoryPursuits& aStory, std::span<const Leader> aPrevious,
                                                     std::span<const Leader> aParty,
                                                     std::span<const ActorSource> aOldActors,
                                                     std::span<const ActorSource> aTeammates, bool aEvents,
                                                     bool aPresses, bool aRides, bool aDeparture, bool aLanded);

using HorsePreferences = std::map<CharacterId, CompanionRef>;
using RideReport = std::pair<ActorLife, ActorLife>;
struct RidingHistory
{
    HorsePreferences horses;
    bool changed{};
};
[[nodiscard]] RidingHistory RememberHorses(HorsePreferences aHorses, const CompanionScene& aScene,
                                           std::span<const Leader> aParty, PlayerId aHost,
                                           std::span<const RideReport> aRides);
[[nodiscard]] bool PartyDeparture(const TravelSignal& aSignal);
[[nodiscard]] std::map<uint32_t, CompanionRef> CompanionsOnTrip(const TravelSignal& aSignal,
                                                                const CompanionScene& aScene,
                                                                std::span<const Leader> aParty,
                                                                const HorsePreferences& aHorses,
                                                                const FollowMembers& aMembers);
enum class BringStep : uint8_t
{
    Wait,
    Replaced,
    Skip,
    Move
};
[[nodiscard]] BringStep DecideBring(const CompanionRef& aRef, const Companion* apActor, const ActorLife* apRidden,
                                    const Destination& aLanded);
[[nodiscard]] uint64_t BringUntil(uint64_t aUntil, uint64_t aNow);
[[nodiscard]] bool FinishBringing(bool aPending, uint64_t aUntil, uint64_t aNow);
} // namespace Coop
