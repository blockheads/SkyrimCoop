#include <catch2/catch.hpp>

#include <harness/TestHarness/JsonReply.h>

#include <utility>

namespace
{
using Json = nlohmann::json;

void CheckUse(const Json& acRequest, const char* acpRoute, bool aStaging)
{
    CAPTURE(acRequest.dump());
    const auto use = TestHarness::CommandUse(acRequest);
    CHECK(use.at("route") == acpRoute);
    CHECK(use.at("staging") == aStaging);
}
} // namespace

TEST_CASE("Native and posted store replies describe setup even on refusal", "[harness]")
{
    for (bool queued : {true, false})
    {
        const Json request{{"cmd", "store"}, {"container", queued ? 73 : 0}, {"harness", {{"route", "input"}}}};
        int calls{};
        const auto reply = Json::parse(TestHarness::DumpCommandReply(request.dump(), [&](const Json& acRequest) {
            ++calls;
            CHECK(acRequest == request);
            return Json{{"ok", true}, {"queued", queued}};
        }));
        CHECK(calls == 1);
        CHECK(reply.at("ok") == true);
        CHECK(reply.at("queued") == queued);
        CHECK(reply.at("harness").at("staging") == true);
        CHECK(reply.at("harness").at("route") == "fixture");
    }
    const auto refused = Json::parse(TestHarness::DumpCommandReply(R"({"cmd":"store"})", [](const Json&) {
        return Json{{"ok", false}, {"error", "no stack"}};
    }));
    CHECK(refused.at("ok") == false);
    CHECK(refused.at("error") == "no stack");
    CHECK(refused.at("harness").at("staging") == true);
}

TEST_CASE("Input, polling and direct gameplay entry are distinct routes", "[harness]")
{
    CheckUse({{"cmd", "key"}, {"at", 100}}, "input", false);
    CheckUse({{"cmd", "act"}}, "input", false);
    CheckUse({{"cmd", "scheduled"}}, "observation", false);
    CheckUse({{"cmd", "container_items"}}, "observation", false);
    CheckUse({{"cmd", "swing_cast"}}, "observation", false);
    CheckUse({{"cmd", "aim_swing"}}, "fixture", true);
    CheckUse({{"cmd", "activate"}}, "engine", true);
    CheckUse({{"cmd", "strip"}}, "engine", true);
    CheckUse({{"cmd", "unequip_all"}}, "engine", true);
    CheckUse({{"cmd", "clear_voice"}}, "engine", true);
    CheckUse({{"cmd", "dialogue_pick"}}, "engine", true);
    CheckUse({{"cmd", "join_world"}}, "control", true);
    CheckUse({{"cmd", "console"}, {"line", "getpos x"}}, "console", true);
    CheckUse({{"cmd", "console_result"}}, "observation", false);
    CheckUse({{"cmd", "knowledge"}, {"form", 0x77e1c}}, "observation", false);
    CheckUse({{"cmd", "form_known"}}, "fixture", true);
    CheckUse({{"cmd", "form"}}, "observation", false);
}

TEST_CASE("Mixed commands use their native write selector", "[harness]")
{
    constexpr std::pair<const char*, const char*> writes[]{
        {"difficulty", "value"}, {"trainings", "set"}, {"script_var", "value"}, {"info_said", "said"},
        {"clip_loads", "hold"}};
    for (const auto& [command, key] : writes)
    {
        CheckUse({{"cmd", command}}, "observation", false);
        CheckUse({{"cmd", command}, {key, false}}, "fixture", true);
        CheckUse({{"cmd", command}, {key, 0}}, "fixture", true);
    }
    CheckUse({{"cmd", "crime"}}, "observation", false);
    CheckUse({{"cmd", "crime"}, {"action", "known_crime"}}, "observation", false);
    CheckUse({{"cmd", "crime"}, {"action", "lock_check"}}, "engine", true);
    CheckUse({{"cmd", "crime"}, {"action", "set_owner"}}, "fixture", true);
    CheckUse({{"cmd", "papyrus_call"}, {"class", "Actor"}, {"function", "HasLOS"}}, "observation", false);
    CheckUse({{"cmd", "papyrus_call"}, {"class", "Actor"}, {"function", "Kill"}, {"player_action", true}},
             "engine", true);
}

TEST_CASE("Bad JSON cannot erase setup or manufacture proof of a read", "[harness]")
{
    const auto bad = Json::parse(TestHarness::DumpCommandReply(R"({"cmd":"give_item"})", [](const Json&) {
        return Json{{"name", std::string("\xff")}};
    }));
    CHECK(bad.at("ok") == false);
    CHECK(bad.at("harness").at("staging") == true);
    for (const auto* line : {"{", R"({"cmd":42})", R"({"cmd":"future_command"})"})
    {
        const auto reply = Json::parse(TestHarness::DumpCommandReply(line, [](const Json&) {
            return Json{{"ok", false}};
        }));
        CHECK(reply.at("harness").at("route") == "unclassified");
        CHECK_FALSE(reply.at("harness").contains("staging"));
    }
}
