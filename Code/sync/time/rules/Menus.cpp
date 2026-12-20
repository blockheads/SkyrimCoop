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

RestAnswer AnswerRest(RestMessage aMessage, bool aCounting, bool aHeld)
{
    switch (aMessage)
    {
    case RestMessage::Update: return aHeld ? RestAnswer::Drop : RestAnswer::Native;
    case RestMessage::Hide: return aCounting ? RestAnswer::Cancel : RestAnswer::Native;
    case RestMessage::Key: return RestAnswer::Movie;
    case RestMessage::Other: break;
    }
    return RestAnswer::Native;
}

bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget)
{
    if (aTarget.gone || aTarget.handle != aWatch.opened.handle || (aTarget.dead && !aWatch.opened.dead))
        return true;
    // Distant scripted openings stay usable until the player or target moves farther away.
    return aTarget.distance > 400 && (aWatch.opened.distance <= 400 || aTarget.distance > aWatch.closest + 100);
}

bool FillSliders(bool aLive, bool aPending, bool aHeld)
{
    return aLive && aPending && !aHeld;
}
} // namespace Coop
