#include <catch2/catch.hpp>

#include <characters/CharacterSpawn.h>

TEST_CASE("A spawn carries what its character's announcement held", "[CharacterSpawn]")
{
    AnnounceCharacterRequest announcement;
    announcement.ReferenceId = GameId(0, 0x14);
    announcement.Weight = 87.5f;
    announcement.EffectIds = {GameId(0, 0x4B2D9), GameId(2, 0x803)};
    announcement.HeldEffects = {{GameId(0, 0xA0370), GameId(0, 0x9F28F)}, {GameId(0, 0xA0371), GameId(0, 0x9F28F), false}};
    const auto cSpawn = SpawnFromAnnouncement(announcement, 37, 3);
    CHECK(cSpawn.EffectIds == announcement.EffectIds);
    CHECK(cSpawn.HeldEffects == announcement.HeldEffects);
    CHECK(cSpawn.Weight == 87.5f);
    CHECK(cSpawn.IsPlayer);
    CHECK(cSpawn.PlayerId == 3);
    CHECK(!cSpawn.FormId); // the player is made from its base, not found by its id
}
