#pragma once
#include <Values/Riding.h>
#include <core/ActorTypes.h>
#include <vector>

namespace Coop
{
enum class RidePrompt : uint8_t
{
    Hide,
    Show,
    ReadNative,
    OfferPassenger
};
enum class Resolution : uint8_t
{
    Ignore,
    Cancel,
    Confirm
};
enum class RefusedStep : uint8_t
{
    Wait,
    EndPair,
    Stop,
    Done
};
enum class SeatStep : uint8_t
{
    Wait,
    Link,
    Seat,
    Done
};
struct DriveChange
{
    ActorLife horse;
    ActorLife driver;
    bool begin{};
    std::optional<ActorSample> last;
};

struct HorseSurvey
{
    std::vector<HorseReport> horses;
    std::optional<HorseReport> solo;
};

// The native interaction survives a renderer rebuild. Its controller and graph bindings do not.
struct Interaction
{
    WorldId world{};
    ActorLife rider;
    ActorLife horse;
    uint64_t serial{};
    uint64_t press{};
    ActionId action{};
    bool operator==(const Interaction&) const = default;
};
struct MountNodes
{
    ActorKey rider;
    ActorKey horse;
    bool operator==(const MountNodes&) const = default;
};
struct Saddle
{
    Interaction link;
    MountNodes nodes;
    bool operator==(const Saddle&) const = default;
};
struct PassengerLanding
{
    ActorKey rider;
    uint64_t detachedAt{};
};
enum class DriverPhase : uint8_t
{
    Starting,
    Detached,
    Reported,
    Refused,
    EndingPair
};
enum class OfferPhase : uint8_t
{
    Waiting,
    Installing,
    Reported
};
struct RideStart
{
    RidePress press;
    std::optional<Interaction> link;
    ActionId grant{};
    DriverPhase phase{DriverPhase::Starting};
};
struct SeatAttempt
{
    Boarding offer;
    OfferPhase phase{OfferPhase::Waiting};
    bool cancelled{};
    std::optional<uint64_t> waitingSince;
};
struct ExitProgress
{
    uint64_t since{};
    uint64_t tick{};
};
enum class LinkPhase : uint8_t
{
    Linked,
    OnFoot, // The rider finishes the exit independently of the saddle.
    Ending
};
struct RideLink
{
    Interaction link;
    ActionId action{};
    std::optional<Saddle> installed;
    std::optional<Saddle> lastAttempt;
    LinkPhase phase{LinkPhase::Linked};
    bool driverCopy{};
    std::optional<ExitProgress> exit;
};
struct Detach
{
    Interaction link;
    std::optional<ActorSample> last;
};
// This player's controls at the last frame, with what the callbacks have reserved since.
struct RideDesk
{
    std::optional<RidePress> call; // Skyrim is still inside this press.
    std::optional<Interaction> occupied;
    std::optional<OfferPhase> offer;
    bool accepting{true};
    bool starting{};
    bool reserved{};
    bool waiting{};
};
struct LinkSeen
{
    Interaction link;
    uint64_t soloPress{};
    std::optional<RidePress> approach;
    std::optional<Interaction> installing;
    ActorLife player;
};
struct LinkClaim
{
    Interaction link;
    bool solo{};
    bool endsApproach{};
};
struct HorseReading
{
    bool dead{};
    bool occupied{};
    bool tracked{};
    std::optional<ActorLife> rider; // Only a registered rider whose own interaction is this slot.
};
enum class HorseSighting : uint8_t
{
    Skip,
    Report,
    Solo
};
struct SaddleReading
{
    bool local{};
    bool quickStarted{};
    bool gettingOnOff{};
    int sitState{};
};
enum class SaddleExit : uint8_t
{
    None,
    EndRide,
    FinishDismount
};
struct SeatedRider
{
    Interaction link;
    bool passenger{};
};
struct SeatView
{
    std::optional<MountNodes> nodes;
    std::optional<Interaction> link;
    std::optional<Interaction> slot;
    std::optional<Saddle> controller;
    std::optional<Saddle> graph;
    bool pending{};
    bool quickStarted{}; // Only the local passenger uses the instant mount action.
    bool soloSeat{};
    bool gettingOnOff{};
    bool horseChanging{};
    bool horseCollides{true};
    bool riderPairClip{};
    bool mounted{};
    int sitState{};
    bool seatedPose{};
    bool grounded{};
    bool swimming{};
    bool lying{};
    bool steering{};
    uint64_t tick{};
    [[nodiscard]] bool Exiting() const { return sitState == 4; }
};
struct Seat
{
    ActorLife horse;
    ActorLife rider;
    ActorLife driver;
    ActionId ride{};
    ActionId action{};
    uint64_t tick{};
    uint64_t driverPress{};
    bool operator==(const Seat&) const = default;
};
} // namespace Coop
