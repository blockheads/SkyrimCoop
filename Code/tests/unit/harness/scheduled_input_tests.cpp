#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/Scheduled.h>

using TestHarness::Controls::Scheduled;
using Json = nlohmann::json;

TEST_CASE("Timed input lands on the first due frame in submission order with its own result per ticket", "[harness]")
{
    Scheduled queue;
    std::vector<std::string> sent;
    const auto send = [&](const std::string& command, const Json& request) {
        sent.push_back(command);
        CHECK_FALSE(request.contains("at"));
        return Json{{"ok", true}, {"down", request.at("down")}};
    };
    const auto first = queue.Queue("input", {{"down", true}, {"at", 30.25}}, true).at("queued").get<uint64_t>();
    const auto second = queue.Queue("key", {{"down", false}, {"at", 30.25}}, true).at("queued").get<uint64_t>();
    queue.Poll(30.0, true, send);
    CHECK(sent.empty());
    CHECK(queue.Take(first).at("waiting") == 2);
    queue.Poll(30.5, true, send);
    queue.Poll(31.0, true, send);
    REQUIRE(sent.size() == 2);
    CHECK(sent[0] == "input");
    CHECK(sent[1] == "key");
    const auto result = queue.Take(second);
    CHECK(result.at("done") == true);
    CHECK(result.at("frame") == 2);
    CHECK(result.at("ms") == 30.5);
    CHECK(result.at("late_ms") == 0.25);
    CHECK(result.at("result").at("down") == false);
    CHECK(queue.Take(first).at("result").at("down") == true);
    CHECK(queue.Take(first).at("result").at("down") == true);
    CHECK(queue.Take(first + 100).at("ok") == false);
    CHECK(queue.Clock(31.0).at("frame") == 3);
}

TEST_CASE("Queued menu and gameplay input cannot cross a world transition", "[harness]")
{
    for (const bool inWorld : {false, true})
    {
        Scheduled queue;
        int attempts{};
        const auto send = [&](const std::string&, const Json&) {
            ++attempts;
            return Json{{"ok", true}};
        };
        const auto id = queue.Queue("mouse", {{"at", 100.0}}, inWorld).at("queued").get<uint64_t>();
        queue.Poll(99.0, !inWorld, send);
        queue.Poll(100.0, inWorld, send);
        CHECK(attempts == 0);
        const auto result = queue.Take(id);
        CHECK(result.at("done") == true);
        CHECK(result.at("result").at("ok") == false);
        CHECK(result.at("result").contains("error"));
    }
}

TEST_CASE("A scheduled input preserves the device refusal and a later ticket cannot block it", "[harness]")
{
    Scheduled queue;
    const auto later = queue.Queue("key", {{"at", 12}}, false).at("queued").get<uint64_t>();
    const auto now = queue.Queue("char", {{"at", 10}}, false).at("queued").get<uint64_t>();
    queue.Poll(10, false, [](const auto&, const auto&) { return Json{{"ok", false}, {"error", "no device"}}; });
    CHECK(queue.Take(later).at("done") == false);
    CHECK(queue.Take(now).at("result").at("error") == "no device");
}

TEST_CASE("A scheduled input's result survives a reply the caller never received", "[harness]")
{
    // A poll answered into a closed connection (its client timed out during a long frame) must not lose the result.
    Scheduled queue;
    const auto id = queue.Queue("key", {{"down", true}, {"at", 5}}, true).at("queued").get<uint64_t>();
    queue.Poll(5, true, [](const auto&, const Json& request) { return Json{{"ok", true}, {"down", request.at("down")}}; });
    const auto lost = queue.Take(id);
    CHECK(lost.at("done") == true);
    const auto again = queue.Take(id);
    CHECK(again == lost);
}
