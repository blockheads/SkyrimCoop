#include <world/ConsoleCommandRules.h>

#include <algorithm>
#include <array>
#include <cctype>

namespace
{
constexpr size_t kMaxConsoleLine = 512;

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

bool IsLocalPlayerHostCommand(std::string_view aLowerName) noexcept
{
    return aLowerName == "placeatme" || aLowerName == "placeleveledactoratme";
}

bool IsReadOrSelectionCommand(std::string_view aLowerName) noexcept
{
    if (StartsWithAscii(aLowerName, "get") || StartsWithAscii(aLowerName, "is") || StartsWithAscii(aLowerName, "has") ||
        StartsWithAscii(aLowerName, "show") || StartsWithAscii(aLowerName, "print") || StartsWithAscii(aLowerName, "dump"))
        return true;
    static constexpr std::array<std::string_view, 5> cExtra{
        "inv", "pickrefbyid", "pickrefbyidfunction", "prid", "tc",
    };
    return std::ranges::find(cExtra, aLowerName) != cExtra.end();
}

bool IsWorldMutatingGlobalCommand(std::string_view aLowerName) noexcept
{
    static constexpr std::array<std::string_view, 26> cWorldCommands{
        "addtofaction",   "completeallobjectives", "completequest",    "forceweather",       "fw",
        "killall",        "killallactors",         "modfactionrank",   "paycrimegold",       "removefromfaction",
        "resetquest",     "setally",               "setcrimegold",     "setcrimegoldviolent","setenemy",
        "setessential",   "setfactionrank",        "setobjectivecompleted", "setobjectivedisplayed",
        "setprotected",   "setrelationshiprank",   "setstage",         "setweather",         "startquest",
        "stopquest",      "sw",
    };
    return std::ranges::find(cWorldCommands, aLowerName) != cWorldCommands.end();
}

bool IsDeniedHostCommand(std::string_view aLowerName) noexcept
{
    static constexpr std::array<std::string_view, 32> cDenied{
        "bat",       "centeroncell", "centeronworld", "clear",  "cls",     "coc",      "cow",
        "fov",       "help",         "load",          "player", "qqq",     "quitgame", "refreshini",
        "save",      "saveini",      "screenshot",    "setini", "sgtm",    "sqo",      "sqs",
        "sqt",       "sqv",          "sucsm",         "sv",     "tai",     "tcai",     "tcl",
        "tdetect",   "teofis",       "tfc",           "tg",
    };
    if (std::ranges::find(cDenied, aLowerName) != cDenied.end())
        return true;
    static constexpr std::array<std::string_view, 9> cDeniedMore{
        "tgm", "tim", "tlb", "tll", "tm", "ts", "tt", "twf", "tws",
    };
    return std::ranges::find(cDeniedMore, aLowerName) != cDeniedMore.end();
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

ConsoleRoute ClassifyConsoleCommand(std::string_view aName, bool aReferenceFunction, bool aConditionFunction,
                                    bool aTargetIsLocalPlayer) noexcept
{
    if (aName.empty())
        return ConsoleRoute::kLocal;
    const std::string cLower = LowerAscii(aName);

    // Non-reference world commands (e.g. setstage, fw) must route regardless of the currently selected reference.
    if (!aReferenceFunction)
        return IsWorldMutatingGlobalCommand(cLower) ? ConsoleRoute::kHost : ConsoleRoute::kLocal;

    // Local player target: only world-creating spawns route to the host; personal tweaks/items/drops stay local.
    if (aTargetIsLocalPlayer)
        return IsLocalPlayerHostCommand(cLower) ? ConsoleRoute::kHost : ConsoleRoute::kLocal;

    // Non-local reference target (world object or NPC): mutators route to host, read/debug commands stay local.
    if (aConditionFunction || IsReadOrSelectionCommand(cLower))
        return ConsoleRoute::kLocal;
    return ConsoleRoute::kHost;
}

bool IsAllowedHostConsoleCommand(HostConsoleTargetKind aTargetKind, std::string_view aLine) noexcept
{
    if (aLine.empty() || aLine.size() > kMaxConsoleLine)
        return false;
    for (const char ch : aLine)
        if (ch == '\n' || ch == '\r' || ch == ';' || ch == '\0')
            return false;

    while (!aLine.empty() && IsAsciiSpace(aLine.front()))
        aLine.remove_prefix(1);
    if (aLine.empty())
        return false;

    size_t verbEnd = 0;
    while (verbEnd < aLine.size() && !IsAsciiSpace(aLine[verbEnd]))
        ++verbEnd;
    const std::string_view cVerb = aLine.substr(0, verbEnd);
    // Target is carried structurally by the request; reject inline ref overrides (`14.kill`, `player.qqq`).
    if (cVerb.find('.') != std::string_view::npos)
        return false;

    const std::string cLower = LowerAscii(cVerb);
    if (IsDeniedHostCommand(cLower) || IsReadOrSelectionCommand(cLower))
        return false;

    std::string_view rest = aLine.substr(verbEnd);
    while (!rest.empty() && IsAsciiSpace(rest.front()))
        rest.remove_prefix(1);

    switch (aTargetKind)
    {
    case HostConsoleTargetKind::kSenderPlayer:
        return IsLocalPlayerHostCommand(cLower) && !rest.empty();
    case HostConsoleTargetKind::kHostNpc:
    case HostConsoleTargetKind::kWorldObject:
        return true;
    case HostConsoleTargetKind::kNone:
        return IsWorldMutatingGlobalCommand(cLower) || (cLower == "set" && !rest.empty());
    }
    return false;
}
