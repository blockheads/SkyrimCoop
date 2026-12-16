#pragma once
#include <inventory/InventoryTypes.h>
#include <join/rules/SaveRequests.h>

namespace Coop
{
enum class CaptureSlot : uint8_t
{
    Block,
    Bypass,
    Check
};
[[nodiscard]] CaptureSlot DecideSlot(bool aPaused, bool aLeaving, bool aPlaying, bool aSubmitted, bool aPrivate,
                                     bool aLoaded);
enum class ArchiveUse : uint8_t
{
    Ordinary,
    Departure,
    Private
};
struct ArchivePlan
{
    bool interruptGifts{};
    bool foldSamples{};
};
[[nodiscard]] ArchivePlan PlanArchive(ArchiveUse aUse);
[[nodiscard]] bool TakeSnapshot(bool aReady, bool aScriptsPending);
[[nodiscard]] std::optional<EntryPhase> CheckSnapshot(const WorldSave& aSave);
[[nodiscard]] std::optional<EntryPhase> CheckProjection(const std::optional<Bag>& aBag);
[[nodiscard]] std::optional<EntryPhase> CaptureSubmitted(SaveKey aKey, bool aAccepted, std::optional<SaveKey> aCurrent);
[[nodiscard]] bool ReuseCapture(bool aDrops, const Bag& aCurrent, const Bag& aLoaded);
[[nodiscard]] InventoryImage CaptureImage(bool aLoaded);
struct SamplePlan
{
    bool guest{}, position{}, timers{}, heldDrop{};
};
[[nodiscard]] SamplePlan PlanSample(PlayerId aPlayer, PlayerId aHost, InventoryImage aImage, bool aAlive,
                                    const CharacterSheet* apSheet);
[[nodiscard]] bool SamplePools(PlayerId aPlayer, PlayerId aHost, bool aNewer, bool aSheet, bool aAlive);
void StripDeparturePositions(GuestSamples& aSamples);
void StripPartyPositions(WorldSave& aSave);
[[nodiscard]] bool PreserveSamples(const SaveAccess& aLast, const std::string* apCurrent);
} // namespace Coop
