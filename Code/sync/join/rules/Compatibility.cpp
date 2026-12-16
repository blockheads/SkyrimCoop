#include <algorithm>
#include <format>
#include <iterator>
#include <join/rules/Compatibility.h>
#include <map>
#include <set>
#include <utility>

namespace Coop
{
namespace
{
using Kind = GameMismatch::Kind;
using Plugins = std::map<std::string, const Mods::Entry*>;

bool ValidLabel(std::string_view aText)
{
    return aText.size() <= 255 && aText.find_first_not_of(' ') != std::string_view::npos &&
           std::ranges::none_of(aText, [](char c) { return static_cast<unsigned char>(c) < 32 || c == 127; });
}

std::string Version(uint32_t aPacked)
{
    auto text = std::format("{}.{}.{}", aPacked >> 24, (aPacked >> 16) & 0xff, (aPacked >> 4) & 0xfff);
    if (aPacked & 0xf)
        text += std::format(".{}", aPacked & 0xf);
    return text;
}

std::string DescribeVersions(GameVersions aVersions)
{
    return std::format("Skyrim {} with SKSE {}", Version(aVersions.Runtime), Version(aVersions.Skse));
}

// Fold ASCII consistently regardless of the two games' locales. Keep the original spelling for display.
std::string PluginKey(std::string aName)
{
    for (char& c : aName)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return aName;
}

std::string IndexPlugins(const Mods& aMods, std::string_view aSide, Plugins& aIndex)
{
    if (aMods.ModList.empty())
        return std::format("The {} reported no loaded plugins.", aSide);
    if (aMods.ModList.size() > 4096) // Mods::Fields would truncate the list.
        return std::format("The {} has more than 4096 plugins. The full load order is required.", aSide);

    // Full plugins use 00..FD. Light plugins share FE and have their own 12-bit slots.
    std::set<std::pair<bool, uint16_t>> slots;
    for (const auto& entry : aMods.ModList)
    {
        const auto& name = entry.Filename;
        if (!ValidLabel(name) || name.find_first_of("\\/:*?\"<>|") != std::string::npos || name.ends_with('.') ||
            name.ends_with(' '))
            return std::format("Check plugin {} in the {}'s load order. Its filename is invalid.", aIndex.size() + 1,
                               aSide);
        if (!aIndex.emplace(PluginKey(name), &entry).second)
            return std::format("The {} lists {} more than once. Remove the duplicate.", aSide, name);
        const auto type = entry.IsLite ? "light" : "full";
        if (entry.Id >= (entry.IsLite ? 0x1000 : 0xfe))
            return std::format("The {} loads {} in invalid {} plugin slot {}.", aSide, name, type, entry.Id);
        if (!slots.emplace(entry.IsLite, entry.Id).second)
            return std::format("The {} assigns {} to an occupied {} plugin slot ({}).", aSide, name, type, entry.Id);
    }
    return {};
}

std::optional<GameMismatch> ComparePlugins(const Mods& aHost, const Mods& aGuest)
{
    Plugins host, guest;
    if (auto error = IndexPlugins(aHost, "host", host); !error.empty())
        return GameMismatch{Kind::ModsDiffer, std::move(error)};
    if (auto error = IndexPlugins(aGuest, "guest", guest); !error.empty())
        return GameMismatch{Kind::ModsDiffer, std::move(error)};

    // Compare only shared names, in load order. Both sequences refer to the host's entries.
    std::vector<const Mods::Entry*> expected, actual;
    std::vector<std::string> details;
    std::string slot;
    for (const auto& entry : aHost.ModList)
    {
        const auto found = guest.find(PluginKey(entry.Filename));
        if (found == guest.end())
        {
            details.push_back(std::format("The guest is missing {}.", entry.Filename));
            continue;
        }
        expected.push_back(&entry);
        const auto& other = *found->second;
        if (entry.IsLite != other.IsLite)
            details.push_back(std::format("The host loads {} as a {} plugin and the guest as a {} plugin.",
                                          entry.Filename, entry.IsLite ? "light" : "full",
                                          entry.IsLite ? "full" : "light"));
        else if (entry.Id != other.Id && slot.empty())
            slot = std::format("The host loads {} in slot {}. The guest loads it in slot {}.", entry.Filename, entry.Id,
                               other.Id);
    }
    for (const auto& entry : aGuest.ModList)
    {
        const auto found = host.find(PluginKey(entry.Filename));
        if (found == host.end())
            details.push_back(std::format("Only the guest loads {}.", entry.Filename));
        else
            actual.push_back(found->second);
    }

    const auto [first, other] = std::ranges::mismatch(expected, actual);
    if (first != expected.end() && other != actual.end())
    {
        const auto where = first == expected.begin() ? "first" : std::format("after {}", (*std::prev(first))->Filename);
        details.push_back(std::format("The host loads {} {}. The guest loads {} there.", (*first)->Filename, where,
                                      (*other)->Filename));
    }
    // A missing plugin shifts subsequent slots. Report a slot difference only when the lists otherwise agree.
    if (details.empty() && !slot.empty())
        details.push_back(std::move(slot));
    if (details.empty())
        return {};
    auto message = std::format("Match the host's plugins and load order ({} {}).", details.size(),
                               details.size() == 1 ? "difference" : "differences");
    return GameMismatch{Kind::ModsDiffer, std::move(message), std::move(details)};
}
} // namespace

std::optional<GameMismatch> CompareGames(const GameInstall& aHost, const GameInstall& aGuest)
{
    if (!ValidLabel(aHost.build) || aHost.build == "unknown")
        return GameMismatch{Kind::WrongBuild, "The host could not identify its SkyrimCoop build."};
    if (!ValidLabel(aGuest.build) || aGuest.build == "unknown")
        return GameMismatch{Kind::WrongBuild, "The guest could not identify its SkyrimCoop build."};
    if (aHost.build != aGuest.build)
        return GameMismatch{Kind::WrongBuild, std::format("The host runs SkyrimCoop {} and the guest runs {}. Install "
                                                          "the same build on both games.",
                                                          aHost.build, aGuest.build)};
    if (!aHost.versions.Runtime || !aHost.versions.Skse)
        return GameMismatch{Kind::WrongGame, "Check the host's Skyrim and SKSE installation. A version is missing."};
    if (!aGuest.versions.Runtime || !aGuest.versions.Skse)
        return GameMismatch{Kind::WrongGame, "Check the guest's Skyrim and SKSE installation. A version is missing."};
    if (aHost.versions != aGuest.versions)
        return GameMismatch{Kind::WrongGame,
                            std::format("The host runs {} and the guest runs {}. Both games need the "
                                        "same Skyrim and SKSE versions.",
                                        DescribeVersions(aHost.versions), DescribeVersions(aGuest.versions))};
    return ComparePlugins(aHost.plugins, aGuest.plugins);
}

std::string DescribeMismatch(const GameMismatch& aMismatch)
{
    auto text = aMismatch.message;
    for (const auto& line : aMismatch.details)
    {
        text += '\n';
        text += line;
    }
    return text;
}
} // namespace Coop
