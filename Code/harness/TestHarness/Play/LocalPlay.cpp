#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <TestHarness/Play/LocalPlay.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Install.h>
#include <chrono>
#include <core/Profile.h>
#include <harness/TestHarness/Play/LocalSession.h>
#include <join/rules/Picker.h>
#include <spdlog/spdlog.h>

namespace Coop::LocalPlay
{
namespace
{
std::unique_ptr<LocalSession> s_session;
bool s_reading{};
uint64_t s_world{};

std::optional<Character> s_traveler;
std::string s_problem;

std::unique_ptr<LocalSession> Open(bool aTransfer, bool aHost)
{
    s_problem.clear();
    s_traveler.reset();
    if (s_session || !Runtime::Ready() || Native::ReadingItems())
        return {};
    if (!aTransfer)
        return std::make_unique<LocalSession>(Runtime::Ports(), Native::LoadOrder(), Native::ReadBag());
    auto record = ReadCharacter(Runtime::Saves().Player());
    if (!record.sheet)
    {
        s_problem = record.problem;
        return {};
    }
    constexpr uint64_t kHostAccount = 909, kGuestAccount = 707;
    const auto account = aHost ? kHostAccount : kGuestAccount;
    const auto remote = aHost ? kGuestAccount : kHostAccount;
    s_traveler = Character{
        CharacterId{account},   {SubjectId{account}, LifeId{1}}, Native::ReadBag(), StoryId{account}, 0, true, account,
        std::move(record.sheet)};
    return std::make_unique<LocalSession>(Runtime::Ports(), Native::ReadInstall(), remote);
}

bool Select(LocalSession& aSession)
{
    if (!s_traveler || !aSession.Offer())
        return true;
    const auto& offer = *aSession.Offer();
    const auto rows = Choices(offer, {}, &*s_traveler, nullptr);
    if (rows.size() != 1)
        return false;
    const auto pick = Pick(rows.front(), offer, {}, &*s_traveler, nullptr);
    return pick && aSession.Choose(*pick);
}
} // namespace

uint16_t Host(bool aTransfer)
{
    auto session = Open(aTransfer, true);
    if (!session)
        return 0;
    const auto port = session->Host(WorldId{++s_world}, s_traveler.value_or(Character{}));
    if (port)
    {
        Runtime::Attach(session->Callbacks());
        s_session = std::move(session);
    }
    return port;
}

bool Connect(uint16_t aPort, bool aTransfer)
{
    auto session = Open(aTransfer, false);
    if (!session || !session->Connect(aPort))
        return false;
    Runtime::Attach(session->Callbacks());
    s_session = std::move(session);
    return true;
}

void Disconnect()
{
    Runtime::Attach(nullptr);
    if (s_session)
        s_session->Close();
    s_reading = false;
}

void Update()
{
    if (!s_session || !s_session->Callbacks())
        return;
    const auto previous = s_session->Callbacks();
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    s_session->Update(static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
    if (!Select(*s_session))
    {
        s_problem = "The current character was unavailable in the picker.";
        return Disconnect();
    }
    if (!s_session->Playing() && !s_session->Connecting())
    {
        s_problem = s_session->Problem();
        spdlog::info("Local session closed: {}", s_problem);
        return Disconnect();
    }
    if (previous != s_session->Callbacks())
        Runtime::Attach(s_session->Callbacks());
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
    Runtime::Saves().Pump(s_session ? s_session->Playing() : nullptr);
    if (!s_session)
        return;
    if (!s_session->Callbacks())
    {
        s_session->BetweenFrames();
        if (s_session->Closed())
            s_session.reset();
        return;
    }
    if (!Runtime::Ready() && !Runtime::Saves().Transferring())
        return;
    const auto reading = Native::ReadingItems();
    if (auto* game = s_session->Playing(); game && s_reading && !reading)
        game->Items().ReadersFinished();
    s_reading = reading;
    s_session->BetweenFrames();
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
    return s_session && !s_session->Problem().empty() ? s_session->Problem() : s_problem;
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
    return s_session ? s_session->SentBytes() : std::map<std::string, uint64_t>{};
}

Net::WireTotals Totals()
{
    return s_session ? s_session->Totals() : Net::WireTotals{};
}
} // namespace Coop::LocalPlay
