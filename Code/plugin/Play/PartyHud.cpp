#include <Play/PartyHud.h>
#include <Play/Runtime.h>
#include <death/rules/Spectating.h>
#include <game/Game.h>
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

std::vector<ChatCommand> PartyHud::Draw(Game* apGame, const JoinPanel& aPanel, std::vector<Ui::Intent>& aMenu)
{
    Ui::Content content;
    Say(m_reports.Poll());
    // Chat is also the way to invite somebody from your solo game.
    content.connected = apGame || Ready();
    if (apGame)
    {
        for (auto& job : apGame->Tools().DrainReports())
            Say(m_reports.Start(std::move(job), apGame));
        const auto screen = apGame->Life().Screen();
        if (screen.visible)
        {
            content.death.visible = true;
            content.death.waiting = apGame->Life().Waiting();
            content.death.status = RecoveryText(screen, apGame->HostItems() != nullptr);
            content.spectating = screen.watching != PlayerId{};
            if (content.spectating)
                content.death.name = apGame->Tools().Name(screen.watching);
        }
        else
            content.death.leashSeconds = apGame->Trips().LeashSeconds();
        for (auto& row : apGame->Tools().Roster())
            content.party.push_back({std::move(row.name), row.host, row.level, row.health});
        for (auto& line : apGame->Tools().DrainChat())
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
            if (apGame && apGame->AcceptingInput())
                apGame->Life().Cycle(cycle->direction);
            continue;
        }
        const auto* text = std::get_if<Ui::SubmitChat>(&input);
        if (!text)
        {
            aMenu.push_back(std::move(input));
            continue;
        }
        auto command = apGame ? apGame->Tools().Submit(text->text) : DecideCommand(text->text, false, false, {});
        if (command.action == ChatAction::Notify)
            Say(command.text);
        else if (command.action == ChatAction::Performance)
            Say(Performance());
        else if (command.action == ChatAction::Export)
            Say(m_reports.Start({.player = "player"}, nullptr));
        else if (apGame && command.action == ChatAction::Gather)
            apGame->Trips().Gather();
        else if (apGame && command.action == ChatAction::Leash)
            apGame->Trips().Leash(command.leash);
        else if (command.action != ChatAction::Ignore)
            commands.push_back(std::move(command));
    }
    return commands;
}
} // namespace Coop::Runtime
