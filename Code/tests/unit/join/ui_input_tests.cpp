#include "../../../plugin/Ui/UiInput.h"
#include <catch2/catch.hpp>

namespace
{
using Device = Ui::Button::Device;
constexpr Ui::Button enter{Device::Keyboard, 0x1C, true};
constexpr Ui::Button escape{Device::Keyboard, 0x01, true};
constexpr Ui::Button walk{Device::Keyboard, 0x11, true};
constexpr Ui::Button stop{Device::Keyboard, 0x11, false, true};

struct Input
{
    UiInput keyboard;
    Ui::Snapshot view{.content = {.connected = true}, .revision = 7, .onlyHudOpen = true};
    std::vector<Ui::Intent> intents;

    UiInput::Frame Draw()
    {
        return keyboard.Read(view, true, true);
    }

    bool Taken(std::initializer_list<Ui::Button> aKeys)
    {
        return keyboard.Take(aKeys, view, intents, [](uint32_t aKey, bool aShift) noexcept -> std::string {
            return aKey == walk.code ? (aShift ? "W" : "w") : "";
        });
    }
};
} // namespace

TEST_CASE_METHOD(Input, "Chat takes the whole poll while releasing a previously held key", "[picker-input][chat]")
{
    CHECK_FALSE(Draw().open);
    CHECK_FALSE(Taken({walk}));
    REQUIRE(Taken({enter, stop}));
    CHECK(Draw().open);
    CHECK(Taken({}));
    CHECK(Taken({{Device::Keyboard, 0x2A, true}, walk}));
    CHECK(Draw().draft == "W");
    CHECK(Taken({escape, enter}));
    CHECK_FALSE(Draw().open);
    CHECK(intents.empty());
    CHECK_FALSE(Taken({walk}));
}

TEST_CASE_METHOD(Input, "Only the current picker or wait can act on an Escape press", "[picker-input][join]")
{
    view.onlyHudOpen = false;
    view.join.visible = true;
    view.join.choices.push_back({"Ria", "Host"});
    CHECK(Draw().actions.empty());
    REQUIRE(Taken({escape, stop}));
    const auto panel = Draw();
    REQUIRE(panel.actions.size() == 1);
    CHECK(panel.actions.front().kind == UiInput::Action::Kind::Back);
    CHECK(intents.empty());

    ++view.revision;
    view.join.choices.clear();
    view.join.cancelWait = true;
    CHECK_FALSE(Taken({escape}));
    CHECK(intents.empty());
    CHECK(Draw().actions.empty());
    CHECK(Taken({escape, {Device::Keyboard, escape.code, false, true}}));
    REQUIRE(intents.size() == 1);
    CHECK(std::get<Ui::Back>(intents.front()).revision == view.revision);
    view.join.cancelWait = false;
    CHECK_FALSE(Taken({escape}));
    CHECK(intents.size() == 1);
}
