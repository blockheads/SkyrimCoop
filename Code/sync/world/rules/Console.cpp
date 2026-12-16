#include <charconv>
#include <core/ReferenceTypes.h>
#include <memory>
#include <world/rules/Console.h>

namespace Coop
{
namespace
{
constexpr uint32_t kPlayer = 0x14;

bool ValidEdit(const WorldCommand& aEdit)
{
    if (!IsFileForm(aEdit.form) || aEdit.form == kPlayer)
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

bool NativePlacement(bool aHost, bool aLeveledNpc)
{
    // Skyrim rolls lists and the host census shares the NPC. Loose items need the typed edit for a drop ID.
    // A guest relays even unsupported lists. Lines outside ConsoleEdit's bounds run in the issuing game.
    return aHost && aLeveledNpc;
}

bool MayEdit(PlayerId aSender, const ActorFacts& aPlayer, const WorldCommand& aCommand)
{
    return aPlayer.player && aPlayer.owner == aSender && aPlayer.alive && aPlayer.body == aCommand.player &&
           ValidEdit(aCommand);
}

bool DiscardPlacement(ObjectId aId, ObjectAddress aCreated, ObjectAddress aTarget)
{
    return aId.birth != ActionId{} && aCreated == aTarget;
}

std::optional<ObjectReport> DisablePlacement(ObjectId aId, const std::optional<ObjectFacts>& aHere)
{
    if (!aHere || aHere->state.flags.deleted || aHere->state.flags.disabled)
        return {};
    ObjectReport hide{aId, aHere->base, {}, ObjectFlags, aHere->state};
    hide.state.flags.disabled = true;
    return hide;
}

WorldCommandStep PlanWorldCommand(const WorldCommand& aCommand, const std::pair<ActorLife, PlayerId>* apPlayer)
{
    if (!apPlayer || apPlayer->first != aCommand.player)
        return WorldCommandStep::Ignore;
    return aCommand.op == WorldOp::Place ? WorldCommandStep::Place : WorldCommandStep::Edit;
}

WorldPlacement PlaceCommand(const WorldCommand& aCommand, const std::optional<SpawnPoint>& aPoint)
{
    if (!aPoint || !aPoint->site.WellFormed())
        return {};
    // The ordinary census announces each new NPC after Skyrim finishes constructing it.
    if (aPoint->npc)
        return {aCommand.count};
    return {0, GroundStack{{StackKey{ItemId{aCommand.form}}, aCommand.count}, aPoint->site}};
}

std::optional<ObjectReport> EditCommand(const WorldCommand& aCommand, const std::optional<ObjectFacts>& aHere)
{
    if (!aHere || !aHere->base || aHere->state.flags.deleted)
        return {};
    ObjectReport desired{{aCommand.form}, aHere->base, {}, ObjectFlags, aHere->state};
    desired.state.flags.disabled = aCommand.op == WorldOp::Disable;
    return desired;
}
} // namespace Coop
