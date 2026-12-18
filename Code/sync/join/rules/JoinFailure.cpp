#include <join/rules/JoinFailure.h>

namespace Coop
{
JoinFailure DescribeFailure(JoinReason aReason, std::string_view aDetail)
{
    return {aReason, std::string(aDetail.empty() ? JoinReasonText(aReason) : aDetail)};
}

JoinReason LostHost(bool aPlaying, uint32_t aCode)
{
    if (!aPlaying)
        return JoinReason::Unreachable;
    return aCode == kHostEnded ? JoinReason::HostLeft : JoinReason::LostConnection;
}

JoinFailure EntryFailure(EntryPhase aPhase, std::string_view aProblem)
{
    if (aPhase == EntryPhase::TimedOut)
        return DescribeFailure(JoinReason::TimedOut);
    if (aPhase == EntryPhase::Failed || aPhase == EntryPhase::Refused || !aProblem.empty())
        return DescribeFailure(JoinReason::TransferFailed, aProblem);
    return {};
}

std::string HostRefusalNotice(const JoinFailure& aFailure)
{
    // Native load details and instructions to retry belong to the guest.
    if (aFailure.reason == JoinReason::TimedOut)
        return "A guest couldn't join. The request timed out.";
    if (aFailure.reason == JoinReason::TransferFailed)
        return "A guest couldn't join. The world couldn't be saved, sent or loaded.";
    if (aFailure.reason == JoinReason::LostConnection)
        return "A guest couldn't join. The connection closed during entry.";
    // The guest's join panel shows the individual plugin differences. Host chat needs one line.
    const auto& text = aFailure.message;
    return "A guest couldn't join. " + text.substr(0, text.find('\n'));
}

std::string_view InterruptedJoinNotice() noexcept
{
    return "A guest couldn't join because you loaded a save.";
}

JoinFailure CharacterUnavailable()
{
    return {JoinReason::Refused, "This character is unavailable. Choose another character."};
}

JoinFailure CharacterOccupied()
{
    return {JoinReason::Refused, "This character is already playing or cannot enter the host's world."};
}

JoinFailure HostBusy()
{
    return {JoinReason::Refused, "The host is loading or the party is full. Try joining again."};
}
} // namespace Coop
