#pragma once
#include <holders/HolderTypes.h>
#include <join/AdmissionTypes.h>
#include <join/SaveTypes.h>

namespace Coop
{
struct GuestTimer
{
    WorldId receiving{};
    std::optional<uint64_t> since;
    bool expired{};
};
struct GuestStatus
{
    bool connected{}, choosing{}, playing{}, waiting{}, selected{};
    std::optional<WorldId> world;
    EntryPhase phase{};
    LoadResult load{};
};
[[nodiscard]] GuestTimer AdvanceGuest(GuestStatus aGuest, WorldId aReceiving, std::optional<uint64_t> aSince,
                                      uint64_t aNow);

enum class HostHandshake : uint8_t
{
    Wait,
    Timeout,
    Offer,
    Admit
};
struct PendingJoin
{
    uint64_t account{};
    WorldId offered{};
    bool selected{}, queued{};
    uint64_t since{};
};
[[nodiscard]] HostHandshake AdvanceJoin(PendingJoin aJoin, WorldId aWorld, bool aCanReceive, uint64_t aNow);
enum class AdmissionResult : uint8_t
{
    Queue,
    Attempt,
    Busy,
    Entered
};
[[nodiscard]] AdmissionResult AdmitChoice(bool aCanReceive, bool aRecord, std::optional<bool> aEntered = {});

enum class Replacement : uint8_t
{
    None,
    Wait,
    Close
};
[[nodiscard]] Replacement ReplacingWorld(bool aReplaced, LoadResult aLoad);
[[nodiscard]] bool AbandonOnClose(bool aReplaced, LoadResult aLoad);
[[nodiscard]] bool ClearEntryFade(EntryPhase aPhase, LoadResult aLoad);
[[nodiscard]] bool ArmGuestLoot(bool aHosting, LoadResult aLoad, LootWorld aLoot);
struct FrameInput
{
    bool disable{}, deliver{}, ready{};
};
[[nodiscard]] FrameInput BeforeUpdate(bool aReplacing, bool aInParty, bool aResumeBag, bool aAccepting);
struct UpdatedInput
{
    bool disable{}, renew{};
};
[[nodiscard]] UpdatedInput AfterUpdate(bool aAccepting, WorldId aEarlier, WorldId aCurrent, bool aReplacing,
                                       LoadResult aLoad);
} // namespace Coop
