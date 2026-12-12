#include <format>
#include <join/rules/JoinPanel.h>

namespace Coop
{
namespace
{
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

JoinPanel Progress(const JoinFacts& aFacts, std::string_view aState, std::string_view aMessage = {})
{
    JoinPanel panel{.revision = aFacts.revision, .visible = true};
    panel.state = aState;
    panel.message = aFacts.message.empty() ? aMessage : aFacts.message;
    return panel;
}

JoinPanel Notice(const JoinFacts& aFacts, std::string_view aReason, std::string_view aMessage)
{
    JoinPanel panel{.revision = aFacts.revision, .visible = !aFacts.creating && aFacts.dismissed != aFacts.revision};
    panel.state = aFacts.stage == JoinStage::Ended ? "ended" : "refused";
    panel.back = JoinAction::Dismiss;
    panel.reason = aFacts.reason.empty() ? aReason : aFacts.reason;
    // DescribeMismatch sends the sentence and its details as one newline-separated answer.
    auto text = aFacts.message.empty() ? aMessage : aFacts.message;
    auto end = text.find('\n');
    panel.message = text.substr(0, end);
    while (end != std::string_view::npos)
    {
        text.remove_prefix(end + 1);
        end = text.find('\n');
        if (const auto line = text.substr(0, end); !line.empty())
            panel.details.emplace_back(line);
    }
    panel.details.insert(panel.details.end(), aFacts.details.begin(), aFacts.details.end());
    return panel;
}

JoinPanel Entering(const JoinFacts& aFacts)
{
    switch (aFacts.entry)
    {
    case EntryPhase::Waiting:
        return Progress(aFacts, "receiving_world", "Waiting for the host's game to save. Joining as soon as it can.");
    case EntryPhase::Transfer: {
        if (aFacts.loading == LoadResult::Refused || aFacts.loading == LoadResult::Failed)
            return Notice(aFacts, "transfer_failed", "Skyrim could not load the host's world. Try joining again.");
        if (aFacts.loading != LoadResult::Playing)
            return Progress(aFacts, "loading", "Loading the world...");
        auto panel = Progress(aFacts, "receiving_world", "Receiving the host's world...");
        if (aFacts.progress >= 0.f && aFacts.progress <= 1.f)
            panel.progress = aFacts.progress;
        return panel;
    }
    case EntryPhase::Installed:
        return Progress(aFacts, "loading", "Arriving beside the host...");
    case EntryPhase::Ready:
        return {.revision = aFacts.revision, .state = "joined"};
    case EntryPhase::Refused:
    case EntryPhase::Failed:
        return Notice(aFacts, "transfer_failed", "The host's world didn't arrive or didn't load. Try joining again.");
    case EntryPhase::TimedOut:
        return Notice(aFacts, "timed_out", "The host could not finish saving the world in time. Try joining again.");
    }
    return {};
}
} // namespace

JoinPanel DescribeJoin(const JoinFacts& aFacts)
{
    if (aFacts.creating && aFacts.stage != JoinStage::Refused && aFacts.stage != JoinStage::Ended)
        return {.revision = aFacts.revision, .state = "creating_character"};

    switch (aFacts.stage)
    {
    case JoinStage::Idle:
        return {.revision = aFacts.revision};
    case JoinStage::Hosting:
        return {.revision = aFacts.revision, .state = "hosting"};
    case JoinStage::Joined:
        return {.revision = aFacts.revision, .state = "joined"};
    case JoinStage::Joining:
        return Progress(aFacts, "connecting", "Connecting to the host's game...");
    case JoinStage::Checking:
        return Progress(aFacts, "checking", "Checking your install...");
    case JoinStage::Choosing: {
        auto panel = Progress(aFacts, "choosing_character");
        panel.back = JoinAction::Cancel;
        panel.choices.reserve(aFacts.rows.size() + 1);
        for (const auto& row : aFacts.rows)
            panel.choices.push_back(
                {std::format("{}, level {}", row.shown.name, row.shown.level), Source(row.source, aFacts.host), row});
        panel.choices.push_back({"New character", "Make one in the character creator", std::nullopt});
        return panel;
    }
    case JoinStage::Entering:
        return Entering(aFacts);
    case JoinStage::Reconnecting:
        return Progress(aFacts, "reconnecting", "Lost connection to the host. Reconnecting...");
    case JoinStage::Leaving:
        return Progress(aFacts, "leaving", "Leaving the session...");
    case JoinStage::Refused:
        if (aFacts.reason == "creation_failed")
            return Notice(aFacts, "creation_failed",
                          "Character creation failed. Return to the main menu and try the invite again.");
        return Notice(aFacts, "refused", "The join didn't finish. Ask the host for another invite.");
    case JoinStage::Ended:
        if (aFacts.reason == "host_left")
            return Notice(aFacts, "host_left", "The host ended the session.");
        return Notice(aFacts, "ended", "The session ended. Join again through Steam.");
    }
    return {};
}

JoinDecision DecideJoinAction(const JoinPanel& aCurrent, uint64_t aRevision, std::optional<size_t> aRow)
{
    if (!aCurrent.visible || aCurrent.revision != aRevision)
        return {};
    if (!aRow)
        return {aCurrent.back};
    if (*aRow >= aCurrent.choices.size())
        return {};
    const auto& choice = aCurrent.choices[*aRow];
    if (choice.character)
        return {JoinAction::Choose, choice.character};
    return {JoinAction::Create};
}

JoinDecision DecideJoinCommand(const JoinFacts& aFacts, JoinCommand aCommand) noexcept
{
    using enum JoinAction;
    const bool hosting = aFacts.stage == JoinStage::Hosting;
    const bool guest =
        aFacts.stage == JoinStage::Joined || (aFacts.stage == JoinStage::Entering && aFacts.entry == EntryPhase::Ready);
    const bool outside =
        aFacts.stage == JoinStage::Idle || aFacts.stage == JoinStage::Refused || aFacts.stage == JoinStage::Ended;
    if (aFacts.stage == JoinStage::Leaving)
        return {};
    if (aCommand != JoinCommand::Leave && (aFacts.creating || (!outside && !hosting && !guest)))
        return {};

    switch (aCommand)
    {
    case JoinCommand::Leave:
        if (outside)
            return {};
        return {hosting || guest ? Leave : Cancel};
    case JoinCommand::Invite:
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
} // namespace Coop
