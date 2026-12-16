#pragma once
#include <Values/Holder.h>
#include <scripts/ScriptTypes.h>

namespace Coop
{
enum class ScriptGiftStep : uint8_t
{
    Pending,
    Showing,
    Interrupted,
    Closed,
    Abandoned
};
struct GiftWait
{
    WaitingStack stack;
    GiftOffer offer;
    uint32_t form{};
    ScriptGiftStep step{};
    int32_t value{};
};

struct StatWait
{
    WaitingStack stack;
    PlayerId owner{};
    PlayerStat call;
    std::optional<uint64_t> sent;
    std::optional<int32_t> answer;
};

struct ReturnedMarker
{
    WaitingStack stack;
    ActorLife player;
    uint32_t form{};
};

struct HostPlacement
{
    PlayerId sender{};
    ScriptPlace call;
    uint64_t started{};
    std::optional<CreatedReference> made;
    std::optional<ScriptPlaced> offered;
};
struct GuestPlacement
{
    ActorLife player;
    uint64_t started{};
    std::optional<ScriptPlaced> answer;
};

struct PendingStage
{
    ScriptAction order;
    bool inTransit{};
};

struct ScriptWaits
{
    bool placing{}, posts{}, stats{}, grants{}, gifts{};
    std::span<const ScriptAction> actions;
};

struct ScriptStack
{
    ScriptCause cause;
    PlayerId seller{};
};
} // namespace Coop
