#pragma once
#include <Values/Holdings.h>
#include <optional>

namespace Coop
{
struct AliasMove
{
    ActionId action{};
    PlayerId finder{};
    ActorLife actor;
    AliasStack list;
    ActorLife target;
    std::optional<Quantity> placed; // 40533 on this reference, otherwise 16059 on a holder list.
    bool operator==(const AliasMove&) const = default;
};

enum class AliasOperation : uint8_t
{
    Move,
    Inspect
};
struct AliasWork
{
    AliasMove move;
    AliasOperation operation{};
};

enum class AliasAccess : uint8_t
{
    Observed,
    ReadersBusy,
    Unloaded,
    Cancelled
};
struct AliasObservation
{
    AliasMove move;
    AliasAccess access{};
    std::optional<bool> atSource;
    std::optional<bool> atTarget;
};

enum class AliasStep : uint8_t
{
    Ready,
    Ignore,
    Commit,
    Reject,
    Inspect,
    WaitForReaders,
    WaitForHolders
};
enum class AliasStart : uint8_t
{
    Refuse,
    Queue,
    Start
};
} // namespace Coop
