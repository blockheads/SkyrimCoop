#include <join/rules/JoinFailure.h>

namespace Coop
{
JoinFailure DescribeFailure(JoinReason aReason, std::string_view aDetail)
{
    return {aReason, std::string(aDetail.empty() ? JoinReasonText(aReason) : aDetail)};
}

JoinFailure EntryFailure(EntryPhase aPhase, std::string_view aProblem)
{
    if (aPhase == EntryPhase::TimedOut)
        return DescribeFailure(JoinReason::TimedOut);
    if (aPhase == EntryPhase::Failed || aPhase == EntryPhase::Refused || !aProblem.empty())
        return DescribeFailure(JoinReason::TransferFailed, aProblem);
    return {};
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
