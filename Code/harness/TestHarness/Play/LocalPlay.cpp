#include <Messages/WorldMessages.h>
#include <TestHarness/Play/BaselineFixture.h>
#include <Opcodes.h>
#include <Play/CharacterMenu.h>
#include <Play/Online.h>
#include <Play/PartyHud.h>
#include <Play/PlaySession.h>
#include <Play/Reports.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/PairStatus.h>
#include <TestHarness/Play/Session.h>
#include <Wire/Archive.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Install.h>
#include <core/Profile.h>
#include <game/NetworkGame.h>
#include <join/rules/JoinPanel.h>
#include <optional>
#include <spdlog/spdlog.h>
#include <string_view>

namespace Coop::LocalPlay
{
namespace
{
std::unique_ptr<NetworkGame> s_session;
std::map<std::string, uint64_t> s_bytes;
CopyProgress s_motion;
// Keep evidence after a scenario reloads, changes worlds or leaves the session.
uint64_t s_timeouts{};
uint64_t s_seenTimeouts{};
WorldId s_waitWorld{};

void ObserveWaits()
{
    auto* game = s_session->Playing();
    const auto world = game ? game->World() : WorldId{};
    const auto count = game ? game->Actors().Waiting().timeouts : 0;
    if (world != s_waitWorld || count < s_seenTimeouts)
        s_seenTimeouts = 0;
    s_timeouts += count - s_seenTimeouts;
    s_seenTimeouts = count;
    s_waitWorld = world;
}
uint64_t s_objectStates{};
QuestSnapshot s_journal;
std::optional<Runtime::PlaySession> s_play;
constexpr uint64_t kHostAccount = 909, kGuestAccount = 707;

std::optional<Runtime::CharacterMenu> s_menu;
Runtime::PartyHud s_hud;
TestHarness::SessionPicker s_picker;
std::string s_problem;

void CountPacket(bool aRequest, std::string_view aBytes)
{
    Wire::Buffer::Reader reader(aBytes);
    WorldId world{};
    Wire::Read(reader, world);
    uint64_t opcode{};
    if (reader.Failed() || !reader.ReadBits(opcode, 8))
        return;
    if (aRequest ? opcode == kRequestActorSample : opcode == kNotifyActorSample)
    {
        ++s_motion.samples;
        s_motion.bytes += aBytes.size();
    }
    if (!aRequest && opcode == kNotifyObjectState)
        ++s_objectStates;
    const auto index = static_cast<unsigned>(opcode);
    auto& bytes = s_bytes[aRequest ? RequestName(index) : NotifyName(index)];
    if (!bytes && !aRequest && opcode == kNotifyEntry && s_session && s_session->Playing())
        spdlog::info("Story history at entry: {} grants", s_session->Playing()->StoryRewardCount());
    if (!bytes && aRequest && opcode == kRequestCharacterSheet)
        spdlog::info("First character sheet packet: {} bytes including envelope", aBytes.size());
    bytes += aBytes.size();
    if (!aRequest && opcode == kNotifyQuests)
    {
        NotifyQuests page;
        page.DeserializeRaw(reader);
        if (!reader.Failed() && page.snapshot)
        {
            s_journal.bytes += aBytes.size();
            ++s_journal.pages;
            s_journal.records += page.records.size();
            for (const auto& record : page.records)
                if (!record.roles.empty())
                    ++s_journal.withRoles;
            s_journal.history += page.history.size();
        }
    }
}

std::unique_ptr<NetworkGame> Open(bool aHost, bool aCreate = false)
{
    if (s_session || Runtime::OnlineBusy() || !CanStart(aCreate))
        return {};
    s_problem.clear();
    s_bytes.clear();
    s_motion = {};
    s_objectStates = 0;
    s_journal = {};
    s_hud.Clear();
    const auto other = aHost ? kGuestAccount : kHostAccount;
    auto ports = Runtime::Ports();
    if (!aHost)
        ports.saves = &TestHarness::BaselineGuestSaves();
    auto session = std::make_unique<NetworkGame>(ports, Native::ReadInstall(), [other](uint16_t) { return other; });
    session->ObservePackets([](const PacketView& aPacket) {
        Runtime::ObserveTraffic(aPacket);
        if (!aPacket.incoming)
            CountPacket(aPacket.request, aPacket.bytes);
    });
    return session;
}

JoinPanel ObserveMenu()
{
    if (!s_menu)
        return {};
    s_menu->Observe();
    auto facts = s_menu->Facts(RoomState::Connected);
    auto panel = DescribeJoin(facts);
    if (panel.state == JoinState::ChoosingCharacter)
    {
        const auto input = s_picker.Next(panel);
        if (input.action == JoinAction::Ignore)
        {
            s_problem = panel.message.empty() ? "The requested character was unavailable." : panel.message;
            Disconnect();
            return {};
        }
        s_menu->Respond(input);
        facts = s_menu->Facts(RoomState::Connected);
        panel = DescribeJoin(facts);
    }
    if (facts.reason != JoinReason::None && s_problem.empty())
    {
        s_problem = facts.message.empty() ? JoinReasonName(facts.reason) : facts.message;
        if (!facts.leaving)
            Disconnect();
    }
    return panel;
}
} // namespace

bool CanStart(bool aCreate)
{
    if (Runtime::Saves().ChangingWorld() || Native::Creation::Loading() || Native::ReadingItems())
        return false;
    return Native::Creation::MainMenu() ? aCreate : Runtime::Ready();
}

bool Creating()
{
    return s_menu && s_menu->Creating();
}

bool Active()
{
    return s_play.has_value();
}

uint16_t Host()
{
    auto session = Open(true);
    if (!session)
        return 0;
    auto& play = s_play.emplace(*session);
    const auto port = play.Host(kHostAccount);
    if (port)
        s_session = std::move(session);
    else
    {
        s_problem = play.Problem();
        s_play.reset();
    }
    return port;
}

bool Connect(const TestHarness::SessionRequest& aRequest)
{
    auto session = Open(false, aRequest.Creating());
    if (!session || !session->Connect(aRequest.port))
        return false;
    auto& play = s_play.emplace(*session);
    s_session = std::move(session);
    s_picker = TestHarness::SessionPicker(aRequest);
    s_menu.emplace(*s_session, play, Runtime::Creator()).Start(kGuestAccount);
    play.Joining(kGuestAccount);
    return true;
}

void Disconnect()
{
    TestHarness::StopPairStatus();
    if (s_menu)
        s_menu->Stop();
    else if (s_play)
        s_play->Leave();
}

const Motion* CurrentMotion()
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? &game->Movement() : nullptr;
}

void BetweenFrames()
{
    if (!s_play)
        return;
#if COOP_PROFILER
    static unsigned frames{};
    if (++frames % 30 == 0 && TracyIsConnected)
    {
        const auto line = Totals();
        PROFILE_PLOT("line sent", static_cast<int64_t>(line.SentBytes));
        PROFILE_PLOT("line received", static_cast<int64_t>(line.ReceivedBytes));
    }
#endif
    s_play->BetweenFrames(Creating());
    ObserveWaits();
    auto panel = ObserveMenu();
    const bool waiting = s_session->Playing() && s_session->Playing()->Life().Waiting() && !s_play->Leaving();
    if (waiting)
        panel = {.revision = panel.revision};
    std::vector<Ui::Intent> inputs;
    for (const auto& command : s_hud.Draw(s_session->InParty() || waiting ? s_session->Playing() : nullptr, panel, inputs))
        if (command.action == ChatAction::Leave)
            Disconnect();
    if (!s_play->Idle() || Creating())
        return;
    if (s_problem.empty())
        s_problem = s_play->Problem();
    spdlog::info("Local session closed: {}", s_problem);
    s_menu.reset();
    s_play.reset();
    s_session.reset();
}

bool Finish()
{
    Disconnect();
    BetweenFrames();
    return !s_session && s_hud.FinishReports();
}

bool Connecting()
{
    return s_session && (s_session->Connecting() || (s_session->Playing() && !s_session->InParty()));
}

DeathScreen ReadDeath()
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->Life().Screen() : DeathScreen{};
}

std::string Problem()
{
    return s_play && !s_play->Problem().empty() ? s_play->Problem() : s_problem;
}

bool Installed()
{
    return s_session && s_session->InParty() && s_session->Playing()->Loading() == LoadResult::Loaded;
}

PartyFollower FollowerStatus(ActorLife aBody)
{
    if (auto* game = s_session ? s_session->Playing() : nullptr)
        if (const auto* follower = game->Companions().FindMember(aBody))
            return *follower;
    return {};
}

Conversation ConversationStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Conversations().Current() : Conversation{};
}

std::shared_ptr<const InventoryView> InventoryStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Items().Status() : nullptr;
}

LandingCounts SpellCounts()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->SpellCounts() : LandingCounts{};
}

CombatLosses LostCombatWork()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return game ? game->LostCombatWork() : CombatLosses{};
}

bool PartyInCombat()
{
    return s_session && s_session->Playing() && s_session->Playing()->InCombat();
}

CopyWaits ReadCopyWaits()
{
    auto waits = s_session && s_session->Playing() ? s_session->Playing()->Actors().Waiting() : CopyWaits{};
    waits.timeouts = s_timeouts;
    return waits;
}

CopyProgress SentMotion()
{
    return s_session ? s_motion : CopyProgress{};
}

std::shared_ptr<const CopyView> ActorStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Actors().Status() : nullptr;
}

std::optional<BodyTrack> ReadBody(BodyId aId)
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    if (const auto* track = game ? game->Physics().Current(aId) : nullptr)
        return *track;
    return {};
}

ObjectProgress ReadObjects()
{
    const auto* game = s_session ? s_session->Playing() : nullptr;
    return {game ? game->CountObjects() : ObjectCounts{}, s_session ? s_objectStates : 0};
}

PairProgress ReadPair(ActorLife aVictim)
{
    auto* game = s_session ? s_session->Playing() : nullptr;
    const auto view = ActorStatus();
    if (!game || !view)
        return {};
    PairProgress progress{game->Kills().Totals(), game->Kills().Settled()};
    const auto* track = game->Movement().Current(aVictim.actor);
    if (track && track->latest.body == aVictim)
    {
        progress.guestFall = track->writer != view->host && !track->resting;
        progress.hostRest = track->writer == view->host && track->resting && track->latest.place.lying;
    }
    return progress;
}

std::vector<GraphTime> Played()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Graphs().Played() : std::vector<GraphTime>{};
}

QuestSnapshot ReadQuestSnapshot()
{
    return s_session ? s_journal : QuestSnapshot{};
}

std::map<std::string, uint64_t> SentBytes()
{
    return s_session ? s_bytes : std::map<std::string, uint64_t>{};
}

Net::WireTotals Totals()
{
    return s_session ? s_session->Totals() : Net::WireTotals{};
}
} // namespace Coop::LocalPlay
