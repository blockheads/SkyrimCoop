#include <Play/Runtime.h>
#include <Play/Storage.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/LocalSession.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <chrono>
#include <core/Profile.h>

namespace Coop::LocalPlay
{
namespace
{
std::unique_ptr<LocalSession> s_session;
bool s_reading{};
uint64_t s_world{};

std::unique_ptr<LocalSession> Open()
{
    if (s_session || !Runtime::Ready() || Native::ReadingItems())
        return {};
    return std::make_unique<LocalSession>(Runtime::Ports(), Native::LoadOrder(), Native::ReadBag());
}
} // namespace

uint16_t Host()
{
    auto session = Open();
    if (!session)
        return 0;
    const auto port = session->Host(WorldId{++s_world});
    if (port)
    {
        Runtime::Attach(session->Callbacks());
        s_session = std::move(session);
    }
    return port;
}

bool Connect(uint16_t aPort)
{
    auto session = Open();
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
    if (!s_session->Playing() && !s_session->Connecting())
        return Disconnect();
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
    if (const auto input = s_session->Callbacks(); input && input->replaced)
        Disconnect();
    if (!s_session->Callbacks())
    {
        s_session->BetweenFrames();
        if (s_session->Closed())
            s_session.reset();
        return;
    }
    if (!Runtime::Ready())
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
    return s_session && s_session->Connecting();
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
