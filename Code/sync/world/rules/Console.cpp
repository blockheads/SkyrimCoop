#include <algorithm>
#include <charconv>
#include <memory>
#include <tools/DeveloperTypes.h>
#include <world/rules/Console.h>

namespace Coop
{
namespace
{
constexpr uint32_t kPlayer = 0x14;

bool ValidEdit(const WorldCommand& aEdit)
{
    if (!aEdit.form || aEdit.form >= 0xff000000 || aEdit.form == kPlayer)
        return false;
    if (aEdit.op == WorldOp::Place)
        return aEdit.count > 0 && aEdit.count <= 8;
    return (aEdit.op == WorldOp::Enable || aEdit.op == WorldOp::Disable) && aEdit.count == 1;
}

std::string_view Token(std::string_view& aLine)
{
    const auto start = aLine.find_first_not_of(" \t");
    if (start == std::string_view::npos)
    {
        aLine = {};
        return {};
    }
    aLine.remove_prefix(start);
    const auto word = aLine.substr(0, aLine.find_first_of(" \t"));
    aLine.remove_prefix(word.size());
    return word;
}

bool Number(std::string_view aWord, auto& aValue, int aBase)
{
    if (aWord.empty())
        return false;
    const auto* end = std::to_address(aWord.end());
    const auto parsed = std::from_chars(std::to_address(aWord.begin()), end, aValue, aBase);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}
} // namespace

std::optional<WorldCommand> ConsoleEdit(std::string_view aFunction, std::string_view aLine, uint32_t aTarget)
{
    // 23329 already resolved the command name and the selected or prefixed reference.
    WorldCommand edit;
    if (aFunction == "PlaceAtMe" && aTarget == kPlayer)
    {
        (void)Token(aLine);
        if (!Number(Token(aLine), edit.form, 16))
            return {};
        const auto count = Token(aLine);
        if ((!count.empty() && !Number(count, edit.count, 10)) || !Token(aLine).empty())
            return {};
    }
    else if (aFunction == "Enable" || aFunction == "Disable")
    {
        edit.op = aFunction == "Enable" ? WorldOp::Enable : WorldOp::Disable;
        edit.form = aTarget;
    }
    else
        return {};
    if (!ValidEdit(edit))
        return {};
    return edit;
}

bool NativePlacement(bool aHost, const WorldCommand& aEdit)
{
    // The host's /spawn comes back through the console. Only Skyrim can resolve a list to an NPC.
    return aHost && aEdit.op == WorldOp::Place &&
           std::ranges::find(Dev::kSpawnLists, aEdit.form, &Dev::NamedForm::form) != Dev::kSpawnLists.end();
}

bool MayEdit(PlayerId aSender, const ActorFacts& aPlayer, const WorldCommand& aCommand)
{
    return aPlayer.player && aPlayer.owner == aSender && aPlayer.alive && aPlayer.body == aCommand.player &&
           ValidEdit(aCommand);
}
} // namespace Coop
