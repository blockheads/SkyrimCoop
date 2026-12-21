#include <mounts/rules/CopyExit.h>

namespace Coop
{
SitWrite DecideSitWrite(std::optional<uint32_t> aAwaitedCell, uint8_t aShown, uint8_t aReplayed, bool aNear,
                        uint32_t aCell)
{
    if (!aAwaitedCell)
        return SitWrite::Write;
    // A finished exit, another cell or an offscreen copy (42835 writes a plain 0 there too).
    if (aShown == 0 || *aAwaitedCell != aCell || !aNear)
        return SitWrite::Release;
    if (aReplayed == 0)
        return SitWrite::Defer;
    // Its owner still leaving keeps the wait; any other sit is a newer seat.
    return aReplayed == aShown ? SitWrite::Write : SitWrite::Release;
}

bool FinishesExit(const CopyExit& aExit, const ExitReading& aNow)
{
    // The same life, model and cell, still in the seat it left: any other sit is a native exit or a newer seat.
    return aNow.key == aExit.key && aNow.cell == aExit.cell && aNow.sit == aExit.sit && aNow.sit != 0 &&
           aNow.highProcess;
}
} // namespace Coop
