#include <catch2/catch.hpp>
#include <core/WorkerView.h>
#include <thread>

TEST_CASE("A load withdraws actor jobs until the frame owner clears the previous world", "[threads][load]")
{
    Coop::WorkerView<int> view;
    const auto old = std::make_shared<const int>(19);
    view.Publish(old);
    const auto reader = view.Read();
    std::thread prepare([&] { view.Detach(); });
    prepare.join();
    CHECK_FALSE(view.Read());
    view.Publish(std::make_shared<const int>(20));
    CHECK_FALSE(view.Read());
    CHECK(reader == old);
    view.Reset();
    REQUIRE(view.Read());
    CHECK(*view.Read() == 0);
    view.Publish(std::make_shared<const int>(21));
    CHECK(*view.Read() == 21);
    CHECK(*reader == 19);
}
