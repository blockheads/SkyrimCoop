#include <scripts/rules/Orders.h>

namespace Coop
{
bool IsScriptMenu(ScriptOp aOperation)
{
    return aOperation == ScriptOp::Barter || aOperation == ScriptOp::Inventory || aOperation == ScriptOp::Training;
}

ScriptOrder DecideScriptOrder(PlayerId aHost, PlayerId aSender, const ScriptAction& aRequest,
                              const ActorFacts& aPlayer, const ActorFacts& aTarget)
{
    if (aSender != aHost || !aPlayer.player || aPlayer.body != aRequest.character || aPlayer.owner != aRequest.player)
        return {};
    if (IsScriptMenu(aRequest.operation))
    {
        if (!aPlayer.alive || aTarget.player || !aTarget.alive || aTarget.body != aRequest.target || aTarget.owner != aHost)
            return {};
        return {{}, ScriptMenu{aRequest.operation, aPlayer.body, aTarget.body}};
    }
    if (!aRequest.count || aRequest.item == ItemId{} || aRequest.item >= ItemId{0xff000000})
        return {};
    switch (aRequest.operation)
    {
    case ScriptOp::Price: return {Operation::WorldScript};
    case ScriptOp::Personal: return {Operation::Personal};
    case ScriptOp::Fine:
        if (aRequest.item == kGold)
            return {Operation::Fine};
        break;
    default: break;
    }
    return {};
}
} // namespace Coop
