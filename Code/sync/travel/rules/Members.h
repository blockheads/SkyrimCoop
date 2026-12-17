#pragma once
#include <travel/rules/Travel.h>

namespace Coop
{
// The host's decisions about each member of the party. The feature keeps the records and sends the orders.
struct Welcome
{
    bool recall{};
    bool vote{};
};
[[nodiscard]] Welcome DecideWelcome(PlayerId aPlayer, PlayerId aHost, bool aAlive, bool aAtHost,
                                    const TravelVote* apVote);
[[nodiscard]] bool CanMoveGuest(const GuestMove& aMove, PlayerId aHost, const TravelMember* apMember);

struct TravelLeave
{
    bool cancelVote{};
    bool settleTrip{};
};
[[nodiscard]] TravelLeave DecideLeave(PlayerId aPlayer, const TravelVote* apVote, const Journey* apTrip);

enum class VoterStep : uint8_t
{
    Keep,
    Refuse,
    Drop,
    Ask
};
struct LifeChange
{
    bool changed{};
    bool replaced{};
    bool joining{};
    VoterStep voter{};
};
[[nodiscard]] LifeChange DecideLifeChange(const TravelMember& aMember, PlayerId aPlayer, ActorLife aBody, bool aAlive,
                                          const TravelVote* apVote);
[[nodiscard]] bool WalkedTo(const TravelMember& aMember, const std::optional<Location>& aPlace);
[[nodiscard]] bool CanVote(const Traveler& aPlayer);

enum class RequestStep : uint8_t
{
    Ignore,
    Decline,
    EndStory,
    EndDeed,
    Stand,
    Block,
    Clear, // The vote still waits for later combat reports in this batch.
    Fight,
    Deny,
    Arrive,
    LeashOn,
    LeashOff,
    Depart
};
struct TravelDecision
{
    RequestStep step{};
    bool rejoin{}; // A living guest needs recall after a failed story move or private move.
};
// The host's own records at the time one request is read.
struct TravelDesk
{
    PlayerId host{};
    bool hostHere{};
    bool leash{};
    ActionId story{};
    const TravelVote* vote{};
};
[[nodiscard]] TravelDecision DecideRequest(const TravelRequest& aRequest, PlayerId aSender,
                                            const TravelMember* apMember, const TravelDesk& aDesk,
                                            std::span<const PlayerId> aFighting);

struct TravelOpening
{
    Journey trip;
    bool clearDeed{};
    bool landed{};
    std::string_view command;
};
[[nodiscard]] TravelOpening PlanJourney(ActionId aTrip, PlayerId aLeader, const TravelRequest& aRequest,
                                        const Destination& aHost, const Landscape& aMap);
[[nodiscard]] bool ReplacesVote(TravelOrder aOrder, PlayerId aLeader, const TravelVote* apVote);
[[nodiscard]] FastTravelDecision DecideTravelVote(const TravelVote& aVote, std::span<const PlayerId> aFighting,
                                                  uint64_t aNow);
[[nodiscard]] TravelMember JoinTrip(const TravelMember& aMember, PlayerId aPlayer, const Journey& aTrip);

enum class ArrivalStep : uint8_t
{
    Ignore,
    Returned,
    Recalled,
    Landed,
    Led
};
struct ArrivalDecision
{
    ArrivalStep step{};
    float hours{};
};
[[nodiscard]] ArrivalDecision DecideArrival(const TravelMember& aMember, PlayerId aPlayer, const TravelRequest& aReport,
                                            const Journey* apTrip);

[[nodiscard]] bool InTransit(const TravelMember* apMember);
[[nodiscard]] std::optional<Destination> SettledPlace(const TravelMember* apMember, const TravelVote* apVote);
[[nodiscard]] bool ReturnExpired(const TravelMember& aMember, uint64_t aNow);

// A private recall cannot overtake a pending vote, and has nowhere to go before the host has landed.
[[nodiscard]] bool CanKeepTogether(const TravelMember* apHost, const TravelVote* apVote);
struct Survey
{
    bool read{};
    std::optional<uint64_t> again;
};
// Cell attachment can lag behind a crossing. Look again after streaming.
[[nodiscard]] Survey DecideSurvey(const Destination& aHost, SubjectId aCenter, uint32_t aSpace,
                                  std::optional<uint64_t> aDue, uint64_t aNow);
[[nodiscard]] std::optional<uint64_t> SurveyBy(std::optional<uint64_t> aDue, const Leash& aLeash);
} // namespace Coop
