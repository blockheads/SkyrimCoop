// Party items (sync/items/PartyItems.h, docs/design/party-items.md) and a player's kept death drop (sync/death/DeathDrops.h).
#include <catch2/catch.hpp>

#include <items/PartyItems.h>
#include <death/DeathDrops.h>
#include <dialogue/SpeakerUpdate.h>
#include <HiddenCopies.h>

TEST_CASE("Quest aliases' items arrive as the party's; keys and the story's gifts as copies; loot and gold as their own", "[PartyItems]")
{
    using PartyItems::Arrival;
    constexpr uint32_t cSword = 0x12EB7;
    CHECK(PartyItems::KindOf(cSword, 41, true, false, true) == Arrival::Party);  // a quest item
    CHECK(PartyItems::KindOf(cSword, 41, false, false, true) == Arrival::Party); // a quest alias holds it, not a quest object
    CHECK(PartyItems::KindOf(0x3D5, PartyItems::cKeyFormType, false, false, true) == Arrival::Party); // a quest's key
    CHECK(PartyItems::KindOf(0x3D5, PartyItems::cKeyFormType, false, false, false) == Arrival::Copy); // any other key
    CHECK(PartyItems::KindOf(cSword, 41, false, true, false) == Arrival::Copy);  // a quest's script gave it
    CHECK(PartyItems::KindOf(cSword, 41, false, false, false) == Arrival::Own);  // a weapon picked up
    // A quest's gold reward (Lucan's): gold's own path.
    CHECK(PartyItems::KindOf(PartyItems::cGold, 32, false, true, true) == Arrival::Own);
    CHECK(PartyItems::ArrivesAsParty(cSword, 41, false, false, true));
    CHECK_FALSE(PartyItems::ArrivesAsParty(0x3D5, PartyItems::cKeyFormType, false, false, false));
}

TEST_CASE("An alias makes an item the party's, except a player's drop a quest started by the drop took", "[PartyItems]")
{
    using PartyItems::cPlayerDropEvent;
    constexpr uint32_t cCraft = 9; // QuestEvent::kCraftItem
    // BGSBaseAlias::fillType, as BGSRefAlias::Load (24013) sets it.
    CHECK_FALSE(PartyItems::AliasBrings(3, false, cPlayerDropEvent)); // WIRemoveItem02's Item: the drop
    CHECK(PartyItems::AliasBrings(3, true, cPlayerDropEvent));        // a quest object, however it was filled
    CHECK(PartyItems::AliasBrings(3, false, cCraft));                 // from another event
    CHECK(PartyItems::AliasBrings(4, false, cPlayerDropEvent));       // created by a drop's quest
    CHECK(PartyItems::AliasBrings(0, false, 0xFFFFFFFF));             // found by conditions
}

TEST_CASE("A party stack is a tagged or quest one; its tag goes in front once", "[PartyItems]")
{
    Inventory::Entry item;
    CHECK_FALSE(PartyItems::IsParty(item));
    item.ExtraName = "[Q] Iron Sword";
    CHECK(PartyItems::IsParty(item));
    item.ExtraName.clear();
    item.IsQuestItem = true;
    CHECK(PartyItems::IsParty(item));
    CHECK(PartyItems::Tagged("", "Iron Sword") == "[Q] Iron Sword");
    CHECK(PartyItems::Tagged("Old Friend", "Iron Sword") == "[Q] Old Friend");
    CHECK(PartyItems::Tagged("[Q] Old Friend", "Iron Sword") == "[Q] Old Friend");
}

TEST_CASE("A character's record keeps its own stacks and gold, never the world's: party stacks, quest items, keys", "[PartyItems]")
{
    constexpr uint8_t cWeapon = 41;
    Inventory::Entry sword;
    sword.BaseId = GameId(0, 0x12EB7);
    CHECK(PartyItems::OwnItem(sword, cWeapon));
    Inventory::Entry gold;
    gold.BaseId = GameId(0, PartyItems::cGold);
    CHECK(PartyItems::OwnItem(gold, 32));
    Inventory::Entry tagged = sword;
    tagged.ExtraName = "[Q] Iron Sword";
    CHECK_FALSE(PartyItems::OwnItem(tagged, cWeapon));
    Inventory::Entry quest = sword;
    quest.IsQuestItem = true;
    CHECK_FALSE(PartyItems::OwnItem(quest, cWeapon));
    Inventory::Entry key;
    key.BaseId = GameId(0, 0x93B08);
    CHECK_FALSE(PartyItems::OwnItem(key, PartyItems::cKeyFormType)); // a plain key too: every player's copy
}

TEST_CASE("A carried stack is a party item by base and tag; a party quest item is the engine's quest stack too", "[PartyItems]")
{
    Inventory::Entry sword;
    sword.BaseId = GameId(0, 0x12EB7);
    sword.ExtraName = "[Q] Iron Sword";
    Inventory::Entry carried = sword;
    CHECK(PartyItems::SameStack(sword, carried));
    carried.ExtraName = "Iron Sword";
    CHECK_FALSE(PartyItems::SameStack(sword, carried)); // a player's own
    carried.ExtraName = "[Q] Iron Sword";
    carried.BaseId = GameId(0, 0x12EB8);
    CHECK_FALSE(PartyItems::SameStack(sword, carried));

    Inventory::Entry claw;
    claw.BaseId = GameId(0, 0x39647);
    claw.IsQuestItem = true;
    claw.ExtraName = "[Q] Golden Claw";
    Inventory::Entry held = claw; // the holder's: the engine's quest stack, its alias's name
    held.ExtraName.clear();
    CHECK(PartyItems::SameStack(claw, held));
    Inventory::Entry copy = claw; // every other player's: a tagged plain copy
    copy.IsQuestItem = false;
    CHECK(PartyItems::SameStack(claw, copy));
    copy.ExtraName.clear();
    CHECK_FALSE(PartyItems::SameStack(claw, copy)); // a plain claw of a player's own
    CHECK_FALSE(PartyItems::SameStack(sword, held));
}

TEST_CASE("An improved party stack is another party stack; a copy's own use is not", "[PartyItems]")
{
    Inventory::Entry sword;
    sword.BaseId = GameId(0, 0x12EB7);
    sword.ExtraName = "[Q] Iron Sword";
    Inventory::Entry tempered = sword;
    tempered.ExtraHealth = 1.2f;
    CHECK_FALSE(PartyItems::SameStack(sword, tempered));
    Inventory::Entry enchanted = sword;
    enchanted.ExtraEnchantId = GameId(0, 0x4605A);
    enchanted.ExtraEnchantCharge = 1000;
    CHECK_FALSE(PartyItems::SameStack(sword, enchanted));
    Inventory::Entry used = enchanted; // charge spent hitting, a poison applied: this copy's own
    used.ExtraCharge = 300.f;
    used.ExtraPoisonId = GameId(0, 0x3A5A4);
    CHECK(PartyItems::SameStack(enchanted, used));
}

TEST_CASE("A player's death drop is kept in a session; an NPC's, or one outside a session, falls", "[PartyItems][death]")
{
    CHECK(DeathDrops::Kept(true, true));
    CHECK_FALSE(DeathDrops::Kept(false, true));
    CHECK_FALSE(DeathDrops::Kept(true, false));
}

TEST_CASE("A dead player's kept weapon does not weigh into a grab of its corpse; a living one's, or an NPC's, does", "[PartyItems][death]")
{
    CHECK_FALSE(DeathDrops::HeldWeighs(true, true));
    CHECK(DeathDrops::HeldWeighs(true, false));
    CHECK(DeathDrops::HeldWeighs(false, true));
}

TEST_CASE("A hidden copy's id is refused enables until it is shown; nothing else is", "[copies]")
{
    CHECK_FALSE(HiddenCopies::Contains(0x1A699));
    HiddenCopies::Set(0x1A699, true);
    HiddenCopies::Set(0x1A699, true);
    HiddenCopies::Set(0xD8C56, true);
    CHECK(HiddenCopies::Contains(0x1A699));
    CHECK_FALSE(HiddenCopies::Contains(0x1A69C));
    HiddenCopies::Set(0x1A699, false);
    CHECK_FALSE(HiddenCopies::Contains(0x1A699));
    CHECK(HiddenCopies::Contains(0xD8C56));
    HiddenCopies::Set(0xD8C56, false);
    CHECK_FALSE(HiddenCopies::Contains(0xD8C56));
}

TEST_CASE("A speaker with no process skips its update in a session; one with a process, or solo play, runs it", "[dialogue]")
{
    CHECK(SpeakerUpdate::Skipped(false, true));
    CHECK_FALSE(SpeakerUpdate::Skipped(true, true));
    CHECK_FALSE(SpeakerUpdate::Skipped(false, false));
    CHECK_FALSE(SpeakerUpdate::Skipped(true, false));
}

TEST_CASE("The tag goes on an unnamed alias stack or the one its name came from, never a tagged one", "[PartyItems]")
{
    CHECK(PartyItems::TagsAliasStack("", "[Q] Golden Claw"));
    CHECK(PartyItems::TagsAliasStack("Old Friend", "[Q] Old Friend"));
    CHECK_FALSE(PartyItems::TagsAliasStack("[Q] Golden Claw", "[Q] Golden Claw")); // a party stack held already
    CHECK_FALSE(PartyItems::TagsAliasStack("Other", "[Q] Old Friend"));
}

TEST_CASE("A party copy's name without its tag: the form's own name is no custom name", "[PartyItems]")
{
    CHECK(PartyItems::Untagged("[Q] Key to Breezehome", "Key to Breezehome").empty());
    CHECK(PartyItems::Untagged("[Q] Lucky Blade", "Iron Sword") == "Lucky Blade");
    CHECK(PartyItems::Untagged("Iron Sword", "Iron Sword") == "Iron Sword"); // not a party copy: as it is
}
