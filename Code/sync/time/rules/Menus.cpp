#include <algorithm>
#include <time/rules/Menus.h>

namespace Coop
{
namespace
{
bool Named(std::string_view aName, std::string_view aExpected)
{
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::ranges::equal(aName, aExpected, {}, fold, fold);
}
} // namespace

uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying, bool aSharedRest)
{
    // Keep engine-owned transitions intact. A slider is personal until a party rest owns it.
    if (!aPlaying || aName.empty() || Named(aName, "Main Menu") || Named(aName, "Loading Menu") ||
        Named(aName, "LoadWaitSpinner") || Named(aName, "Fader Menu") || Named(aName, "Mist Menu") ||
        (aSharedRest && Named(aName, "Sleep/Wait Menu")))
        return aFlags;
    return aFlags & ~kPauseFlags;
}

bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget)
{
    if (aTarget.gone || aTarget.handle != aWatch.opened.handle || (aTarget.dead && !aWatch.opened.dead))
        return true;
    // Distant scripted openings stay usable until the player or target moves farther away.
    return aTarget.distance > 400 && (aWatch.opened.distance <= 400 || aTarget.distance > aWatch.closest + 100);
}

MenuTarget MenuReference::Observe(uint32_t aHandle, bool aDead, float aDistance) const
{
    const bool separated = targetCell && playerCell && !sameCell && (targetInterior || playerInterior || !sameWorld);
    return {aHandle, !target || !player || disabled || deleted || separated, aDead, aDistance};
}

RestMessageStep DecideRestMessage(bool aActive, bool aUpdate, bool aHide, bool aForceHide, const RestMenu& aMenu)
{
    if (aUpdate)
        return aMenu.suppressUpdate ? RestMessageStep::Suppress : RestMessageStep::Native;
    if (aActive && (aHide || aForceHide) && aMenu.resting)
        return RestMessageStep::Cancel;
    return RestMessageStep::Native;
}

std::optional<bool> MenuModeOverride(bool aPlaying)
{
    if (aPlaying)
        return false;
    return {};
}

std::optional<bool> DecideMapAction(MapAction aAction, bool aPlaying, bool aModel, std::optional<bool> aOpen)
{
    if (aAction == MapAction::PlayerModel && aModel)
        return true;
    if (!aPlaying)
        return false;
    if (aAction == MapAction::RestoreModel)
        return true;
    // A missing model, a hide and a request to freeze all need the live map observation.
    return aOpen;
}

bool ClearLocalMap(bool aPlaying, bool aPaused)
{
    return aPlaying && !aPaused;
}

bool ConsumeMapUpdate(bool aPlaying, bool aPaused, bool aUpdate, bool aMapMessage)
{
    return ClearLocalMap(aPlaying, aPaused) && aUpdate && !aMapMessage;
}
} // namespace Coop
