#include <catch2/catch.hpp>
#include <scripts/SceneRefresh.h>

TEST_CASE("A scene ending after its event publishes the final owner state", "[scene-refresh]")
{
    AiStatePart held;
    held.Scene = GameId{0, 0xC791A};
    AiStatePart native = held;
    const auto read = [&](uint32_t aId) -> std::optional<AiStatePart> {
        CHECK(aId == 7);
        return native;
    };
    CHECK_FALSE(SceneRefresh::ReadChange(7, held, read));
    native.Scene = {};
    native.Combat = 2;
    const auto change = SceneRefresh::ReadChange(7, held, read);
    REQUIRE(change);
    CHECK(*change == native);
    held = *change;
    int reads = 0;
    CHECK_FALSE(SceneRefresh::ReadChange(7, held, [&](uint32_t) -> std::optional<AiStatePart> {
        ++reads;
        return native;
    }));
    CHECK(reads == 0);
}

TEST_CASE("Scene refresh preserves a replacement scene and ignores missing owners", "[scene-refresh]")
{
    AiStatePart held;
    held.Scene = GameId{0, 0xC791A};
    AiStatePart replacement;
    replacement.Scene = GameId{0, 0xC791B};
    const auto change = SceneRefresh::ReadChange(7, held, [&](uint32_t aId) -> std::optional<AiStatePart> {
        CHECK(aId == 7);
        return replacement;
    });
    REQUIRE(change);
    CHECK(change->Scene == replacement.Scene);
    CHECK_FALSE(SceneRefresh::ReadChange(8, AiStatePart{}, [](uint32_t) -> std::optional<AiStatePart> {
        FAIL("an actor in no scene is not read");
        return std::nullopt;
    }));
    CHECK_FALSE(SceneRefresh::ReadChange(7, held, [](uint32_t) -> std::optional<AiStatePart> { return std::nullopt; }));
}
