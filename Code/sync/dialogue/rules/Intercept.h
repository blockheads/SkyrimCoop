#pragma once
#include <dialogue/DialogueTypes.h>

namespace Coop
{
[[nodiscard]] TalkPress DecideTalk(bool aCanAct, bool aHost, bool aForced, bool aPlayer, bool aKnown);
[[nodiscard]] bool TurnForSpeaker(bool aTurns, bool aTalkingToPlayer, bool aMatchingTarget);
[[nodiscard]] bool FreeLookForWitness(bool aCanAct, ActionId aConversation, ActionId aDisplayed);
[[nodiscard]] WindowClose CloseForDialogue(std::string_view aName, bool aInteractive);
[[nodiscard]] BuildAction DecideBuild(bool aHasManager, bool aStarting, bool aMirror, bool aMatchesTarget);
} // namespace Coop
