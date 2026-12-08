#include "Party.h"

#include <thread>

namespace GameTest
{
Party::Party(size_t aGuests, const WorldPlugins& acPlugins, bool aJoin,
               const std::optional<NetConditions>& acNet)
{
    if (acNet)
        m_net = *acNet;
    TestTime::NewParty();
    m_games.push_back(NewGame("Dovahkiin", acPlugins));
    As(Host(), [&] {
        REQUIRE(Host().GetHostService().StartHosting(Port()));
        Host().GetTransport().ConnectLocal(*Host().GetHostService().GetNetwork());
    });
    Until([&] { return Host().GetTransport().IsOnline(); }, "the host's game joins its own session");

    const char* cNames[] = {"Lydia", "Aela", "Serana"};
    for (size_t i = 0; i < aGuests; ++i)
    {
        m_games.push_back(NewGame(cNames[i], acPlugins));
        Engine(*m_games.back()).IsGuest = true;
        if (aJoin)
            Join(*m_games.back());
    }
}

void Party::Join(World& aGuest)
{
    uint16_t port = Host().GetHostService().GetNetwork()->GetPort();
    // Each guest's own line, by its place in the party.
    const auto cIndex = std::ranges::find(m_games, &aGuest, [](const auto& acpGame) { return acpGame.get(); }) - m_games.begin();
    const uint32_t cSeed = m_net.Seed + static_cast<uint32_t>(cIndex);
    if (TestTime::On())
        MemoryLine::SetNextConditions(m_net, cSeed);
    else if (m_net.Any())
    {
        auto& pRelay = m_relays[&aGuest];
        if (!pRelay)
            pRelay = std::make_unique<UdpRelay>(port, m_net, cSeed);
        port = pRelay->Port();
    }
    As(aGuest, [&] { REQUIRE(aGuest.GetTransport().Connect(std::format("127.0.0.1:{}", port))); });
    Until([&] { return aGuest.GetTransport().IsOnline(); }, std::format("{} joins", Engine(aGuest).Name));
}

void Party::Agree(const std::string& acStep)
{
    Until([&] { return ActorDifferences().empty(); }, acStep, [&] {
        std::string why;
        for (const auto& cDifference : ActorDifferences())
            why += cDifference + "; ";
        return why;
    });
}

Party::~Party()
{
    for (auto& pGame : m_games)
        As(*pGame, [&] { pGame->GetTransport().Close(); });
    SetCurrentWorld(nullptr);
}

void Party::As(World& aGame, const std::function<void()>& aAction)
{
    SetCurrentWorld(&aGame);
    aAction();
}

void Party::Advance(std::optional<double> aMs)
{
    // A frame is a 60 fps frame either way: the fake's frame counts are a real game's (COOP_NET paced too).
    if (TestTime::On())
        TestTime::Advance(aMs.value_or(kFrameMs));
    else
        std::this_thread::sleep_until(m_lastFrame + std::chrono::duration<double, std::milli>(aMs.value_or(kFrameMs)));
    m_lastFrame = std::chrono::steady_clock::now();
}

void Party::TimeToPoint(GameClock::Point aWhen)
{
    if (TestTime::On())
        TestTime::Advance(std::max(0.0, std::chrono::duration<double, std::milli>(aWhen - GameClock::Now()).count()));
    else
        std::this_thread::sleep_until(aWhen);
    m_lastFrame = std::chrono::steady_clock::now();
}

void Party::FrameAt(GameClock::Point aStart, double aMs, World* apOnly)
{
    TimeToPoint(aStart + std::chrono::duration_cast<GameClock::Point::duration>(std::chrono::duration<double, std::milli>(aMs)));
    PumpRelays();
    for (auto& pGame : m_games)
        if (!apOnly || pGame.get() == apOnly)
            As(*pGame, [&] { pGame->Update(); });
}

void Party::Frame(std::optional<double> aMs)
{
    Advance(aMs);
    PumpRelays();
    for (auto& pGame : m_games)
        As(*pGame, [&] { pGame->Update(); });
}

void Party::Step(World& aGame, std::optional<double> aMs)
{
    Advance(aMs);
    PumpRelays();
    As(aGame, [&] { aGame.Update(); });
}

void Party::Run(double aMs)
{
    const auto cUntil = GameClock::Now() + std::chrono::duration_cast<GameClock::Point::duration>(std::chrono::duration<double, std::milli>(aMs));
    while (GameClock::Now() < cUntil)
        Frame();
}

void Party::Until(const std::function<bool()>& aDone, const std::string& acStep,
           const std::function<std::string()>& acWhy, World* apOnly,
           std::chrono::seconds aTimeout)
{
    const auto cDeadline = GameClock::Now() + std::max(std::chrono::seconds(m_net.Any() ? 60 : 30), aTimeout);
    size_t frames = 0;
    while (!aDone())
    {
        if (GameClock::Now() > cDeadline)
            FAIL("never happened: " << acStep << (acWhy ? " (" + acWhy() + ")" : std::string()) << ", " << frames
                                    << " frames" << (m_net.Any() ? ", " + m_net.Describe() : std::string()));
        apOnly ? Step(*apOnly) : Frame();
        ++frames;
    }
}

void Party::WorldScript(World& aGame, const LocalCall& acCall)
{
    As(aGame, [&] { Engine(aGame).RunScript(acCall); });
}

void Party::Leave(World& aGuest)
{
    As(aGuest, [&] { aGuest.GetTransport().Close(); });
}

void Party::PumpRelays()
{
    for (auto& [cpGame, pRelay] : m_relays)
        pRelay->Pump();
}

uint16_t Party::Port()
{
    const char* cpPort = std::getenv("GAMETESTS_PORT");
    return cpPort ? static_cast<uint16_t>(std::strtol(cpPort, nullptr, 10)) : 21578;
}

std::unique_ptr<World> Party::NewGame(const char* acpName, const WorldPlugins& acPlugins)
{
    auto pGame = std::make_unique<World>(MakeFakeEngine());
    Engine(*pGame).Name = acpName;
    pGame->ctx().at<FakeSteam&>().Name = acpName;
    // As that game: its engine's loads raise their events on its runner.
    if (acPlugins)
        As(*pGame, [&] { acPlugins(Engine(*pGame)); });
    return pGame;
}
} // namespace GameTest
