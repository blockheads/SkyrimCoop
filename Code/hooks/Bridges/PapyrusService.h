#pragma once

#include <Misc/PapyrusNatives.h>

// Hot reload: natives register once at boot, so the next load gets them from this one.
namespace PapyrusNatives
{
void HandOff() noexcept;
void TakeHandOff() noexcept;
} // namespace PapyrusNatives
