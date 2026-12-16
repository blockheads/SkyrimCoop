#include <join/rules/Arrival.h>
#include <join/rules/Capture.h>
#include <join/rules/Restore.h>

namespace Coop
{
CaptureSlot DecideSlot(bool aPaused, bool aLeaving, bool aPlaying, bool aSubmitted, bool aPrivate, bool aLoaded)
{
    if (aPaused || aLeaving || !aPlaying || aSubmitted)
        return CaptureSlot::Block;
    return aPrivate && !aLoaded ? CaptureSlot::Check : CaptureSlot::Bypass;
}

ArchivePlan PlanArchive(ArchiveUse aUse)
{
    return {aUse != ArchiveUse::Ordinary, aUse == ArchiveUse::Departure};
}

bool TakeSnapshot(bool aReady, bool aScriptsPending)
{
    return aReady && !aScriptsPending;
}

std::optional<EntryPhase> CheckSnapshot(const WorldSave& aSave)
{
    if (!ValidSave(aSave))
        return EntryPhase::Failed;
    return {};
}

std::optional<EntryPhase> CheckProjection(const std::optional<Bag>& aBag)
{
    if (!aBag)
        return EntryPhase::Failed;
    return {};
}

std::optional<EntryPhase> CaptureSubmitted(SaveKey aKey, bool aAccepted, std::optional<SaveKey> aCurrent)
{
    if (!aAccepted && aCurrent == aKey)
        return EntryPhase::Refused;
    return {};
}

bool ReuseCapture(bool aDrops, const Bag& aCurrent, const Bag& aLoaded)
{
    // Ordinary counts cannot recreate a quest list moved out of a chest.
    return aDrops && WorldBindings(aCurrent) == aLoaded;
}

InventoryImage CaptureImage(bool aLoaded)
{
    return aLoaded ? InventoryImage::Loaded : InventoryImage::Fresh;
}

SamplePlan PlanSample(PlayerId aPlayer, PlayerId aHost, InventoryImage aImage, bool aAlive,
                      const CharacterSheet* apSheet)
{
    if (aPlayer == aHost)
        return {};
    // Private inventory snapshots already include the live pose of a held drop.
    const bool ordinary = aImage == InventoryImage::Ordinary;
    return {true, aAlive || !ordinary, apSheet && HasActorTimers(*apSheet), ordinary};
}

bool SamplePools(PlayerId aPlayer, PlayerId aHost, bool aNewer, bool aSheet, bool aAlive)
{
    return aPlayer != aHost && aNewer && aSheet && aAlive;
}

void StripDeparturePositions(GuestSamples& aSamples)
{
    // Retain timers as of departure but never leave a live position in a solo archive.
    for (auto& sample : aSamples)
        sample.place.reset();
}

void StripPartyPositions(WorldSave& aSave)
{
    // Each save pins guest positions separately from the reusable party version.
    for (auto& character : aSave.characters)
        character.position.reset();
}

bool PreserveSamples(const SaveAccess& aLast, const std::string* apCurrent)
{
    return !aLast.samples.empty() && aLast.records.get() == apCurrent;
}
} // namespace Coop
