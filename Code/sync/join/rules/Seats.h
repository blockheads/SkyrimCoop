#pragma once
#include <join/AdmissionTypes.h>
#include <join/SaveTypes.h>

namespace Coop
{
using OfflineRoster = std::map<CharacterId, Character>;
[[nodiscard]] std::optional<OfflineRoster> OpenHostRoster(WorldId aWorld, ActorLife aLocal, const Character& aHost,
                                                          const WorldSave* apRecords);
[[nodiscard]] bool AcceptProgress(uint64_t aAccount, CharacterId aCharacter, ActorLife aCurrent, CharacterId aId,
                                  ActorLife aBody);
enum class AdmissionPath : uint8_t
{
    Refuse,
    Wait,
    EnterAndInterruptRest
};
[[nodiscard]] AdmissionPath SelectAdmission(bool aSaves, bool aActor, bool aReturning, bool aWiped);
[[nodiscard]] bool CanReceiveSeat(bool aPaused, bool aReturning, bool aCapturing, bool aWiped);
struct CharacterPresence
{
    bool waiting{}, playing{}, visiting{};
    [[nodiscard]] bool Reserved() const
    {
        return waiting || playing || visiting;
    }
};
[[nodiscard]] std::optional<uint64_t> StartSeat(CharacterId aId, CharacterPresence aPresence, bool aSeed, bool aActor,
                                                bool aReturning, size_t aHistory);
[[nodiscard]] bool FollowAtEntry(const Character* apVisitor);
[[nodiscard]] std::optional<EntryPhase> SeatFailure(bool aAvailable);
struct InstalledSeat
{
    bool fallen{};
};
[[nodiscard]] std::optional<PlayerId> RestoredBodyWriter(BodyPhase aPhase, PlayerId aHost);
[[nodiscard]] InstalledSeat RestoreSeat(const Character& aCharacter);
enum class SeatDeparture : uint8_t
{
    Ignore,
    Defer,
    Remove,
    Settle
};
[[nodiscard]] SeatDeparture LeaveSeat(PlayerId aPlayer, PlayerId aLocal, bool aTransfer, bool aPlaying);
struct InterruptedVisit
{
    std::optional<EntryPhase> refusal;
    bool alert{};
};
[[nodiscard]] InterruptedVisit OnHostReload(VisitPath aPath, bool aKept);
struct NativeWork
{
    bool inventory{}, scripts{}, kills{}, question{};
};
struct HostWork
{
    bool pairs{}, holders{}, objects{}, crime{}, localCrime{}, rewards{};
};
[[nodiscard]] bool NativeReady(NativeWork aLocal, std::optional<HostWork> aHost);
// A request may have been decoded before an earlier message retired the seat.
enum class SeatRequest : uint8_t
{
    Ignore,
    Offence,
    Holder
};
[[nodiscard]] SeatRequest SelectSeatRequest(bool aPlaying, bool aAlarm, bool aHolder);
} // namespace Coop
