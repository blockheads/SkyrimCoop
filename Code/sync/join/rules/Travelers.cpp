#include <algorithm>
#include <join/rules/Arrival.h>
#include <join/rules/Travelers.h>

namespace Coop
{
bool OwnsTraveler(uint64_t aAccount, const Character& aCharacter) noexcept
{
    return aAccount && aCharacter.account == aAccount;
}

std::optional<TravelerIdentity> DecideTraveler(TravelerUse aUse, uint64_t aAccount, const WorldSave* apRecords)
{
    if (!aAccount)
        return {};
    const TravelerIdentity fresh{.newStory = aUse == TravelerUse::Import};
    if (!apRecords)
        return fresh;

    if (ValidSave(*apRecords))
    {
        if (apRecords->player == CharacterId{})
            return aUse == TravelerUse::Host ? TravelerIdentity{.story = apRecords->story} : fresh;
        const auto& roster = apRecords->characters;
        const auto player = std::ranges::find(roster, apRecords->player, &Character::id);
        if (player != roster.end() && OwnsTraveler(aAccount, *player))
            return TravelerIdentity{player->id, apRecords->story};
    }

    // A solo import can start fresh. Opening this world as host must agree with the saved player.
    if (aUse == TravelerUse::Import)
        return fresh;
    return {};
}

bool CanWritePortable(const Character& aCharacter)
{
    return aCharacter.account && aCharacter.sheet && ValidCharacter(aCharacter);
}

ProgressRead ProgressProjection(bool aHosting, bool aRaceMenu, bool aReadingItems)
{
    if (aRaceMenu || (aHosting && aReadingItems))
        return ProgressRead::Unavailable;
    return aHosting ? ProgressRead::Sheet : ProgressRead::Full;
}
} // namespace Coop
