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
// Why the host's link closed, by the code it closed with (kHostEnded) or by its silence.
inline constexpr uint32_t kHostEnded = 2;
[[nodiscard]] JoinReason LostHost(bool aPlaying, uint32_t aCode);
[[nodiscard]] JoinFailure EntryFailure(EntryPhase aPhase, std::string_view aProblem);
[[nodiscard]] std::string HostRefusalNotice(const JoinFailure& aFailure);
[[nodiscard]] std::string_view InterruptedJoinNotice() noexcept;
[[nodiscard]] JoinFailure CharacterUnavailable();
[[nodiscard]] JoinFailure CharacterOccupied();
[[nodiscard]] JoinFailure HostBusy();
} // namespace Coop
