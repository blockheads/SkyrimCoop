#include <dialogue/rules/Intercept.h>

namespace Coop
{
TalkPress DecideTalk(bool aCanAct, bool aHost, bool aForced, bool aPlayer, bool aKnown)
{
    if (!aCanAct || aPlayer || !aKnown || (aForced && !aHost))
        return TalkPress::Consume;
    return aForced ? TalkPress::Force : TalkPress::Ask;
}

bool TurnForSpeaker(bool aTurns, bool aTalkingToPlayer, bool aMatchingTarget)
{
    return !aTurns && aTalkingToPlayer && aMatchingTarget;
}

bool FreeLookForWitness(bool aCanAct, ActionId aConversation, ActionId aDisplayed)
{
    return aCanAct && aConversation != ActionId{} && aConversation != aDisplayed;
}

WindowClose CloseForDialogue(std::string_view aName, bool aInteractive)
{
    if (aName.empty() || aName == "Dialogue Menu" || aName == "HUD Menu" || aName == "Cursor Menu" ||
        aName == "Fader Menu" || aName == "Loading Menu" || aName == "Main Menu" || aName == "Overlay Menu")
        return WindowClose::Keep;
    // Only normal Hide resumes the script waiting for the gift value (rewrite-commerce.md).
    if (aName == "GiftMenu")
        return WindowClose::Hide;
    if (aInteractive || aName == "BarterMenu" || aName == "ContainerMenu" || aName == "Training Menu" ||
        aName == "Journal Menu" || aName == "FavoritesMenu" || aName == "TweenMenu")
        return WindowClose::ForceHide;
    return WindowClose::Keep;
}

BuildAction DecideBuild(bool aHasManager, bool aStarting, bool aMirror, bool aMatchesTarget)
{
    if (!aHasManager)
        return BuildAction::Native;
    if (aMirror)
        return aStarting ? BuildAction::SeedMirror : BuildAction::HoldMirror;
    if (aMatchesTarget)
        return BuildAction::CollectHost;
    return BuildAction::Native;
}
} // namespace Coop
