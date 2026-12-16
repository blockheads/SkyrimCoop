#include <Hooks/Handoff.h>

namespace
{
Hooks::THandOff s_pHandOff = nullptr;
Hooks::TTakeHandoff s_pTakeHandoff = nullptr;
Hooks::TReleaseHookSpace s_pReleaseSpace = nullptr;
} // namespace

void Hooks::SetHandoff(THandOff apHandOff, TTakeHandoff apTakeHandoff, TReleaseHookSpace apReleaseSpace) noexcept
{
    s_pHandOff = apHandOff;
    s_pTakeHandoff = apTakeHandoff;
    s_pReleaseSpace = apReleaseSpace;
}

bool Hooks::ReleaseHookSpace() noexcept
{
    return s_pReleaseSpace && s_pReleaseSpace();
}

void Hooks::HandOff(const char* acpKey, const std::string& acData)
{
    if (s_pHandOff)
        s_pHandOff(acpKey, acData);
}

std::optional<std::string> Hooks::TakeHandoff(const char* acpKey)
{
    return s_pTakeHandoff ? s_pTakeHandoff(acpKey) : std::nullopt;
}
