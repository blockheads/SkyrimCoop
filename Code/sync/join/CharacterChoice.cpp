#include <join/CharacterChoice.h>

#include <Structs/PlayerRecord.h>

#include <algorithm>

namespace CharacterChoice
{
std::vector<CharacterOption> Options(const std::vector<CharacterSummary>& acKept, const std::vector<PlayerRecord>& acMine,
                                     const PlayerRecord* apBrought, bool aAtMainMenu) noexcept
{
    using enum CharacterOption::Kind;
    const auto cKept = [&](uint64_t aId) { return std::ranges::any_of(acKept, [&](const CharacterSummary& acSummary) { return acSummary.Id == aId; }); };
    // A player keeps at most kMaxCharacters in the host's save: past that, only those (HostSession refuses a new one).
    const bool cFull = acKept.size() >= CharacterSummary::kMaxCharacters;
    std::vector<CharacterOption> options;
    for (const PlayerRecord& cMine : acMine)
        if ((!cFull || cKept(cMine.CharacterId)) && std::ranges::none_of(options, [&](const CharacterOption& acOption) { return acOption.Id == cMine.CharacterId; }))
            options.push_back({.Type = cKept(cMine.CharacterId) ? kKept : kMine, .Id = cMine.CharacterId, .Name = cMine.Name, .Level = cMine.Level});
    for (const CharacterSummary& cSummary : acKept)
        if (std::ranges::none_of(options, [&](const CharacterOption& acOption) { return acOption.Id == cSummary.Id; }))
            options.push_back({.Type = kKept, .Id = cSummary.Id, .Name = cSummary.Name, .Level = cSummary.Level});
    if (cFull)
        return options;
    if (apBrought && std::ranges::none_of(options, [&](const CharacterOption& acOption) { return acOption.Id == apBrought->CharacterId; }))
        options.push_back({.Type = kBring, .Id = apBrought->CharacterId, .Name = apBrought->Name, .Level = apBrought->Level});
    if (aAtMainMenu)
        options.push_back({.Type = kNew});
    return options;
}

const PlayerRecord* Applies(const PlayerRecord* apKept, const PlayerRecord* apMine, std::string_view aWorld) noexcept
{
    return apKept && (!apMine || apMine->LastWorld == aWorld) ? apKept : apMine;
}
} // namespace CharacterChoice
