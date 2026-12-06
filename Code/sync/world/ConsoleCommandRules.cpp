#include <world/ConsoleCommandRules.h>

#include <cctype>

namespace
{
bool IsAsciiSpace(char ch) noexcept
{
    return std::isspace(static_cast<unsigned char>(ch)) != 0;
}

std::string LowerAscii(std::string_view aText)
{
    std::string out(aText);
    for (char& ch : out)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool StartsWithAscii(std::string_view aText, std::string_view aPrefix) noexcept
{
    return aText.size() >= aPrefix.size() && aText.substr(0, aPrefix.size()) == aPrefix;
}

bool IsReadCommand(std::string_view aLowerName) noexcept
{
    return StartsWithAscii(aLowerName, "get") || StartsWithAscii(aLowerName, "is") ||
           StartsWithAscii(aLowerName, "has") || StartsWithAscii(aLowerName, "show") ||
           StartsWithAscii(aLowerName, "print") || StartsWithAscii(aLowerName, "dump");
}

// The engine's "PC" commands act on this game's player (ModPCMiscStat 22207, AdvancePCSkill, WakeUpPC); its faction
// ones (SetPCExpelled, SetPCFactionMurder) are the party's crime.
bool ActsOnThisPlayer(std::string_view aName, std::string_view aLowerName) noexcept
{
    for (size_t i = aName.find("PC"); i != std::string_view::npos; i = aName.find("PC", i + 1))
        if (i == 0 || aName[i - 1] != 'N')
            return aLowerName.find("faction") == std::string_view::npos && aLowerName.find("expelled") == std::string_view::npos;
    return false;
}
} // namespace

std::string StripConsoleTargetPrefix(std::string_view aLine)
{
    while (!aLine.empty() && IsAsciiSpace(aLine.front()))
        aLine.remove_prefix(1);
    while (!aLine.empty() && IsAsciiSpace(aLine.back()))
        aLine.remove_suffix(1);

    const size_t cFirstSpace = [&] {
        for (size_t i = 0; i < aLine.size(); ++i)
            if (IsAsciiSpace(aLine[i]))
                return i;
        return aLine.size();
    }();
    const std::string_view cHead = aLine.substr(0, cFirstSpace);
    if (const size_t cDot = cHead.find('.'); cDot != std::string_view::npos && cDot > 0 && cDot + 1 < cHead.size())
        aLine.remove_prefix(cDot + 1);
    return std::string(aLine);
}

bool IsConsoleSpawnCommand(std::string_view aName) noexcept
{
    const std::string cLower = LowerAscii(aName);
    return cLower == "placeatme" || cLower == "placeleveledactoratme";
}

ConsoleRoute ClassifyConsoleCommand(uint32_t aOpcode, std::string_view aName, bool aReferenceFunction,
                                    bool aConditionFunction, bool aTargetIsLocalPlayer, bool aPlayersProgress,
                                    bool aNamesOwnQuest) noexcept
{
    // Commands in the 0x0100 console/debug table (< 0x1000) and condition/read functions stay local.
    if (aOpcode < kScriptFunctionOpcodeBase || aName.empty() || aConditionFunction)
        return ConsoleRoute::kLocal;
    if (aNamesOwnQuest)
        return ConsoleRoute::kLocal; // this game's own quest (setstage on its PlayerWerewolfQuest)

    const std::string cLower = LowerAscii(aName);
    if (cLower == "placeatme" || cLower == "placeleveledactoratme")
        return ConsoleRoute::kHost;
    if (IsReadCommand(cLower))
        return ConsoleRoute::kLocal;
    if ((aReferenceFunction && aTargetIsLocalPlayer) || ActsOnThisPlayer(aName, cLower))
        return ConsoleRoute::kLocal;
    if (!aReferenceFunction && aPlayersProgress)
        return ConsoleRoute::kLocal; // no reference: the handler acts on this game's player
    return ConsoleRoute::kHost;
}
