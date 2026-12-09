#include <Bridges/PapyrusService.h>
#include <Hooks/Handoff.h>

namespace
{
constexpr char kHandoffKey[] = "papyrus_natives";
} // namespace

namespace PapyrusNatives
{
void HandOff() noexcept
{
    Hooks::HandOff(kHandoffKey, Lines());
}

// "<namespace>::<name> <address>" lines.
void TakeHandOff() noexcept
{
    const auto cHandoff = Hooks::TakeHandoff(kHandoffKey);
    if (!cHandoff)
        return;
    spdlog::info("Papyrus natives from the previous load: {}", AddLines(*cHandoff));
}
} // namespace PapyrusNatives
