#include <Forms/TESRace.h>
#include <Opcodes.h>
#include <Play/CharacterMenu.h>
#include <Play/Online.h>
#include <Play/PartyHud.h>
#include <Play/PlaySession.h>
#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/Session.h>
#include <Wire/Archive.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Install.h>
#include <adapters/Saves/Profile.h>
#include <adapters/Saves/Talents.h>
#include <algorithm>
#include <core/Profile.h>
#include <game/NetworkGame.h>
#include <join/rules/JoinPanel.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <spdlog/spdlog.h>
#include <string_view>

namespace Coop::LocalPlay
{
namespace
{
std::unique_ptr<NetworkGame> s_session;
std::map<std::string, uint64_t> s_bytes;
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
    if (!reader.Failed() && reader.ReadBits(opcode, 8))
        s_bytes[aRequest ? RequestName(static_cast<unsigned>(opcode)) : NotifyName(static_cast<unsigned>(opcode))] +=
            aBytes.size();
}

std::unique_ptr<NetworkGame> Open(bool aHost, bool aCreate = false)
{
    if (s_session || Runtime::OnlineBusy() || !CanStart(aCreate))
        return {};
    s_problem.clear();
    s_bytes.clear();
    s_hud.Clear();
    const auto other = aHost ? kGuestAccount : kHostAccount;
    auto session =
        std::make_unique<NetworkGame>(Runtime::Ports(), Native::ReadInstall(), [other](uint16_t) { return other; });
    session->ObserveSent(&CountPacket);
    return session;
}

// Admission packets bypass ObserveSent. Sample on the same frame as the pick, before any host load.
void ObserveNative(std::string_view aPhase)
{
    using Json = nlohmann::json;
    Json result{{"phase", aPhase}, {"ok", false}};
    CharacterSheet learned;
    auto* player = PlayerCharacter::Get();
    if (Native::PlayerAlive().has_value() && !Native::ReadingItems() && !Native::Creation::RaceMenu() && player &&
        player->baseForm && player->race && Native::ReadLearned(*player, learned))
    {
        std::ranges::sort(learned.spells);
        std::vector<uint64_t> worn;
        int64_t gold{};
        for (const auto& [item, count] : Native::ReadBag())
        {
            if (item.base == kGold)
                gold += count;
            if (item.worn || item.wornLeft)
                worn.push_back(static_cast<uint64_t>(item.base));
        }
        const auto* name = player->baseForm->GetName();
        result["ok"] = true;
        result["name"] = name ? name : "";
        result["level"] = player->GetLevel();
        result["race"] = player->race->formID;
        result["perks"] = learned.perks;
        result["spells"] = learned.spells;
        result["gold"] = gold;
        result["worn"] = worn.size();
        result["worn_ids"] = worn;
    }
    spdlog::info("creation_native {}", result.dump(-1, ' ', false, Json::error_handler_t::replace));
}

JoinPanel ObserveMenu()
{
    if (!s_menu)
        return {};
    const bool creating = s_menu->Creating();
    s_menu->Observe();
    auto facts = s_menu->Facts(RoomState::Connected);
    if (creating && facts.choiceSent)
        ObserveNative("captured");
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
        if (input.action == JoinAction::Create)
            ObserveNative("before");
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

bool Connect(uint16_t aPort, bool aCreate)
{
    auto session = Open(false, aCreate);
    if (!session || !session->Connect(aPort))
        return false;
    auto& play = s_play.emplace(*session);
    s_session = std::move(session);
    s_picker = TestHarness::SessionPicker(aCreate);
    s_menu.emplace(*s_session, play, Runtime::Creator()).Start(kGuestAccount);
    play.Joining(kGuestAccount);
    return true;
}

void Disconnect()
{
    if (s_menu)
        s_menu->Stop();
    else if (s_play)
        s_play->Leave();
}

void Update()
{
    // The VM callback can run on a worker. The main loop owns the local session.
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
}

void BetweenFrames()
{
    if (!s_play)
        return;
    s_play->BetweenFrames(Creating());
    const auto panel = ObserveMenu();
    std::vector<Ui::Intent> inputs;
    for (const auto& command : s_hud.Draw(s_session->InParty() ? s_session->Playing() : nullptr, panel, inputs))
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
    return !s_session;
}

bool Connecting()
{
    return s_session && (s_session->Connecting() || (s_session->Playing() && !s_session->InParty()));
}

std::string Problem()
{
    return s_play && !s_play->Problem().empty() ? s_play->Problem() : s_problem;
}

bool Installed()
{
    return s_session && s_session->InParty() && s_session->Playing()->Loading() == LoadResult::Loaded;
}

std::shared_ptr<const InventoryView> InventoryStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Items().Status() : nullptr;
}

std::shared_ptr<const CopyView> ActorStatus()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Actors().Status() : nullptr;
}

std::vector<GraphTime> Played()
{
    return s_session && s_session->Playing() ? s_session->Playing()->Graphs().Played() : std::vector<GraphTime>{};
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
