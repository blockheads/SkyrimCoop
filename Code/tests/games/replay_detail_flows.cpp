#include <cmath>
#include <fake/PlaybackGames.h>
#include <random>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
void Update(GraphRecorder& aGraph, uint64_t aTick, float aStep, GraphVariables aVariables = {},
            std::vector<NodePick> aPicks = {})
{
    aGraph.BeginUpdate(aTick, aStep, std::move(aVariables), aGraph.WantsPoint() ? std::optional(Loop()) : std::nullopt);
    aGraph.EndUpdate(std::move(aPicks));
    aGraph.Generate();
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "A walking player advances a bone every viewer frame at independent frame rates",
                 "[animation][graph-pace][copy-clock][req:features/animation:R4]")
{
    host.Actors().Report(Dressed(first));
    Frames(8);
    home.recorder = std::make_unique<GraphRecorder>(home.local.at(first.actor));
    const auto run = [&](double aHostMin, double aHostMax, double aGuestMin, double aGuestMax) {
        std::mt19937 random(23); // NOLINT(bugprone-random-generator-seed): replay identical jitter
        std::uniform_real_distribution<double> owner(aHostMin, aHostMax), viewer(aGuestMin, aGuestMax);
        double hostAt{}, guestAt{};
        double hostMs = owner(random), guestMs = viewer(random);
        std::optional<float> last;
        int measured{}, uneven{};
        while (guestAt < 6000)
        {
            if (hostAt + hostMs <= guestAt + guestMs)
            {
                hostAt += hostMs;
                const auto tick = now + static_cast<uint64_t>(hostAt);
                Update(*home.recorder, tick, static_cast<float>(hostMs / 1000.0));
                for (auto& packet : guest.Outgoing())
                    host.Bind(ben).Receive(std::move(packet.bytes));
                host.UpdateAt(tick);
                host.BetweenFrames();
                hostMs = owner(random);
                continue;
            }
            guestAt += guestMs;
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now + static_cast<uint64_t>(guestAt));
            guest.BetweenFrames();
            if (guestAt > 1000)
            {
                const auto x = away.skeletons.at(first.actor).bone.translation[0];
                if (last)
                {
                    ++measured;
                    if (std::abs((x - *last) - guestMs) > 0.5 * guestMs)
                        ++uneven;
                }
                last = x;
            }
            guestMs = viewer(random);
        }
        REQUIRE(measured > 150);
        CHECK(uneven <= measured / 50);
    };
    SECTION("Both games jitter")
    {
        run(16.5, 24.0, 16.5, 24.0);
    }
    SECTION("The guest runs at 60 Hz and the host at 50")
    {
        run(19.9, 20.1, 16.6, 16.8);
    }
}

TEST_CASE_METHOD(PlaybackGames, "Every generate in a catch-up job contributes a pose to the next quiet frame",
                 "[animation][pose-blend][req:features/animation:R4]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    for (uint64_t tick = 860; tick <= 940; tick += 20)
        Update(*home.recorder, tick, .02f);
    Frames(3);
    REQUIRE(away.steps.size() == 5);
    const auto& bone = away.skeletons.at(guard.actor).bone;
    const auto shown = bone.translation[0];
    CHECK(shown > 60.f);
    CHECK(shown < 80.f);
    now += 5;
    Frame();
    CHECK(away.steps.size() == 5);
    CHECK(bone.translation[0] == Approx(shown + 5.f).margin(1.0));
}
