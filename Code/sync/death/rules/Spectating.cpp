#include <algorithm>
#include <death/rules/Spectating.h>

namespace Coop
{
PlayerId WatchSurvivor(std::span<const Survivor> aChoices, PlayerId aCurrent, PlayerId aFirst, int aDirection)
{
    auto it = std::ranges::find(aChoices, aCurrent, &Survivor::player);
    if (it == aChoices.end())
        return aFirst;
    if (aDirection < 0)
        return it == aChoices.begin() ? aChoices.back().player : (--it)->player;
    if (aDirection > 0)
        return ++it == aChoices.end() ? aChoices.front().player : it->player;
    return aCurrent;
}

std::string RecoveryText(const DeathScreen& aScreen, bool aHost)
{
    switch (aScreen.stage)
    {
    case RecoveryStage::Waiting:
        return "The party has fallen. Waiting for the host to load a save. Press Enter to chat or type /leave.";
    case RecoveryStage::Wiped:
        return aHost ? "The party has fallen. Open the Journal and load a save."
                     : "The party has fallen. Waiting for the host to load a save.";
    case RecoveryStage::Fighting:
        return "You have fallen. The party is still fighting.";
    case RecoveryStage::Returning:
        return "Returning to the party.";
    case RecoveryStage::Counting:
        if (aScreen.seconds)
            return "You have fallen. Returning in " + std::to_string(aScreen.seconds) + " s.";
        break;
    }
    return "You have fallen.";
}
} // namespace Coop
