#include <Play/PartyHud.h>
#include <Play/Runtime.h>
#include <death/rules/Spectating.h>
#include <game/NetworkGame.h>
#include <join/rules/JoinPanel.h>
#include <tools/rules/Chat.h>

namespace Coop::Runtime
{
void PartyHud::Clear()
{
    m_recent.clear();
}

void PartyHud::Say(std::string_view aMessage)
{
    if (!aMessage.empty())
        m_recent.push_back({{}, std::string(aMessage), true});
}

std::vector<ChatCommand> PartyHud::Draw(const NetworkGame* apNetwork, const JoinPanel& aPanel,
                                        std::vector<Ui::Intent>& aMenu)
{
    auto* game = apNetwork ? apNetwork->Playing() : nullptr;
    Ui::Content content;
    Say(m_reports.Poll());
    // Chat is also the way to invite somebody from your solo game.
    content.connected = game || Ready();
    if (game)
    {
        for (auto& job : game->Tools().DrainReports())
            Say(m_reports.Start(std::move(job), game));
        const auto screen = game->Life().Screen();
        if (screen.visible)
        {
            content.death.visible = true;
            content.death.waiting = game->Life().Waiting();
            content.death.status = RecoveryText(screen, game->HostItems() != nullptr);
            content.spectating = screen.watching != PlayerId{};
            if (content.spectating)
                content.death.name = game->Tools().Name(screen.watching);
        }
        else
            content.death.leashSeconds = game->Trips().LeashSeconds();
        for (auto& row : game->Tools().Roster())
            content.party.push_back({std::move(row.name), row.host, row.level, row.health});
        for (auto& line : game->Tools().DrainChat())
            m_recent.push_back({std::move(line.name), std::move(line.text), line.system, line.perished});
    }
    constexpr size_t kHistory = 100;
    if (m_recent.size() > kHistory)
        m_recent.erase(m_recent.begin(), m_recent.end() - kHistory);
    content.chat = m_recent;
    std::vector<ChatCommand> commands;
    for (auto& input : Presentation::Update(aPanel, std::move(content)))
    {
        if (const auto* cycle = std::get_if<Ui::CycleSpectator>(&input))
        {
            if (game && game->AcceptingInput())
                game->Life().Cycle(cycle->direction);
            continue;
        }
        const auto* text = std::get_if<Ui::SubmitChat>(&input);
        if (!text)
        {
            aMenu.push_back(std::move(input));
            continue;
        }
        auto command = game ? game->Tools().Submit(text->text) : DecideCommand(text->text, false, false, {});
        if (command.action == ChatAction::Notify)
            Say(command.text);
        else if (command.action == ChatAction::Performance)
        {
            for (const auto& line : Performance(apNetwork))
                Say(line);
        }
        else if (command.action == ChatAction::Export)
            Say(m_reports.Start({.player = "player"}, nullptr));
        else if (game && command.action == ChatAction::Gather)
            game->Trips().Gather();
        else if (game && command.action == ChatAction::Leash)
            game->Trips().Leash(command.leash);
        else if (command.action != ChatAction::Ignore)
            commands.push_back(std::move(command));
    }
    return commands;
}
} // namespace Coop::Runtime
