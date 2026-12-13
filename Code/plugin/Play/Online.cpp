#include <Hooks/FunctionHook.h>
#include <Intercepts/Actors.h>
#include <Intercepts/Pairs.h>
#include <Play/CharacterMenu.h>
#include <Play/Online.h>
#if COOP_TEST_HARNESS
#include <Play/OnlineObserver.h>
#endif
#include <Play/PartyHud.h>
#include <Play/Reports.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <PluginOwner.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/Install.h>
#include <adapters/Steam/Steam.h>
#include <game/Game.h>
#include <join/rules/Friends.h>
#include <join/rules/JoinPanel.h>

namespace Coop::Runtime
{
namespace
{
class Online
{
  public:
    explicit Online(NewCharacter& aCreator)
        : m_visit(m_steam, Ports(), Native::ReadInstall()), m_play(m_visit), m_menu(m_visit.Network(), m_play, aCreator)
    {
        m_visit.Network().ObservePackets(&ObserveTraffic);
    }

    void Frame();
    [[nodiscard]] bool Busy() const
    {
        return !m_play.Idle() || m_menu.Creating() || m_nextLobby;
    }
    [[nodiscard]] bool Stop();

  private:
    void Join(uint64_t aLobby);
    void Invite(std::string_view aName);
    void ShowInvite();
    void Command(const ChatCommand& aCommand);
    void Draw();

    Native::Steam m_steam;
    Visit m_visit;
    PlaySession m_play;
    CharacterMenu m_menu;
    PartyHud m_hud;
    uint64_t m_nextLobby{};
    std::optional<uint64_t> m_friend;
};

NewCharacter s_creator;
PluginOwner<Online> s_online;

void Online::Join(uint64_t aLobby)
{
    if (const auto problem = SessionProblem(); !problem.empty())
        return m_menu.Notice(JoinReason::Refused, problem);
    const auto facts = m_menu.Facts(m_visit.Room().GetStatus().state);
    const auto decision = DecideJoinCommand(facts, JoinCommand::Join);
    switch (decision.action)
    {
    case JoinAction::LeaveThenJoin:
        m_nextLobby = aLobby;
        m_play.Leave();
        break;
    case JoinAction::Join: {
        const auto account = m_steam.GetUserId();
        m_menu.Start(account);
        m_hud.Clear();
        if (account && m_visit.Join(aLobby))
            m_play.Joining(account);
        else
            m_menu.Notice(JoinReason::Unreachable, m_visit.Problem());
        break;
    }
    case JoinAction::Notify:
        m_hud.Say(decision.notice);
        break;
    default:
        break;
    }
}

void Online::Invite(std::string_view aName)
{
    if (const auto problem = SessionProblem(); !problem.empty())
        return m_menu.Notice(JoinReason::HostFailed, problem);
    const auto facts = m_menu.Facts(m_visit.Room().GetStatus().state);
    const auto decision = DecideJoinCommand(facts, JoinCommand::Invite);
    if (decision.action == JoinAction::Notify)
        return m_hud.Say(decision.notice);
    if (decision.action != JoinAction::Invite && decision.action != JoinAction::HostThenInvite)
        return;
    const auto account = m_steam.GetUserId();
    if (!account)
        return m_hud.Say("Sign into Steam to invite a friend.");
    uint64_t user{};
    if (!aName.empty())
    {
        const auto friends = m_steam.GetFriends();
        if (!friends)
            return m_hud.Say("Steam couldn't open your friends list.");
        user = FindSteamFriend(*friends, aName);
        if (!user)
            return m_hud.Say("Use your friend's exact Steam name or open the invite overlay with /steam.");
    }
    if (decision.action == JoinAction::HostThenInvite)
    {
        m_menu.Start(account);
        if (!m_play.Host(account))
            return m_menu.Notice(JoinReason::HostFailed, m_play.Problem());
        // Hosts never see the picker. Only starting a party adds this local line.
        m_hud.Say(SessionWarning(facts.unverifiedCallers));
    }
    m_friend = user;
}

void Online::ShowInvite()
{
    const auto& status = m_visit.Room().GetStatus();
    if (!m_friend || status.state != RoomState::Hosting)
        return;
    const auto user = *m_friend;
    m_friend.reset();
    if (user)
        m_hud.Say(m_visit.Room().Invite(user) ? "Steam invite sent." : "Steam couldn't send that invite.");
    else if (!m_steam.OpenInviteOverlay(status.lobby))
        m_hud.Say("Steam couldn't open the overlay. Use /invite with your friend's full Steam name.");
}

void Online::Command(const ChatCommand& aCommand)
{
    switch (aCommand.action)
    {
    case ChatAction::Invite:
        return Invite(aCommand.text);
    case ChatAction::Steam:
        return Invite({});
    case ChatAction::Leave: {
        const auto facts = m_menu.Facts(m_visit.Room().GetStatus().state);
        const auto action = DecideJoinCommand(facts, JoinCommand::Leave).action;
        if (action == JoinAction::Leave || action == JoinAction::Cancel)
            m_menu.Stop();
        break;
    }
    default:
        break;
    }
}

void Online::Draw()
{
    const auto& network = m_visit.Network();
    const bool waiting = network.Playing() && network.Playing()->Life().Waiting() && !m_play.Leaving();
    const auto* session = network.InParty() || waiting ? &network : nullptr;
    const auto& room = m_visit.Room();
    auto panel = DescribeJoin(m_menu.Facts(room.GetStatus().state));
    if (waiting)
        panel = {.revision = panel.revision};
#if COOP_TEST_HARNESS
    if (const auto observe = g_onlineObserver.load())
        observe(m_steam, room, network, panel);
#endif
    std::vector<Ui::Intent> inputs;
    for (const auto& command : m_hud.Draw(session, panel, inputs))
        Command(command);
    if (waiting)
        return;
    // A pick can replace the offer. Check against the current revision before every subsequent action.
    for (const auto& input : inputs)
    {
        const auto current = DescribeJoin(m_menu.Facts(m_visit.Room().GetStatus().state));
        if (const auto* pick = std::get_if<Ui::PickCharacter>(&input))
            m_menu.Respond(DecideJoinAction(current, pick->revision, pick->row));
        else if (const auto* back = std::get_if<Ui::Back>(&input))
            m_menu.Respond(DecideJoinAction(current, back->revision, {}));
    }
}

void Online::Frame()
{
    const bool active = !m_play.Idle();
    m_play.BetweenFrames(m_menu.Creating());
    m_menu.Observe();
    if (active && m_play.Idle())
    {
        m_hud.Clear();
        m_friend.reset();
        if (m_menu.Reason() == JoinReason::None && !m_play.Problem().empty())
            m_menu.Notice(m_visit.Network().Reason() == JoinReason::None ? JoinReason::Ended
                                                                         : m_visit.Network().Reason(),
                          m_play.Problem());
    }
    if (m_nextLobby && m_play.Idle())
        Join(std::exchange(m_nextLobby, 0));
    for (const auto lobby : m_play.Invites())
        Join(lobby);
    ShowInvite();
    Draw();
}

bool Online::Stop()
{
    if (!m_hud.FinishReports())
        return false;
    if (!Busy())
        return true;
    m_nextLobby = 0;
    m_menu.Stop();
    return !Busy();
}
} // namespace

std::string_view SessionProblem() noexcept
{
    const auto missing = Hooks::FunctionHookManager::GetInstance().MissingHooks();
    return SessionRefusal(Hooks::DeleteQueueReady(), Hooks::PairHooksReady(), missing);
}

NewCharacter& Creator()
{
    return s_creator;
}

void InstallOnline()
{
    s_creator.Install();
    Presentation::Initialize();
}

void OnlineFrame()
{
    if (!s_online && (Native::MainMenuOpen() || Ready()))
        s_online = MakePluginOwner<Online>(s_creator);
    if (s_online)
        s_online->Frame();
    else
    {
        Saves().Pump(nullptr);
        DrainSaves();
    }
}

bool OnlineBusy()
{
    return s_online && s_online->Busy();
}

const char* PrepareUnload()
{
    if (s_online && !s_online->Stop())
        return "online departure or report export";
    if (!s_creator.Finish())
        return "character creation";
    // Either session's last frame can start an image read. Keep pumping until it collects it.
    if (!Saves().Idle())
        return "the final save or load";
    if (!FinishNativeJobs())
        return "actor, mount, pair or animation cleanup";
    // Closing admission to UI callbacks is the last operation that can require another frame.
    if (!Presentation::Shutdown())
        return "render or input callbacks";
    s_creator.Uninstall();
    s_online.reset();
    return nullptr;
}
} // namespace Coop::Runtime
