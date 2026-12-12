#include <WorkerView.h>
#include <catch2/catch.hpp>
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

TEST_CASE("Repeated AI questions reuse one publication per worker and forget it across a load", "[threads][load]")
{
    Coop::WorkerView<int> jobs;
    CHECK_FALSE(jobs.Published());
    const auto first = std::make_shared<const int>(42);
    jobs.Publish(first);
    REQUIRE(jobs.Published() == first.get());
    for (unsigned i = 0; i < 100; ++i)
        REQUIRE(jobs.Published() == first.get());

    bool before{}, after{};
    std::thread worker([&] {
        before = jobs.Published() == first.get();
        jobs.Detach();
        after = jobs.Published() != nullptr;
    });
    worker.join();
    CHECK(before);
    CHECK_FALSE(after);
    CHECK_FALSE(jobs.Published());
    jobs.Publish(first);
    CHECK_FALSE(jobs.Published());
    jobs.Reset();
    CHECK_FALSE(jobs.Published());
    jobs.Publish(std::make_shared<const int>(51));
    REQUIRE(jobs.Published());
    CHECK(*jobs.Published() == 51);

    Coop::WorkerView<int> other;
    other.Publish(first);
    CHECK(other.Published() == first.get());
    CHECK(*jobs.Published() == 51);
}

TEST_CASE("A nested actor callback can refresh the thread cache while the outer operation still reads its job",
          "[threads][load]")
{
    Coop::WorkerView<int> jobs;
    CHECK_FALSE(jobs.Pin());
    jobs.Publish(std::make_shared<const int>(1));
    const auto outer = jobs.Pin();
    REQUIRE(outer);
    jobs.Publish(std::make_shared<const int>(2));
    REQUIRE(jobs.Published());
    CHECK(*jobs.Published() == 2);
    CHECK(*outer == 1);
    jobs.Detach();
    CHECK_FALSE(jobs.Pin());
    CHECK(*outer == 1);
}
