#include <core/PlayerOwn.h>
#include <core/CharacterRecords.h>
#include <Wire/Serialization.h>
#include <catch2/catch.hpp>

TEST_CASE("A host co-save keeps each guest's ingredient and enchantment knowledge", "[records][knowledge]")
{
    CharacterRecords records;
    PlayerRecord guest;
    guest.CharacterId = 7;
    guest.Knowledge.Present = true;
    guest.Knowledge.Ingredients = {{GameId(0, 0x77E1C), 5, 2}, {GameId(2, 0xABCD), 15, 3}};
    guest.Knowledge.Enchantments = {GameId(0, 0x10FB95), GameId(2, 0xABC)};
    records.Put(guest);
    CharacterRecords loaded;
    REQUIRE(loaded.Decode(records.Encode(), CharacterRecords::kVersion));
    REQUIRE(loaded.Find(7));
    CHECK(loaded.Find(7)->Knowledge == guest.Knowledge);
}

TEST_CASE("A host co-save keeps each guest's own favorites, effects, cooldowns and view beside its character", "[records][own-state]")
{
    CharacterRecords records;
    PlayerRecord guest;
    guest.CharacterId = 7;
    guest.Own.Present = true;
    Inventory::Entry sword;
    sword.BaseId = GameId(0, 0x12EB7);
    sword.Count = 1;
    sword.ExtraHealth = 1.1f;
    guest.Own.FavoriteItems = {{sword, 2}, {Inventory::Entry{.BaseId = GameId(0, 0x3EADE), .Count = 4}, -1}};
    guest.Own.Globals = {{PlayerOwnState::kMagicFavorites, std::string("\x04\x00\xCD\x7F\x00", 5)}, {PlayerOwnState::kPlayerControls, std::string(6, '\x01')}};
    guest.Own.Damage = {-40.f, -12.5f, 0.f};
    guest.Own.Effects = {{GameId(0, 0xFB99A), 0, 120.f, 1440.f}, {GameId(0, 0x5AD5C), 3, 2.5f, 60.f}};
    guest.Own.Cooldowns = {{GameId(0, 0xE40C8), 1300.f}};
    guest.Own.Trainings = 3;
    guest.Own.FirstPerson = true;
    records.Put(guest);
    CharacterRecords loaded;
    REQUIRE(loaded.Decode(records.Encode(), CharacterRecords::kVersion));
    REQUIRE(loaded.Find(7));
    CHECK(loaded.Find(7)->Own == guest.Own);
}

TEST_CASE("A record an older build saved has no own state, so a load applies none of it", "[records][own-state]")
{
    PlayerRecord original;
    original.Name = "Older character";
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, original);
    // The previous layout ended before the own state's 'present' flag.
    Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size() - 1));
    PlayerRecord read;
    read.Own.Present = true;
    read.Own.Trainings = 4;
    Wire::Read(reader, read);
    CHECK(read.Own == PlayerOwnState{});
    CHECK(read.Name == original.Name);
}

TEST_CASE("A joined guest's timed effects and cooldowns age until a save, and stop when it leaves", "[records][own-state]")
{
    using namespace std::chrono_literals;
    CharacterRecords records;
    PlayerRecord guest;
    guest.CharacterId = 7;
    guest.Own.Present = true;
    guest.Own.Effects = {{GameId(0, 0xFB99A), 0, 100.f, 1440.f}, {GameId(0, 0xFB99A), 1, 100.f, 130.f}};
    guest.Own.Cooldowns = {{GameId(0, 0xE40C8), 50.f}, {GameId(0, 0xE40C9), 500.f}};
    const auto cReceived = CharacterRecords::Clock::time_point{} + 1000s;
    records.Put(guest, cReceived);
    const auto cRead = [&](CharacterRecords::Clock::time_point aNow) {
        CharacterRecords loaded;
        REQUIRE(loaded.Decode(records.Encode(aNow), CharacterRecords::kVersion));
        return loaded.Find(7)->Own;
    };
    // A save 60 s after the record came: the short effect and cooldown ran out, the others ran on.
    const auto cSaved = cRead(cReceived + 60s);
    REQUIRE(cSaved.Effects.size() == 1);
    CHECK(cSaved.Effects[0].Elapsed == Approx(160.f));
    REQUIRE(cSaved.Cooldowns.size() == 1);
    CHECK(cSaved.Cooldowns[0].Seconds == Approx(440.f));
    // Left 100 s after it came: kept as it left, however much later the host saves.
    records.Settle(7, cReceived + 100s);
    const auto cAway = cRead(cReceived + 5000s);
    REQUIRE(cAway.Effects.size() == 1);
    CHECK(cAway.Effects[0].Elapsed == Approx(200.f));
    CHECK(cAway.Cooldowns[0].Seconds == Approx(400.f));
}

TEST_CASE("Only the player's globals in a layout their engine loader reads within its bytes are kept", "[records][own-state]")
{
    // MagicFavorites: a count (36004: 1 << 2) and a form id (two varints), then an empty hotkey list.
    const std::string cFavorites("\x04\x00\xCD\x7F\x00", 5);
    CHECK(PlayerOwn::GlobalReadable(PlayerOwnState::kMagicFavorites, cFavorites));
    {
        // As MagicFavorites::SaveGame writes it under our save hook (SaveLoad.cpp, WriteId): Flames, no keys.
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        const uint8_t cOne = 1 << 2, cNone = 0;
        writer.WriteBytes(std::span(&cOne, 1));
        Wire::Serialization::WriteVarInt(writer, 0);
        Wire::Serialization::WriteVarInt(writer, 0x12FCD);
        writer.WriteBytes(std::span(&cNone, 1));
        CHECK(PlayerOwn::GlobalReadable(PlayerOwnState::kMagicFavorites,
                                             std::string(reinterpret_cast<const char*>(buffer.GetData()), writer.Size())));
    }
    CHECK_FALSE(PlayerOwn::GlobalReadable(PlayerOwnState::kMagicFavorites, cFavorites.substr(0, 3)));
    CHECK_FALSE(PlayerOwn::GlobalReadable(PlayerOwnState::kMagicFavorites, std::string("\xFC\xFF", 2))); // a count of 63
    CHECK_FALSE(PlayerOwn::GlobalReadable(PlayerOwnState::kMagicFavorites, std::string("\x03", 1)));     // kind 3
    // Misc stats: a u32 count, a u16-length name, a category byte, a u32 value. A name past 1023 overflows 36002's stack.
    const std::string stat = std::string("\x01\x00\x00\x00\x04\x00", 6) + "Days" + std::string("\x00\x05\x00\x00\x00", 5);
    CHECK(PlayerOwn::GlobalReadable(PlayerOwnState::kMiscStats, stat));
    std::string longName("\x01\x00\x00\x00\x00\x04", 6);
    longName += std::string(1024 + 5, 'n');
    CHECK_FALSE(PlayerOwn::GlobalReadable(PlayerOwnState::kMiscStats, longName));
    CHECK(PlayerOwn::GlobalReadable(PlayerOwnState::kPlayerControls, std::string(6, '\0')));
    CHECK_FALSE(PlayerOwn::GlobalReadable(102, std::string(6, '\0')));

    // A record keeps the globals as they came; the engine loads only the player's readable ones (PlayerSaveState's
    // Apply asks GlobalReadable). A global cut short fails the read.
    PlayerOwnState state{.Present = true};
    state.Globals = {{102, std::string(6, '\0')}, {PlayerOwnState::kMagicFavorites, cFavorites}};
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, state);
    Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
    PlayerOwnState read;
    Wire::Read(reader, read);
    CHECK(read == state);
    Wire::Buffer::Reader cut(std::span(buffer.GetData(), 8));
    Wire::Read(cut, read);
    CHECK(cut.Failed());
}

TEST_CASE("An older character record has no knowledge snapshot", "[records][knowledge]")
{
    PlayerRecord original;
    original.Name = "Older character";
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, original);
    REQUIRE(writer.Size() > 1);
    // The previous layout ended before the final 'snapshot present' varint.
    Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size() - 1));
    PlayerRecord read;
    read.Knowledge.Present = true;
    Wire::Read(reader, read);
    CHECK_FALSE(read.Knowledge.Present);
    CHECK(read.Name == original.Name);
}

TEST_CASE("Truncated character counts and record lengths cannot load a co-save", "[records][truncated-records]")
{
    for (const auto& cData : {std::string("\x80", 1), std::string("\1\x80", 2)})
    {
        CharacterRecords records;
        PlayerRecord record;
        record.CharacterId = 7;
        records.Put(record);
        REQUIRE(records.All().size() == 1);
        CHECK_FALSE(records.Decode(cData, CharacterRecords::kVersion));
        CHECK(records.All().empty());
    }
}

TEST_CASE("A guest's new record keeps the place the host's game set", "[records][place]")
{
    CharacterRecords records;
    PlayerRecord guest;
    guest.CharacterId = 7;
    records.Put(guest);
    records.SetPlace(7, GameId(0, 0x3C), GameId{}, {100.f, 200.f, 300.f});
    guest.Level = 12;
    records.Put(guest);
    REQUIRE(records.Find(7));
    CHECK(records.Find(7)->Level == 12);
    CHECK(HasPlace(*records.Find(7)));
    CHECK(records.Find(7)->Position == std::array<float, 3>{100.f, 200.f, 300.f});
}

TEST_CASE("A version 3 co-save's guests load with their items, which carried no owner then", "[records]")
{
    // Written before Inventory::Entry::ExtraOwner: guest "Older guest" with a sword named "Old Friend" and 3 sweetrolls.
    const std::string cV3(
    "\x01\xE5\x02\x05\x67\x75\x65\x73\x74\x0B\x4F\x6C\x64\x65\x72\x20\x67\x75\x65\x73\x74\x01\x00\x00"
    "\x00\x00\x00\x48\x42\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\xB7\xDD\x04\x00\x01\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x40\x01\x4F\x6C\x64\x20\x46\x72\x69\x65\x6E\x64\xBD\x96\x19"
    "\x00\x03\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x95\xF7\x43\x00\x00"
    "\x00",
        361);
    CharacterRecords records;
    REQUIRE(records.Decode(cV3, 3));
    REQUIRE(records.All().size() == 1);
    const PlayerRecord* pGuest = &records.All().begin()->second;
    CHECK(pGuest->Account == "guest");
    CHECK(pGuest->Name == "Older guest");
    REQUIRE(pGuest->Items.Entries.size() == 2);
    CHECK(pGuest->Items.Entries[0].BaseId == GameId(0, 0x12EB7));
    CHECK(pGuest->Items.Entries[0].ExtraName == "Old Friend");
    CHECK(pGuest->Items.Entries[0].ExtraOwner == GameId{});
    CHECK(pGuest->Items.Entries[1].BaseId == GameId(0, 0x64B3D));
    CHECK(pGuest->Items.Entries[1].Count == 3);
    CHECK(pGuest->Knowledge.Enchantments == std::vector{GameId(0, 0x10FB95)});
}

TEST_CASE("An older co-save's keys become each character's account and a lasting id", "[records]")
{
    // Version 4 kept a player's characters under "<account>", "<account>/2"...
    const auto cOlder = [](const std::vector<std::string>& acKeys) {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Serialization::WriteVarInt(writer, acKeys.size());
        for (const auto& cKey : acKeys)
        {
            PlayerRecord record;
            record.Account = cKey;
            record.Name = cKey;
            Wire::Buffer one;
            Wire::Buffer::Writer recordWriter(&one);
            Wire::Write(recordWriter, record);
            Wire::Serialization::WriteVarInt(writer, recordWriter.Size());
            writer.WriteBytes(std::span(one.GetData(), recordWriter.Size()));
        }
        return std::string(reinterpret_cast<const char*>(buffer.GetData()), writer.Size());
    };
    CharacterRecords records;
    REQUIRE(records.Decode(cOlder({"steam:7", "steam:7/2"}), 4));
    REQUIRE(records.All().size() == 2);
    for (const auto& [cId, cRecord] : records.All())
    {
        CHECK(cRecord.Account == "steam:7");
        CHECK(cId == cRecord.CharacterId);
    }
    CharacterRecords again;
    REQUIRE(again.Decode(cOlder({"steam:7/2"}), 4));
    CHECK(records.Find(again.All().begin()->first)->Name == "steam:7/2");
}

TEST_CASE("A character file holds one record of this build", "[records]")
{
    PlayerRecord record;
    record.CharacterId = 0x1234;
    record.Account = "steam:7";
    record.LastWorld = "id:00000000000000aa/0000BEEF";
    record.WornParty = {{GameId(0, 0x12EB7), "[Q] Iron Sword"}};
    CHECK(CharacterRecords::DecodeOne(CharacterRecords::EncodeOne(record)) == record);
    CHECK_FALSE(CharacterRecords::DecodeOne("not a record"));
    record.CharacterId = 0;
    CHECK_FALSE(CharacterRecords::DecodeOne(CharacterRecords::EncodeOne(record)));
}
