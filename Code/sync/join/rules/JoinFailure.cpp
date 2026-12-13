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

std::string HostRefusalNotice(const JoinFailure& aFailure)
{
    // The guest's join panel shows the individual plugin differences. Host chat needs one line.
    const auto& text = aFailure.message;
    return "A guest couldn't join. " + text.substr(0, text.find('\n'));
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
