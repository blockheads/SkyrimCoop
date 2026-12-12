#pragma once
#include <join/rules/JoinPanel.h>

namespace Coop
{
struct JoinFailure
{
    JoinReason reason{};
    std::string message;
};

// Preserve the full comparison or native diagnostic for the panel's detail lines.
[[nodiscard]] JoinFailure DescribeFailure(JoinReason aReason, std::string_view aDetail = {});
[[nodiscard]] JoinFailure EntryFailure(EntryPhase aPhase, std::string_view aProblem);
[[nodiscard]] JoinFailure CharacterUnavailable();
[[nodiscard]] JoinFailure CharacterOccupied();
[[nodiscard]] JoinFailure HostBusy();
[[nodiscard]] JoinFailure HostLoadFailed();
} // namespace Coop
