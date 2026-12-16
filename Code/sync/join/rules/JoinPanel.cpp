#include <format>
#include <join/rules/JoinPanel.h>

namespace Coop
{
std::string_view SessionRefusal(bool aDeleteQueueReady, bool aPairHooksReady, uint32_t aMissingHooks) noexcept
{
    if (!aDeleteQueueReady)
        return "Co-op cannot track actor deletion. Check the plugin log and restart Skyrim before hosting or joining.";
    if (!aPairHooksReady)
        return "Co-op cannot track hits and deaths. Check the plugin log and restart Skyrim before hosting or joining.";
    if (aMissingHooks)
        return "Some required co-op hooks are missing. Check the plugin log and restart Skyrim before hosting or joining.";
    return {};
}

std::string SessionWarning(uint32_t aUnverifiedCallers)
{
    if (!aUnverifiedCallers)
        return {};
    return std::format("{} unverified engine site{}. Some co-op features are off. See the plugin log.",
                       aUnverifiedCallers, aUnverifiedCallers == 1 ? "" : "s");
}

std::string_view JoinStateName(JoinState aState) noexcept
{
    using enum JoinState;
    switch (aState)
    {
    case Idle:
        return "idle";
    case Hosting:
        return "hosting";
    case Connecting:
        return "connecting";
    case Checking:
        return "checking";
    case ChoosingCharacter:
        return "choosing_character";
    case CreatingCharacter:
        return "creating_character";
    case ReceivingWorld:
        return "receiving_world";
    case Loading:
        return "loading";
    case Joined:
        return "joined";
    case Leaving:
        return "leaving";
    case Refused:
        return "refused";
    case Ended:
        return "ended";
    }
    return {};
}

std::string_view JoinReasonName(JoinReason aReason) noexcept
{
    using enum JoinReason;
    switch (aReason)
    {
    case None:
        return "";
    case Refused:
        return "refused";
    case HostFailed:
        return "host_failed";
    case HostLoadFailed:
        return "host_load_failed";
    case HostResumeFailed:
        return "host_resume_failed";
    case Unreachable:
        return "unreachable";
    case WrongBuild:
        return "wrong_build";
    case WrongGame:
        return "wrong_game";
    case ModsDiffer:
        return "mods_differ";
    case Full:
        return "full";
    case CreationUnavailable:
        return "creation_unavailable";
    case CreationFailed:
        return "creation_failed";
    case TransferFailed:
        return "transfer_failed";
    case TimedOut:
        return "timed_out";
    case Ended:
        return "ended";
    case HostLeft:
        return "host_left";
    case LostConnection:
        return "lost_connection";
    }
    return {};
}

namespace
{
struct JoinStage
{
    JoinState state{};
    std::string_view message;
    JoinReason reason{};
};

JoinStage Notice(JoinReason aReason) noexcept
{
    using enum JoinReason;
    switch (aReason)
    {
    case None:
        return {};
    case Refused:
        return {JoinState::Refused, "The join didn't finish. Ask the host for another invite.", aReason};
    case HostFailed:
        return {JoinState::Refused, "Couldn't host a session. Check Steam and try again.", aReason};
    case HostLoadFailed:
        return {JoinState::Ended, "Skyrim could not load the save. The session ended. Load a game to host again.",
                aReason};
    case HostResumeFailed:
        return {JoinState::Ended, "Skyrim loaded the save, but SkyrimCoop could not prepare it for the party. "
                                  "The session ended. Host again to invite your friends.",
                aReason};
    case Unreachable:
        return {JoinState::Refused, "Couldn't reach the host's game. Check that the host is still playing.", aReason};
    case WrongBuild:
        return {JoinState::Refused, "Install the same SkyrimCoop build as the host.", aReason};
    case WrongGame:
        return {JoinState::Refused, "Install the same Skyrim and SKSE versions as the host.", aReason};
    case ModsDiffer:
        return {JoinState::Refused, "Match the host's plugins and load order.", aReason};
    case Full:
        return {JoinState::Refused, "The session is full.", aReason};
    case CreationUnavailable:
        return {JoinState::Refused, "Enable SkyrimCoopStart.esp and accept the invite again.", aReason};
    case CreationFailed:
        return {JoinState::Refused, "Character creation failed. Return to the main menu and try the invite again.",
                aReason};
    case TransferFailed:
        return {JoinState::Refused, "The host's world didn't arrive or didn't load. Try joining again.", aReason};
    case TimedOut:
        return {JoinState::Refused, "The host could not finish saving the world in time. Try joining again.", aReason};
    case Ended:
        return {JoinState::Ended, "The session ended. Join again through Steam.", aReason};
    case HostLeft:
        return {JoinState::Ended, "The host ended the session.", aReason};
    case LostConnection:
        return {JoinState::Ended, "Lost connection to the host.", aReason};
    }
    return {};
}

JoinStage Entering(EntryPhase aEntry, LoadResult aLoading) noexcept
{
    switch (aEntry)
    {
    case EntryPhase::Waiting:
        return {JoinState::ReceivingWorld, "Waiting for the host's game to save."};
    case EntryPhase::MissingBase:
    case EntryPhase::Transfer:
        if (aLoading == LoadResult::Refused || aLoading == LoadResult::Failed)
            return {JoinState::Refused, "Skyrim could not load the host's world. Try joining again.",
                    JoinReason::TransferFailed};
        if (aLoading != LoadResult::Playing)
            return {JoinState::Loading, "Loading the world..."};
        return {JoinState::ReceivingWorld, "Receiving the host's world..."};
    case EntryPhase::Installed:
        return {JoinState::Loading, "Arriving at the host..."};
    case EntryPhase::Ready:
        return {JoinState::Joined};
    case EntryPhase::Refused:
    case EntryPhase::Failed:
        return Notice(JoinReason::TransferFailed);
    case EntryPhase::TimedOut:
        return Notice(JoinReason::TimedOut);
    }
    return {};
}

JoinStage RoomStage(const JoinFacts& aFacts) noexcept
{
    using enum JoinState;
    if (aFacts.leaving)
        return {Leaving, aFacts.stalled ? "Quit to Skyrim's main menu to finish leaving the session."
                                        : "Leaving the session..."};
    // A host can be playing while different guests are refused, choosing or arriving.
    if (aFacts.room == RoomState::Creating || aFacts.room == RoomState::Hosting)
        return {Hosting};
    if (aFacts.room == RoomState::Failed)
        return Notice(aFacts.hasGame && aFacts.entry == EntryPhase::Ready ? JoinReason::LostConnection
                                                                          : JoinReason::Unreachable);
    if (aFacts.creating)
        return {CreatingCharacter};
    if (aFacts.room == RoomState::Idle)
        return {Idle};
    if (aFacts.room != RoomState::Connected)
        return {Connecting, "Connecting to the host's game..."};

    if (aFacts.hasGame)
        return Entering(aFacts.entry, aFacts.loading);
    if (aFacts.hasOffer)
        return {ChoosingCharacter};
    if (aFacts.choiceSent)
        return {ReceivingWorld, "Waiting for the host to accept your character..."};
    return {Checking, "Checking your install..."};
}

std::string Source(CharacterSourceRow aSource, std::string_view aHost)
{
    switch (aSource)
    {
    case CharacterSourceRow::Host:
        return aHost.empty() ? "Last seen in the host's world" : std::format("Last seen in {}'s world", aHost);
    case CharacterSourceRow::Local:
        return "Your character";
    case CharacterSourceRow::Current:
        return "The character you came with";
    case CharacterSourceRow::Created:
        return "Your new character";
    }
    return {};
}

void DescribeNotice(JoinPanel& aPanel, const JoinFacts& aFacts, std::string_view aMessage)
{
    aPanel.visible = !aFacts.creating && aFacts.dismissed != aFacts.revision;
    aPanel.back = JoinAction::Dismiss;
    // DescribeMismatch sends the sentence and its details as one newline-separated answer.
    auto text = aFacts.message.empty() ? aMessage : aFacts.message;
    auto end = text.find('\n');
    aPanel.message = text.substr(0, end);
    while (end != std::string_view::npos)
    {
        text.remove_prefix(end + 1);
        end = text.find('\n');
        if (const auto line = text.substr(0, end); !line.empty())
            aPanel.details.emplace_back(line);
    }
    aPanel.details.insert(aPanel.details.end(), aFacts.details.begin(), aFacts.details.end());
}
} // namespace

std::string_view JoinReasonText(JoinReason aReason) noexcept
{
    return Notice(aReason).message;
}

JoinPanel DescribeJoin(const JoinFacts& aFacts)
{
    using enum JoinState;
    auto stage = RoomStage(aFacts);
    // A local refusal can cover a live picker. Commands still belong to the underlying room.
    if (aFacts.reason != JoinReason::None && stage.state != Hosting && stage.state != Leaving)
        stage = Notice(aFacts.reason);
    JoinPanel panel{.revision = aFacts.revision,
                    .state = stage.state,
                    .reason = stage.reason,
                    .readingItems = aFacts.readingItems,
                    .stalled = aFacts.stalled};
    switch (stage.state)
    {
    case Idle:
    case Hosting:
    case Joined:
    case CreatingCharacter:
        return panel;
    case Refused:
    case Ended:
        DescribeNotice(panel, aFacts, stage.message);
        return panel;
    case ChoosingCharacter:
        panel.back = JoinAction::Cancel;
        panel.choices.reserve(aFacts.rows.size() + 1);
        for (const auto& row : aFacts.rows)
            panel.choices.push_back(
                {std::format("{}, level {}", row.shown.name, row.shown.level), Source(row.source, aFacts.host), row});
        panel.choices.push_back({"New character", "Make one in the character creator", std::nullopt});
        break;
    case ReceivingWorld:
        if (aFacts.inGame || aFacts.mainMenu)
            panel.back = JoinAction::Cancel;
        if (aFacts.hasGame && aFacts.entry == EntryPhase::Transfer && aFacts.progress >= 0.f && aFacts.progress <= 1.f)
            panel.progress = aFacts.progress;
        break;
    case Connecting:
    case Checking:
    case Loading:
    case Leaving:
        break;
    }
    panel.visible = !aFacts.creating;
    panel.message = aFacts.message.empty() || aFacts.leaving ? stage.message : aFacts.message;
    if (stage.state == ChoosingCharacter && aFacts.unverifiedCallers)
    {
        if (!panel.message.empty())
            panel.message += ' ';
        panel.message += SessionWarning(aFacts.unverifiedCallers);
    }
    return panel;
}

JoinControls DecideJoinControls(const JoinPanel& aPanel, bool aBlockingMenu) noexcept
{
    // Skyrim owns modal input. A stalled departure still needs its quit menu.
    if (aBlockingMenu || aPanel.readingItems || aPanel.stalled)
        return {};
    using enum JoinState;
    switch (aPanel.state)
    {
    case ReceivingWorld:
        return {.guardGuest = true, .cancelWait = aPanel.back == JoinAction::Cancel};
    case ChoosingCharacter: // A pick can commit after the panel was published.
    case CreatingCharacter:
    case Loading:
    case Leaving:
        return {.guardGuest = true};
    default:
        return {};
    }
}

JoinDecision DecideJoinAction(const JoinPanel& aCurrent, uint64_t aRevision, std::optional<size_t> aRow)
{
    if (!aCurrent.visible || aCurrent.readingItems || aCurrent.revision != aRevision)
        return {};
    if (!aRow)
        return {aCurrent.back, {}, {}, aRevision};
    if (*aRow >= aCurrent.choices.size())
        return {};
    const auto& choice = aCurrent.choices[*aRow];
    if (choice.character)
        return {JoinAction::Choose, choice.character, {}, aRevision};
    return {JoinAction::Create, {}, {}, aRevision};
}

JoinDecision DecideJoinCommand(const JoinFacts& aFacts, JoinCommand aCommand) noexcept
{
    using enum JoinAction;
    const auto state = RoomStage(aFacts).state;
    const bool hosting = state == JoinState::Hosting;
    // A seated guest receives another world when the host loads. The seat survives that transfer.
    const bool guest = state == JoinState::Joined ||
                       (aFacts.hasGame && (state == JoinState::ReceivingWorld || state == JoinState::Loading));
    if (state == JoinState::Leaving)
        return {};
    const bool available = aFacts.room == RoomState::Idle || aFacts.room == RoomState::Failed;
    if (aCommand != JoinCommand::Leave)
    {
        if (aFacts.creating)
            return {Notify, {}, "Finish character creation before sending or accepting an invite."};
        if (state == JoinState::ChoosingCharacter)
            return {Notify, {}, "Pick a character or cancel this join before sending or accepting an invite."};
        if (!available && !hosting && !guest)
            return {Notify, {}, "Wait for the current join to finish before sending or accepting an invite."};
    }

    switch (aCommand)
    {
    case JoinCommand::Leave:
        if (state == JoinState::Loading)
            return {Notify, {}, "Wait for the world to load, then use /leave."};
        // A failed transfer already ends entry, even while the connection is closing.
        if (available || state == JoinState::Refused)
            return {};
        return {hosting || state == JoinState::Joined ? Leave : Cancel};
    case JoinCommand::Invite:
        if (aFacts.room == RoomState::Creating)
            return {Notify, {}, "Steam is opening the lobby. Try this invite again when it's ready."};
        if (hosting)
            return {Invite};
        if (guest)
            return {Notify, {}, "Ask the host to invite your friend."};
        if (!aFacts.inGame)
            return {Notify, {}, "Start or load your own game before inviting a friend."};
        return {HostThenInvite};
    case JoinCommand::Join:
        if (guest)
            return {Notify, {}, "Leave your current session before joining another."};
        if (hosting && aFacts.hasGuests)
            return {Notify, {}, "Friends are in your game. End your session before joining another."};
        return {hosting ? LeaveThenJoin : Join};
    }
    return {};
}

PartyPanel ShowParty(const JoinFacts& aFacts, bool aParty, bool aWaiting, bool aLeaving)
{
    if (aWaiting && !aLeaving)
        return {{.revision = aFacts.revision}, true, false};
    return {DescribeJoin(aFacts), aParty, true};
}

JoinReason EndedReason(JoinReason aMenu, JoinReason aNetwork, std::string_view aProblem)
{
    if (aMenu != JoinReason::None || aProblem.empty())
        return JoinReason::None;
    return aNetwork == JoinReason::None ? JoinReason::Ended : aNetwork;
}

SendInvite NextInvite(std::optional<uint64_t> aFriend, RoomState aState)
{
    if (!aFriend || aState != RoomState::Hosting)
        return SendInvite::Wait;
    return *aFriend ? SendInvite::Direct : SendInvite::Overlay;
}

std::string_view InviteResult(SendInvite aAction, bool aSent)
{
    if (aAction == SendInvite::Direct)
        return aSent ? "Steam invite sent." : "Steam couldn't send that invite.";
    if (aAction == SendInvite::Overlay && !aSent)
        return "Steam couldn't open the overlay. Use /invite with your friend's full Steam name.";
    return {};
}
} // namespace Coop
