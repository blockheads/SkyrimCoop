#include <Wire/Buffer.h>
#include <Wire/Serialization.h>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <queue>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <optional>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <catch2/catch.hpp>

#include <Messages/AdmissionMessages.h>
#include <Messages/BodyMessages.h>
#include <Messages/FollowerMessages.h>
#include <Messages/CharacterMessages.h>
#include <Messages/CrimeMessages.h>
#include <Messages/StealthMessages.h>
#include <Messages/ItemMessages.h>
#include <Messages/JoinMessages.h>
#include <Messages/MagicMessages.h>
#include <Messages/MovementMessages.h>
#include <Messages/PhysicsMessages.h>
#include <Messages/ScriptMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/TravelMessages.h>
#include <Messages/WorldMessages.h>
#include <Values/GraphOps.h>
#include <Values/RecordPart.h>
#include <Wire/NotifyMessageFactory.h>
#include <Wire/RequestMessageFactory.h>

#include <array>
#include <bit>
#include <limits>
#include <numbers>

TEST_CASE("Variable integers reject truncated and overflowing input", "[encoding.varint]")
{
    for (const uint64_t cValue : {uint64_t(0), uint64_t(127), uint64_t(128), std::numeric_limits<uint64_t>::max()})
    {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Serialization::WriteVarInt(writer, cValue);
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        uint64_t value = 0;
        REQUIRE(Wire::Serialization::TryReadVarInt(reader, value));
        CHECK(value == cValue);
        for (size_t size = 0; size < writer.Size(); ++size)
        {
            Wire::Buffer::Reader truncated(std::span(buffer.GetData(), size));
            CHECK_FALSE(Wire::Serialization::TryReadVarInt(truncated, value));
        }
    }
    for (const uint8_t cLast : {uint8_t(2), uint8_t(0x80)})
    {
        std::array<uint8_t, 10> bytes{};
        bytes.fill(0x80);
        bytes.back() = cLast;
        Wire::Buffer::Reader reader{std::span(bytes)};
        uint64_t value = 0;
        CHECK_FALSE(Wire::Serialization::TryReadVarInt(reader, value));
    }
}

using namespace Wire;

TEST_CASE("Buffer", "[encoding.buffer]")
{
    SECTION("A writer grows its buffer")
    {
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        Serialization::WriteString(writer, std::string(3000, 'a'));
        Buffer::Reader reader(&buffer);
        CHECK(Serialization::ReadString(reader) == std::string(3000, 'a'));
    }

    SECTION("A writer into fixed bytes stops at their end")
    {
        uint8_t bytes[4]{};
        Buffer::Writer writer{std::span(bytes)};
        CHECK(writer.WriteBits(0xABCDEF, 24));
        CHECK_FALSE(writer.WriteBits(0x1234, 16));
        CHECK(writer.Size() == 3);
    }

    SECTION("A reader stops at the end of its bytes")
    {
        const uint8_t bytes[2]{0x34, 0x12};
        Buffer::Reader reader{std::span(bytes)};
        uint64_t value = 0;
        CHECK(reader.ReadBits(value, 16));
        CHECK(value == 0x1234);
        CHECK(reader.Eof());
        CHECK_FALSE(reader.ReadBits(value, 1));
    }
}

TEST_CASE("Static structures", "[encoding.static]")
{
    GIVEN("Vector3_NetQuantize keeps a walking copy's place to an eighth of a unit")
    {
        // Whole units made a walking copy step unevenly: 0 for a while, then a unit at once (smooth-movement baseline).
        for (const glm::vec3 cAt : {glm::vec3{142.56f, -45687.7f, -142.37f}, glm::vec3{-0.3f, 0.62f, 7123.88f},
                                    glm::vec3{250000.12f, -250000.9f, -30000.6f}})
        {
            Vector3_NetQuantize sent, received;
            sent = cAt;
            Buffer buff(100);
            Buffer::Writer writer(&buff);
            Wire::Write(writer, sent);
            Buffer::Reader reader(&buff);
            Wire::Read(reader, received);
            for (int axis = 0; axis < 3; ++axis)
                CHECK(std::abs(received[axis] - cAt[axis]) <= 0.125f);
            CHECK(writer.Size() == 8);
        }
    }

    GIVEN("Rotator2_NetQuantize decoded and encoded again (fuzzer: a relayed rotation lost a step)")
    {
        for (uint32_t step = 0; step <= 0xFFFF; ++step)
        {
            const uint64_t cBits = step | (0xFFFF - step) << 16;
            Buffer sentBuffer(8), againBuffer(8);
            Buffer::Writer sentWriter(&sentBuffer);
            sentWriter.WriteBits(cBits, 32);
            Buffer::Reader sentReader(&sentBuffer);
            Rotator2_NetQuantize rotation;
            Wire::Read(sentReader, rotation);
            Buffer::Writer againWriter(&againBuffer);
            Wire::Write(againWriter, rotation);
            Buffer::Reader againReader(&againBuffer);
            uint64_t again = 0;
            againReader.ReadBits(again, 32);
            REQUIRE(again == cBits);
        }
    }
}

TEST_CASE("Differential structures", "[encoding.differential]")
{
    GIVEN("Full ActionEvent")
    {
        ActionEvent sendAction, recvAction;

        sendAction.ActionId = 42;
        sendAction.State1 = 6547;
        sendAction.Tick = 48;
        sendAction.ActorId = 12345678;
        sendAction.EventName = "test";
        sendAction.IdleId = 87964;
        sendAction.State2 = 8963;
        sendAction.StateAfter1 = 6547 | 0x200;
        sendAction.StateAfter2 = 8964;
        sendAction.TargetEventName = "toast";
        sendAction.TargetId = 963741;
        sendAction.TargetActor = 0x1200003;
        sendAction.Type = 4;
        sendAction.GraphRandom = 0xC34A5C6E;

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            WriteActionDiff(writer, sendAction, recvAction);

            Buffer::Reader reader(&buff);
            ReadActionDiff(reader, recvAction);

            REQUIRE(sendAction == recvAction);
        }

        {
            Buffer buff(1000);
            Buffer::Writer writer(&buff);

            sendAction.EventName = "Plot twist !";

            WriteActionDiff(writer, sendAction, recvAction);

            Buffer::Reader reader(&buff);
            ReadActionDiff(reader, recvAction);

            REQUIRE(sendAction == recvAction);
        }
    }
}

TEST_CASE("Packets", "[encoding.packets]")
{
    SECTION("RoutedCallRequest and NotifyRoutedCall: every destination")
    {
        Buffer buff(2000);

        RoutedCallRequest toOwner, toHost, toOthers;
        toOwner.To = CallTo::kOwner;
        toOwner.SessionId = 0x21;
        toOwner.ReplyId = 0x4D2;
        toOwner.Call.Class = "Game";
        toOwner.Call.Function = "QueryStat";
        toOwner.Call.Arguments = {std::string("Speechcraft"),
                                  2.5f,
                                  int32_t(-3),
                                  true,
                                  ScriptForm{.SessionId = 0x22},
                                  ScriptForm{.Form = GameId(1, 0x803)},
                                  std::monostate{}};
        toHost.To = CallTo::kHost;
        toHost.Call.Class = "Quest";
        toHost.Call.Function = "SetCurrentStageID";
        toHost.Call.Self = ScriptForm{.Form = GameId(0, 0x1F258)};
        toHost.Call.Arguments = {int32_t(15)};
        toOthers.To = CallTo::kOthers;
        toOthers.Call.Class = "ImageSpaceModifier";
        toOthers.Call.Function = "ApplyCrossFade";
        toOthers.Call.Self = ScriptForm{.Form = GameId(0, 0xF756D)};
        toOthers.Call.Arguments = {2.5f};
        NotifyRoutedCall sendNotify, recvNotify;
        static_cast<Payloads::RoutedCall&>(sendNotify) = toOthers;
        sendNotify.Source = 3;
        sendNotify.Call.Class = "Game";
        sendNotify.Call.Function = "DisablePlayerControls";
        sendNotify.Controls = CallControls::kTakes; // a cutscene's, kept for a joiner

        Buffer::Writer writer(&buff);
        for (const RoutedCallRequest* cpRequest : {&toOwner, &toHost, &toOthers})
            cpRequest->Serialize(writer);
        sendNotify.Serialize(writer);

        Buffer::Reader reader(&buff);
        uint64_t trash = 0;
        for (const RoutedCallRequest* cpRequest : {&toOwner, &toHost, &toOthers})
        {
            RoutedCallRequest received;
            reader.ReadBits(trash, 8); // pop opcode
            received.DeserializeRaw(reader);
            CHECK(received == *cpRequest);
        }
        reader.ReadBits(trash, 8);
        recvNotify.DeserializeRaw(reader);
        CHECK(recvNotify == sendNotify);
    }

    SECTION("NotifyRespawn distinguishes a replacement from an in-place look change")
    {
        for (const bool cLooks : {false, true})
        {
            Buffer buff(1000);
            NotifyRespawn sent, received;
            sent.ActorId = 7;
            if (cLooks)
            {
                sent.AppearanceBuffer = std::string("face\0race", 9);
                sent.ChangeFlags = 0x3000800;
                sent.FaceTints.Entries.push_back({"WarPaint", 0.75f, 0xABCDEF, 7});
                sent.Weight = 0.f;
            }
            Buffer::Writer writer(&buff);
            sent.Serialize(writer);
            Buffer::Reader reader(&buff);
            uint64_t opcode = 0;
            reader.ReadBits(opcode, 8);
            received.DeserializeRaw(reader);
            REQUIRE(sent == received);
        }
    }

    SECTION("NotifyObjectChanges")
    {
        NotifyObjectChanges sendMessage, recvMessage;
        sendMessage.Cell = GameId(0, 0x133C6);
        ObjectChange contents{ObjectChange::Kind::kContents, GameId(0, 0xA05B5)};
        const ObjectChange::Contents cItems{{{GameId(0, 0xF), 120}, {GameId(2, 0x64B3D), 2}}};
        contents.Data = Wire::ToBytes(cItems);
        ObjectChange::Contents read;
        REQUIRE(Wire::FromBytes(contents.Data, read));
        REQUIRE(read == cItems);
        sendMessage.Changes.push_back(contents);
        ObjectChange base{ObjectChange::Kind::kBase, GameId(0, 0xE95D1)};
        base.Item = GameId(0, 0xED5F7);
        sendMessage.Changes.push_back(base);
        ObjectChange create{ObjectChange::Kind::kCreate, GameId(ObjectChange::kCreatedModId, 0x1470)};
        create.Item = GameId(0, 0x319E5);
        const ObjectChange::Placement placement{GameId(0, 0x32AE7), {}, {-383.f, 2093.f, 6980.f}, {0.f, 0.f, 1.5f}};
        create.Data = Wire::ToBytes(placement);
        Inventory::Entry sword;
        sword.BaseId = create.Item;
        sword.Count = 1;
        sword.ExtraEnchantId = GameId(ObjectChange::kCreatedModId, 0x88A);
        sword.ExtraEnchantCharge = 2000;
        sword.EnchantData.IsWeapon = true;
        sword.EnchantData.Effects.push_back({25.f, 0, 1, 12.5f, GameId(0, 0x4605A)});
        sword.ExtraCharge = 1450.f;
        sword.ExtraHealth = 1.2f;
        sword.ExtraPoisonId = GameId(0, 0x73F34);
        sword.ExtraPoisonCount = 3;
        sword.ExtraName = "Dawnfang's Cousin";
        create.Stacks.push_back(sword);
        ObjectChange::Placement unpacked;
        REQUIRE(Wire::FromBytes(create.Data, unpacked));
        CHECK(unpacked.Cell == placement.Cell);
        CHECK(unpacked.Position[1] == 2093.f);
        sendMessage.Changes.push_back(create);
        ObjectChange graph{ObjectChange::Kind::kGraph, GameId(0, 0x847D3)};
        graph.Data = std::string("\x02\x00graph", 7);
        sendMessage.Changes.push_back(graph);
        sendMessage.Changes.push_back(
            {ObjectChange::Kind::kActivate, GameId(0, 0xC149D), GameId(0, 0xA05C4), 3, {}, {}});
        sendMessage.Changes.push_back({ObjectChange::Kind::kAnimation, GameId(0, 0x847D3), {}, 0, {}, "Turn01"});
        sendMessage.Changes.push_back({ObjectChange::Kind::kAnimation, GameId(0, 0x847D6), {}, 0, "Trigger01", "Done"});
        ObjectChange pull{ObjectChange::Kind::kAnimation, GameId(0, 0x1B752), {}, 0, {}, "Pull"};
        pull.Value = 7; // the puller's character
        sendMessage.Changes.push_back(pull);
        sendMessage.Changes.push_back({ObjectChange::Kind::kEnabled, GameId(0, 0xA05C0)});
        ObjectChange enabled{ObjectChange::Kind::kEnabled, GameId(0, 0xA05AC)};
        enabled.Value = 1;
        sendMessage.Changes.push_back(enabled);
        ObjectChange lock{ObjectChange::Kind::kLock, GameId(0, 0x1A2B)};
        lock.Value = 0x132; // locked, level 50
        sendMessage.Changes.push_back(lock);
        ObjectChange harvested{ObjectChange::Kind::kHarvested, GameId(0, 0x10B14E)};
        harvested.Value = 1;
        sendMessage.Changes.push_back(harvested);
        ObjectChange items{ObjectChange::Kind::kItems, GameId(0, 0xA05B5)};
        items.Item = GameId(0, 0x64B3D);
        items.Value = 300;
        Inventory::Entry soulGem;
        soulGem.BaseId = items.Item;
        soulGem.Count = 4;
        soulGem.ExtraSoulLevel = 3;
        items.Stacks.push_back(soulGem);
        sendMessage.Changes.push_back(items);
        ObjectChange saveData{ObjectChange::Kind::kSaveData, GameId(0, 0x32AEC)};
        saveData.Value = 0x11; // form flags, scale
        saveData.Data = std::string("\x00\x08\x00\x00\xC8\x00", 6);
        sendMessage.Changes.push_back(saveData);
        ObjectChange open{ObjectChange::Kind::kOpenState, GameId(0, 0x200CAAC)};
        open.Value = 1;
        sendMessage.Changes.push_back(open);
        ObjectChange move{ObjectChange::Kind::kMove, GameId(0, 0x40248BF)};
        move.Data = Wire::ToBytes(std::array{-736.f, 1664.f, 7031.f, 0.f, 0.f, 4.71f});
        sendMessage.Changes.push_back(move);
        ObjectChange scale{ObjectChange::Kind::kScale, GameId(0, 0x32AEC)};
        scale.Value = 200;
        sendMessage.Changes.push_back(scale);
        ObjectChange owner{ObjectChange::Kind::kOwner, GameId(0, 0xC2CE5)};
        owner.Item = GameId(0, 0x7);
        sendMessage.Changes.push_back(owner);
        ObjectChange motion{ObjectChange::Kind::kMotion, GameId(0, 0x7998B)};
        motion.Value = 0x104; // keyframed, allowActivate
        sendMessage.Changes.push_back(motion);
        ObjectChange cellFlags{ObjectChange::Kind::kCellFlags, GameId(0, 0x165B3)};
        cellFlags.Value = 0x40; // its owner's door unlocked
        sendMessage.Changes.push_back(cellFlags);

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        sendMessage.Serialize(writer);

        Buffer::Reader reader(&buff);
        uint64_t trash = 0;
        reader.ReadBits(trash, 8); // pop opcode
        recvMessage.DeserializeRaw(reader);

        REQUIRE(sendMessage == recvMessage);
    }

    GIVEN("A walking humanoid's movement snapshot")
    {
        Movement move;
        move.CellId = GameId(0, 0x31D2E);
        move.Position = glm::vec3(1234.56f, -9876.5f, 512.25f);
        move.Rotation.x = 0.1f;
        move.Rotation.y = 2.5f;
        move.Direction = 1.5707f;
        move.OnGround = true;

        Buffer buff(1000);
        Buffer::Writer writer(&buff);
        Wire::Write(writer, move);
        Buffer::Reader reader(&buff);
        Movement received;
        Wire::Read(reader, received);

        CHECK(std::abs(received.Direction - move.Direction) < 0.001f);
        CHECK(received.Position == move.Position);
        INFO(writer.Size() << " bytes");
        CHECK(writer.Size() <= 65); // with the bodies layer and GraphsStepPhysics (a byte)
    }
}

TEST_CASE("Admission records start with the shared protocol before a game session exists", "[encoding.admission]")
{
    using namespace std::string_literals;
    const auto check = []<class T>(const T& aSent, const std::string& aBody) {
        const auto golden = Wire::ToBytes(Coop::kProtocol) + aBody;
        CHECK(Wire::ToBytes(aSent) == golden);
        Wire::Buffer::Reader reader(golden);
        T received;
        Wire::Read(reader, received);
        REQUIRE_FALSE(reader.Failed());
        CHECK(reader.BitsLeft() < 8);
        CHECK(received == aSent);
        CHECK_FALSE(Wire::FromBytes(golden.substr(0, golden.size() - 1), received));
    };

    const Coop::WorldId world{42};
    const Coop::StoryId story{77};
    const Coop::CharacterLabel label{Coop::CharacterId{300}, "Ria", 7};
    SECTION("Hello owns the build, packed Skyrim and SKSE versions and full and light plugin slots")
    {
        const Mods plugins{{{"Skyrim.esm", 0, false}, {"Light.esl", 0x123, true}}};
        const Payloads::Hello hello{.install = {"sky", {0x01070680, 0x02030010}, plugins}};
        check(hello, "\x03sky\x80\x8d\x9c\x08\x90\x80\x8c\x10"
                     "\x02\0\0\x80\x02Skyrim.esm\x23\x01\x13\0Light.esl"s);
        CHECK(&hello.install.View().plugins == &hello.install.plugins);
    }

    SECTION("A saved choice sends only the offer and label. An import adds its story, bag and sheet")
    {
        Payloads::Choice choice{.selection = {world, label, {}}};
        check(choice, "\x2a\xac\x02\x03Ria\x07\0"s);

        auto& carried = choice.selection.carried.emplace();
        carried.from = Coop::StoryId{12};
        carried.bag[Coop::StackKey{Coop::kGold}] = 20;
        carried.sheet.name = label.name;
        carried.sheet.level = label.level;
        carried.sheet.base = "x\0y"s;
        carried.sheet.threshold = 1;
        carried.sheet.perkPoints = 2;
        carried.sheet.personal.training = 5;
        carried.sheet.personal.firstPerson = true;
        carried.sheet.personal.voice = 3;
        const std::string emptySkills(size_t{18} * 13, '\0');
        const std::string emptyKnowledgeAndEffects(24, '\0');
        // The alias and mixture fields shift count and name length by two bits. String bytes align.
        check(choice, "\x2a\xac\x02\x03Ria\x07\x19\x02\x1e\0\0\0\x50\x0c\0Ria\x07\x03x\0y"
                      "\0\0\0\x48\x42\0\0\0\0\0\0\x80\x3f"s +
                          emptySkills + "\x02" + emptyKnowledgeAndEffects + "\x05\x01\0\x06\0\0"s +
                          std::string(1, '\0')); // Empty list of personal quest scripts.
    }

    SECTION("An answer offers labels, assigns a seat or gives the refusal reason")
    {
        check(Payloads::Answer{.catalogue = {world, story, {label}}}, "\x2a\x4d\x01\xac\x02\x03Ria\x07\0\0"s);
        check(Payloads::Answer{.catalogue = {world, story, {}}, .seat = Coop::PlayerId{3}}, "\x2a\x4d\0\x03\0"s);
        check(Payloads::Answer{.reason = Payloads::Refusal::Protocol}, "\0\0\0\0\x01"s);
        check(Payloads::Answer{.reason = Payloads::Refusal::ModsDiffer, .mismatch = "Fix\nMod.esp"}, "\0\0\0\0\x02\x0b"
                                                                                                     "Fix\nMod.esp"s);
        check(Payloads::Answer{.reason = Payloads::Refusal::WrongBuild, .mismatch = "Build"}, "\0\0\0\0\x07\x05"
                                                                                              "Build"s);
        check(Payloads::Answer{.reason = Payloads::Refusal::WrongGame, .mismatch = "SKSE"}, "\0\0\0\0\x08\x04SKSE"s);
    }
}

TEST_CASE("Joining from the main menu", "[encoding.join]")
{
    const auto roundTrip = [](const auto& acMessage, const auto& acFactory) {
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        acMessage.Serialize(writer);
        Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        auto decoded = acFactory.Extract(reader);
        REQUIRE(decoded);
        using Message = std::remove_cvref_t<decltype(acMessage)>;
        CHECK(*CastUnique<Message>(std::move(decoded)) == acMessage);
        CHECK(reader.GetBitPosition() == writer.GetBitPosition());
    };

    SECTION("A player's character record goes whole")
    {
        PlayerRecordRequest request;
        PlayerRecord& record = request.Record;
        record.Account = "steam:76561198000000001";
        record.CharacterId = 0x0123456789ABCDEF;
        record.LastWorld = "id:00000000000000aa/0000BEEF";
        record.WornParty = {{GameId(0, 0x12EB7), "[P] Iron Sword"}};
        record.Name = "Lydia";
        record.Level = 23;
        record.Base = std::string("\x01\x02\x00\xFF", 4);
        record.BaseFlags = 0x03000E36;
        record.FaceTints.Entries.push_back({"SkinTone", 0.5f, 0xFF8080, 1});
        record.Weight = 100.f;
        record.LevelExperience = 140.5f;
        record.LevelThreshold = 650.f;
        record.Skills[0] = {35.f, 12.25f, 90.f, 0};
        record.Skills[17] = {100.f, 0.f, 0.f, 2};
        record.PerkPoints = 2;
        record.Perks = {{GameId(0, 0xBABE4), 1}, {GameId(0, 0x79342), 3}};
        record.Spells = {GameId(0, 0x12FCD), GameId(0, 0x12FD0)};
        record.Values = {{24, 250.f}, {25, 110.f}, {26, 180.f}, {133, 3.f}};
        record.PermanentValues = {{24, 275.f}, {25, 110.f}, {26, 180.f}, {32, 325.f}};
        record.Words = {GameId(0, 0x13E22), GameId(0, 0x13E23)}; // WordFus, WordRo
        record.Extras["racemenu"] = std::string(70000, 'm');     // past a string's 64 KB
        Inventory::Entry sword;
        sword.BaseId = GameId(0, 0x12EB7);
        sword.Count = 1;
        sword.ExtraWorn = true;
        Inventory::Entry gold;
        gold.BaseId = GameId(0, 0xF);
        gold.Count = 1250;
        const Recipe cFortify{false,
                              {{25.f, 0, 60, 30.f, GameId(0, 0x3EAF3)}, {10.f, 0, 30, 12.f, GameId(0, 0x3EB15)}}};
        Inventory::Entry potions;
        potions.BaseId = GameId(Recipe::kModId, 0x5EED1234); // a player-made potion, by its recipe id
        potions.Count = 3;
        record.Items.Entries = {sword, gold, potions};
        record.Recipes = {cFortify};
        record.Cell = GameId(0, 0x31D2E);
        record.WorldSpace = GameId(0, 0x3C);
        record.Position = {1024.5f, -2048.25f, 64.f};
        record.Own.Present = true;
        record.Own.FavoriteItems = {{sword, 3}};
        record.Own.Globals[PlayerOwnState::kMagicFavorites] = std::string("\x04\x00\xCD\x7F\x00", 5);
        record.Own.Damage = {-40.f, 0.f, -7.5f};
        record.Own.Effects = {{GameId(0, 0xFB99A), 0, 30.f, 1440.f}};
        record.Own.Cooldowns = {{GameId(0, 0xE40C8), 900.f}};
        record.Own.Trainings = 2;
        roundTrip(request, RequestMessageFactory{});
    }

    SECTION("A record from before recipes has none, and reads whole")
    {
        PlayerRecord record;
        record.Knowledge = {.Present = true};
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Write(writer, record);
        PlayerRecord read;
        read.Recipes = {Recipe{true, {{1.f, 0, 1, 1.f, GameId(0, 1)}}}};
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size() - 1));
        Wire::Read(reader, read);
        CHECK(read == record);
    }

    SECTION("A record an older build saved has no words, and reads whole")
    {
        PlayerRecord record;
        record.Name = "Lydia";
        record.Position = {1.f, 2.f, 3.f};
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Write(writer, record);
        // An older build wrote nothing past the place: omit the two trailing empty lists.
        const size_t cOlder = writer.Size() - 2;
        PlayerRecord read;
        read.Words = {GameId(0, 1)};
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), cOlder));
        Wire::Read(reader, read);
        CHECK(read == record);
    }

    SECTION("A Dragonborn record with words predates permanent stat totals")
    {
        PlayerRecord record;
        record.Words = {GameId(0, 0x13E22)};
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Write(writer, record);
        PlayerRecord read;
        read.PermanentValues = {{24, 999.f}};
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size() - 1));
        Wire::Read(reader, read);
        CHECK(read == record);
    }

    SECTION("A save chunk carries its place and bytes")
    {
        NotifySaveChunk chunk;
        chunk.Save = std::string(32, 'h');
        chunk.Base = std::string(32, 'b');
        chunk.Size = 8'500'000;
        chunk.Total = 350'000;
        chunk.Offset = 65536;
        chunk.Ahead = true;
        chunk.Data = std::string(NotifySaveChunk::kMaxData, '\x7F');
        roundTrip(chunk, NotifyMessageFactory{});
    }
}

TEST_CASE("Physics bodies", "[encoding.physics]")
{
    BodyFrame frame;
    frame.Key = {.Object = GameId(0, 0x1A0F3), .Index = 2};
    frame.Position = {-182345.53f, 90211.2f, -1024.03f};
    frame.Rotation = glm::normalize(glm::quat(0.3f, -0.6f, 0.2f, 0.7f));
    frame.LinearVelocity = {120.4f, -310.9f, -686.f};
    frame.AngularVelocity = {3.1f, -0.25f, 12.f};
    frame.Gravity = true;

    SECTION("A frame quantizes within a millimetre and a tenth of a degree, and to itself again")
    {
        const BodyFrame cQuantized = Wire::Quantized(frame);
        CHECK(glm::distance(cQuantized.Position, frame.Position) < 1.f / 32);
        CHECK(std::abs(glm::dot(cQuantized.Rotation, frame.Rotation)) > std::cos(0.002f));
        CHECK(glm::distance(cQuantized.LinearVelocity, frame.LinearVelocity) < 0.25f);
        CHECK(Wire::Quantized(cQuantized) == cQuantized);
    }

    SECTION("A frame takes about BodyFrame::kWireBytes")
    {
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        Wire::Write(writer, frame);
        CHECK(writer.Size() <= BodyFrame::kWireBytes);
    }
}

TEST_CASE("Body states cross both ways, each as its receiver gets it", "[encoding.physics]")
{
    const auto roundTrip = []<class TFactory = NotifyMessageFactory>(const auto& acMessage, TFactory aFactory = {}) {
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        acMessage.Serialize(writer);
        Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        auto decoded = aFactory.Extract(reader);
        REQUIRE(decoded);
        using Message = std::remove_cvref_t<decltype(acMessage)>;
        return *CastUnique<Message>(std::move(decoded));
    };
    const BodyState cMoving{.Frame = {.Key = {.Object = GameId(0, 0x1A0F3), .Index = 2},
                                      .Position = {-182345.53f, 90211.2f, -1024.03f},
                                      .Rotation = glm::normalize(glm::quat(0.3f, -0.6f, 0.2f, 0.7f)),
                                      .LinearVelocity = {120.4f, -310.9f, -686.f},
                                      .Gravity = true},
                            .Author = BodyAuthor::kOther,
                            .AuthSeq = 300,
                            .GrabSeq = 2,
                            .Grabbed = true};
    const BodyState cRest{
        .Frame = {.Key = {.Actor = 0x22, .Index = 14}, .Position = {1.000001f, 2.f, 3.f}, .Knocked = true},
        .Author = BodyAuthor::kNone,
        .AuthSeq = 65535,
        .AtRest = true};
    NotifyBodyStates states;
    states.Tick = 123456789;
    states.States = {cMoving, cRest};
    const auto cDecoded = roundTrip(states);
    REQUIRE(cDecoded.States.size() == 2);
    CHECK(cDecoded.Tick == states.Tick);
    CHECK(cDecoded.States[0] == Wire::Quantized(cMoving));
    CHECK(cDecoded.States[1] == Wire::Quantized(cRest));
    CHECK(cDecoded.States[1].Frame.Position == cRest.Frame.Position);
    BodyStatesRequest request;
    request.Tick = 7;
    request.States = {cRest};
    CHECK(roundTrip(request, RequestMessageFactory{}).States[0] == Wire::Quantized(cRest));
}

TEST_CASE("Only in-flight loose parts lose precision across the request and notification", "[encoding.physics]")
{
    using namespace Coop;
    BodySample sample{{SubjectId{0x123456}}, ActionId{981}, 987654321123ULL, BodyPhase::Loose,
                      {GeneratedCell(0x3c, -43, 24), -175222.5f, 98345.75f, 15.75f, -1.23f, 0.23f}};
    const auto rotation = glm::normalize(glm::quat(0.3f, -0.6f, 0.2f, 0.7f));
    sample.parts = {{{-175222.45f, 98345.74f, 15.74f},
                     {rotation.x, rotation.y, rotation.z, rotation.w},
                     {120.41f, -310.94f, -686.33f},
                     {3.1003f, -0.256f, 12.145f}}};
    const auto cross = [](const auto& aMessage, auto aFactory) {
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        aMessage.Serialize(writer);
        Buffer::Reader reader(buffer.First(writer.Size()));
        const auto decoded = aFactory.Extract(reader);
        REQUIRE(decoded);
        REQUIRE_FALSE(reader.Failed());
        REQUIRE(reader.BitsLeft() < 8);
        const auto* result = MessageAs<std::remove_cvref_t<decltype(aMessage)>>(*decoded);
        REQUIRE(result);
        return *result;
    };

    SECTION("A packed part fits in 26 bytes and both hops preserve the action, cell and clock")
    {
        const auto first = sample.parts.front();
        sample.parts.resize(255, first);
        const auto request = cross(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
        const auto notice = cross(MessageFrom<NotifyBodySample>(request), NotifyMessageFactory{});
        for (const BodySample* copy : {static_cast<const BodySample*>(&request), static_cast<const BodySample*>(&notice)})
        {
            CHECK(copy->id == sample.id);
            CHECK(copy->action == sample.action);
            CHECK(copy->tick == sample.tick);
            CHECK(copy->root == sample.root);
            REQUIRE(copy->parts.size() == sample.parts.size());
            const auto& part = copy->parts.back();
            const auto& q = part.rotation;
            const auto& original = sample.parts.back();
            CHECK(std::abs(part.position.x - original.position.x) <= 1.f / 64);
            CHECK(std::abs(part.position.y - original.position.y) <= 1.f / 64);
            CHECK(std::abs(part.position.z - original.position.z) <= 1.f / 64);
            CHECK(std::abs(glm::dot(rotation, glm::quat(q.w, q.x, q.y, q.z))) > std::cos(0.003f));
            CHECK(std::abs(part.linear.x - original.linear.x) <= 1.f / 8);
            CHECK(std::abs(part.angular.y - original.angular.y) <= 1.f / 1024);
        }
        CHECK(ToBytes(request).size() <= 64 + 26 * sample.parts.size());
        CHECK(ToBytes(notice).size() <= 64 + 26 * sample.parts.size());
    }

    SECTION("Axis-aligned poses can sleep at the sent rotation without a quantization turn")
    {
        sample.parts.push_back({});
        sample.parts.front().rotation = {0, 0, 1, 0};
        const auto request = cross(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
        const auto notice = cross(MessageFrom<NotifyBodySample>(request), NotifyMessageFactory{});
        REQUIRE(notice.parts.size() == 2);
        CHECK(notice.parts.front().rotation == sample.parts.front().rotation);
        CHECK(notice.parts.back().rotation == BodyRotation{});
    }

    SECTION("Only out-of-range position vectors count towards the worldspace escape rate")
    {
        sample.parts = {{{-262144.f, 262143.96875f, 0}}, {{0, 262144.f, 0}}, {{-262144.03125f, 0, 0}}};
        sample.parts.front().linear.x = 9000.f;
        const auto request = cross(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
        CHECK(request.PositionEscapes() == 2);
        CHECK(request.parts == sample.parts);
    }

    SECTION("Large coordinates, fast bodies and invalid readings are never clamped into plausible motion")
    {
        auto& part = sample.parts.front();
        part.position = {-300000.5f, 262144.f, 9000000.f};
        part.linear = {8192.f, -12456.f, 0};
        part.angular = {-78.f, 64.f, 0};
        const auto request = cross(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
        const auto notice = cross(MessageFrom<NotifyBodySample>(request), NotifyMessageFactory{});
        REQUIRE(notice.parts.size() == 1);
        CHECK(notice.parts.front().position == part.position);
        CHECK(notice.parts.front().linear == part.linear);
        CHECK(notice.parts.front().angular == part.angular);
        part.position = {std::numeric_limits<float>::quiet_NaN(), 0, 0};
        part.linear = {0, std::numeric_limits<float>::infinity(), 0};
        part.rotation = {0, 0, 0, 0};
        const auto invalid = cross(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
        REQUIRE(invalid.parts.size() == 1);
        CHECK(std::isnan(invalid.parts.front().position.x));
        CHECK(std::isinf(invalid.parts.front().linear.y));
        CHECK(invalid.parts.front().rotation == part.rotation);
    }

    SECTION("Reliable claims, rests and stored samples keep every float")
    {
        for (const auto change : {BodyChange::Touch, BodyChange::Rest})
        {
            const BodyEdit edit{change, {SubjectId{2}, LifeId{4}}, sample};
            CHECK(cross(MessageFrom<RequestBodyEdit>(edit), RequestMessageFactory{}).sample == sample);
            const BodyTrack track{sample, PlayerId{2}, change == BodyChange::Rest};
            CHECK(cross(MessageFrom<NotifyBodyTrack>(track), NotifyMessageFactory{}).latest == sample);
        }
        CHECK(Quantized(sample) == sample);
    }
}

TEST_CASE("A drag carries the whole ordered ragdoll and exact writer clock through both factories",
          "[encoding.physics]")
{
    const Coop::ActorLife dragger{Coop::SubjectId{87}, Coop::LifeId{4}};
    const Coop::BodySample sample{{Coop::SubjectId{0x100000034}, Coop::LifeId{31}},
                                  Coop::ActionId{91},
                                  1234567891234ULL,
                                  Coop::BodyPhase::Dead,
                                  {Coop::SubjectId{12}, 3, 4, 5},
                                  {{{-101, 2, 3}, {}, {4, 5, 6}, {7, 8, 9}}, {{11, 12, 13}, {0, 1, 0, 0}}}};
    const auto check = [](const auto& aMessage, auto aFactory) {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        aMessage.Serialize(writer);
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        const auto decoded = aFactory.Extract(reader);
        REQUIRE(decoded);
        using Message = std::remove_cvref_t<decltype(aMessage)>;
        const auto* result = MessageAs<Message>(*decoded);
        REQUIRE(result);
        using Payload = Message::Payload;
        CHECK(static_cast<const Payload&>(*result) == static_cast<const Payload&>(aMessage));
    };
    check(MessageFrom<RequestBodyEdit>({Coop::BodyChange::Drag, dragger, sample}), RequestMessageFactory{});
    check(MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), RequestMessageFactory{});
    check(MessageFrom<NotifyBodyTrack>({sample, Coop::PlayerId{2}, false, dragger}), NotifyMessageFactory{});
    check(MessageFrom<NotifyBodySample>(Coop::BodyPoint{sample}), NotifyMessageFactory{});
    check(MessageFrom<NotifyBodySetting>({Coop::SubjectId{501}, 4, true}), NotifyMessageFactory{});
}

TEST_CASE("A player-made enchantment is the same item in every game", "[encoding.items]")
{
    // Each game makes its own form for it (a created 0xFF id): the same effects are the same enchantment.
    Inventory::Entry host;
    host.BaseId = GameId(0, 0x12EB7);
    host.Count = 1;
    host.ExtraEnchantId = GameId(ObjectChange::kCreatedModId, 0x88A);
    host.EnchantData.IsWeapon = true;
    host.EnchantData.Effects.push_back({25.f, 0, 1, 12.5f, GameId(0, 0x4605A)});
    Inventory::Entry guest = host;
    guest.ExtraEnchantId = GameId(ObjectChange::kCreatedModId, 0x913);
    CHECK(host == guest);
    CHECK(host.CanBeMerged(guest));

    guest.EnchantData.Effects[0].Magnitude = 30.f;
    CHECK_FALSE(host.CanBeMerged(guest));
    // A plugin's enchantment is its id.
    host.ExtraEnchantId = GameId(0, 0x49BB7);
    guest = host;
    guest.ExtraEnchantId = GameId(0, 0x45C2A);
    CHECK_FALSE(host.CanBeMerged(guest));
}

TEST_CASE("An owner's effect lists are cut at their maximum", "[encoding.traps]")
{
    // Each list holds at most kMaxEffects: a longer one goes out cut, the next field still read in its place.
    ActiveEffectsRequest many;
    many.SessionId = 9;
    many.EffectIds.assign(257, GameId(0, 0x13CA9));
    many.Held.assign(257, {GameId(0, 0x12FCD), GameId(0, 0x13CA9)});
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    many.Serialize(writer);
    Buffer::Reader reader(&buffer);
    const auto decoded = RequestMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    const auto& cDecoded = static_cast<const ActiveEffectsRequest&>(*decoded);
    CHECK(cDecoded.EffectIds.size() == Payloads::ActiveEffects::kMaxEffects);
    CHECK(cDecoded.Held.size() == Payloads::ActiveEffects::kMaxEffects);
}

namespace
{
GraphOps GraphOpsBatch(uint64_t aFirstTick, uint32_t aActor, uint32_t aFirstUpdate, std::vector<GraphOp> aOps,
                       size_t aFrames)
{
    GraphOps ops;
    for (size_t i = 0; i < aFrames; ++i)
        ops.Frames.push_back({aFirstTick + i, 0.0166f + 0.0001f * static_cast<float>(i)});
    ops.Runs.push_back({aActor, aFirstUpdate, std::move(aOps)});
    return ops;
}
} // namespace

TEST_CASE("Graph ops round trip exactly", "[encoding.graph_ops]")
{
    const float cOdd = std::bit_cast<float>(0x7FC00001u); // a NaN's payload survives: values go as bits
    GraphOps ops = GraphOpsBatch(
        1000, 7, 0,
        {{.Frame = 0, .Seed = GraphSeed{11, 12}, .Changed = {{0, 0x42A343EB}, {40, std::bit_cast<uint32_t>(cOdd)}}},
         {.Event = true, .EventId = 513, .Changed = {{48, 1}}},
         {.Event = true, .EventId = 77, .ClipSet = 4},  // a clip load: an instant interaction's set
         {.Event = true, .EventId = 78, .ClipSet = 47}, // a movement idle's
         {.Frame = 1},
         {.Generate = true},                                                       // its generate pass, with the update
         {.Frame = 2, .Changed = {{0, 0x42A343EC}}, .Picks = {{31, -1}, {40, 3}}}, // its nodes' picks
         {.Generate = true},
         {.Frame = 3, .Picks = {{31, 2}}}, // a pick alone is no empty update
         {.Generate = true},
         {.Frame = 4},
         {.Event = true, .EventId = 6},
         {.Generate = true}, // after something else: an op of its own
         {.Frame = 5}},      // a skipped frame
        6);
    ops.Runs.push_back({9, 40, {{.Frame = 0, .Changed = {{0, 0x42A343EC}, {700, 9}}}, {.Frame = 1}}});
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, ops);
    Wire::Buffer::Reader reader(&buffer);
    GraphOps read;
    Wire::Read(reader, read);
    REQUIRE_FALSE(reader.Failed());
    CHECK(read == ops);
}

TEST_CASE("An update that changes nothing costs a bit", "[encoding.graph_ops]")
{
    // With its generate pass after it, as every frame a graph updates in has.
    std::vector<GraphOp> idle{{.Frame = 0}, {.Generate = true}};
    for (uint32_t i = 1; i < 60; ++i)
    {
        idle.push_back({.Frame = i});
        idle.push_back({.Generate = true});
    }
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    WriteGraphRun(writer, {7, 0, idle});
    CHECK(writer.Size() <= 3 + 3 + 8); // id, first update and count; the first op; then 59 bits
    Wire::Buffer::Reader reader(&buffer);
    GraphOpsRun read;
    REQUIRE(ReadGraphRun(reader, read, 60));
    CHECK(read.Ops == idle);
}

TEST_CASE("Graph ops reject truncated and impossible input", "[encoding.graph_ops]")
{
    const GraphOps cOps = GraphOpsBatch(
        50, 3, 0, {{.Frame = 0, .Changed = {{2, 5}, {9, 0xFFFFFFFF}}}, {.Event = true, .EventId = 4}, {.Frame = 1}}, 2);
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, cOps);
    const size_t cBytes = writer.Size();
    for (size_t size = 0; size + 1 < cBytes; ++size)
    {
        Wire::Buffer::Reader reader(std::span<const uint8_t>(buffer.GetData(), size));
        GraphOps read;
        Wire::Read(reader, read);
        CHECK(reader.Failed());
        CHECK(read == GraphOps{});
    }
    // An update in a frame the batch does not have.
    Wire::Buffer bad;
    Wire::Buffer::Writer badWriter(&bad);
    Wire::Write(badWriter, GraphOpsBatch(50, 3, 0, {{.Frame = 3}}, 2));
    Wire::Buffer::Reader badReader(&bad);
    GraphOps read;
    Wire::Read(badReader, read);
    CHECK(badReader.Failed());
}

TEST_CASE("The host's eye of a guest round-trips, unseen and seen", "[encoding][stealth]")
{
    for (const auto& [cLevel, cSeeing, cStealth] :
         {std::tuple{NotifyStealthEye::kUnseen, 0u, 100.f}, std::tuple{146, 2u, 0.f}, std::tuple{-7, 1u, 79.5f}})
    {
        NotifyStealthEye eye;
        eye.body = {Coop::SubjectId{5}, Coop::LifeId{1}};
        eye.detected = {{Coop::SubjectId{133}, Coop::LifeId{16}}};
        eye.pending = {Coop::SubjectId{0x80000000ff000123ULL}};
        eye.Level = cLevel;
        eye.Seeing = cSeeing;
        eye.Stealth = cStealth;
        Buffer buffer;
        Buffer::Writer writer(&buffer);
        eye.Serialize(writer);
        Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        auto message = NotifyMessageFactory{}.Extract(reader);
        REQUIRE(message);
        CHECK(*CastUnique<NotifyStealthEye>(std::move(message)) == eye);
    }
}

TEST_CASE("A record part longer than 64 KB round-trips whole", "[encoding][record-parts]")
{
    // A full items part of a large inventory (review of PR #83): WriteString's 16-bit length would cut it.
    RecordPart part{RecordKind::kItems, 7, std::string(70000, '\x5A')};
    part.Bytes[69999] = '\x01';
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    Wire::Write(writer, part);
    Buffer::Reader reader(&buffer);
    RecordPart read;
    Wire::Read(reader, read);
    CHECK(read.Kind == RecordKind::kItems);
    CHECK(read.Version == 7);
    CHECK(read.Bytes == part.Bytes);
}

namespace
{
// [opcode][varints]: a message as any sender could craft it.
std::vector<uint8_t> Crafted(uint8_t aOpcode, std::initializer_list<uint64_t> aVarInts)
{
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    writer.WriteBits(aOpcode, 8);
    for (const uint64_t cValue : aVarInts)
        Serialization::WriteVarInt(writer, cValue);
    return {buffer.GetData(), buffer.GetData() + writer.Size()};
}

template <class TMessage> std::vector<uint8_t> Written(const TMessage& acMessage)
{
    Buffer buffer;
    Buffer::Writer writer(&buffer);
    acMessage.Serialize(writer);
    return {buffer.GetData(), buffer.GetData() + writer.Size()};
}

// The whole of acBytes decodes; every cut short of its end decodes to nothing.
template <class TFactory> void CheckEveryCutFails(const std::vector<uint8_t>& acBytes, const TFactory& acFactory)
{
    Buffer::Reader whole{std::span(acBytes)};
    REQUIRE(acFactory.Extract(whole));
    for (size_t size = 0; size < acBytes.size(); ++size)
    {
        Buffer::Reader reader{std::span(acBytes.data(), size)};
        INFO("cut at " << size << " of " << acBytes.size());
        CHECK_FALSE(acFactory.Extract(reader));
    }
}
} // namespace

TEST_CASE("A count is bounded by its maximum and by the bits left", "[encoding.decoder]")
{
    SECTION("within both, it is read")
    {
        const auto cBytes = Crafted(0, {3, 0, 0, 0});
        Buffer::Reader reader{std::span(cBytes)};
        uint64_t opcode = 0;
        REQUIRE(reader.ReadBits(opcode, 8));
        CHECK(Serialization::ReadCount(reader, 3) == 3);
        CHECK_FALSE(reader.Failed());
    }
    SECTION("past its maximum, the reader fails")
    {
        const auto cBytes = Crafted(0, {4, 0, 0, 0, 0});
        Buffer::Reader reader{std::span(cBytes)};
        uint64_t opcode = 0;
        REQUIRE(reader.ReadBits(opcode, 8));
        CHECK(Serialization::ReadCount(reader, 3) == 0);
        CHECK(reader.Failed());
    }
    SECTION("past the bits left, the reader fails")
    {
        const auto cBytes = Crafted(0, {9});
        Buffer::Reader reader{std::span(cBytes)};
        uint64_t opcode = 0;
        REQUIRE(reader.ReadBits(opcode, 8));
        CHECK(Serialization::ReadCount(reader, 1000) == 0);
        CHECK(reader.Failed());
    }
    SECTION("a short read stays failed")
    {
        const uint8_t cByte = 0;
        Buffer::Reader reader{std::span(&cByte, 1)};
        uint64_t value = 0;
        CHECK_FALSE(reader.ReadBits(value, 16));
        CHECK(reader.ReadBits(value, 8));
        CHECK(reader.Failed());
    }
}

TEST_CASE("A crafted count of 2^40 is dropped at once", "[encoding.decoder]")
{
    const uint64_t cHuge = uint64_t{1} << 40;
    SECTION("references moved, both ways")
    {
        const auto cRequest = Crafted(kReferencesMoveRequest, {7, cHuge});
        Buffer::Reader request{std::span(cRequest)};
        CHECK_FALSE(RequestMessageFactory{}.Extract(request));
        const auto cNotify = Crafted(kNotifyReferencesMove, {7, cHuge});
        Buffer::Reader notify{std::span(cNotify)};
        CHECK_FALSE(NotifyMessageFactory{}.Extract(notify));
    }
    SECTION("other messages sized by a count")
    {
        const auto cItems = Crafted(kNotifyPartyItems, {cHuge});
        Buffer::Reader items{std::span(cItems)};
        CHECK_FALSE(NotifyMessageFactory{}.Extract(items));
        // A cell (two varints), then the count.
        const auto cCell = Crafted(kCellStateRequest, {0, 1, cHuge});
        Buffer::Reader cell{std::span(cCell)};
        CHECK_FALSE(RequestMessageFactory{}.Extract(cell));
        // A container, an item (two varints each) and a count, then the stacks.
        const auto cContainer = Crafted(kContainerChangeRequest, {0, 1, 0, 2, 1, cHuge});
        Buffer::Reader container{std::span(cContainer)};
        CHECK_FALSE(RequestMessageFactory{}.Extract(container));
    }
    SECTION("a count within the message's maximum but past its bytes")
    {
        const auto cItems = Crafted(kNotifyPartyItems, {100});
        Buffer::Reader items{std::span(cItems)};
        CHECK_FALSE(NotifyMessageFactory{}.Extract(items));
    }
}

TEST_CASE("A truncated message decodes to nothing, not zeros", "[encoding.decoder]")
{
    ReferencesMoveRequest move;
    move.Tick = 12345;
    auto& update = move.Updates[42];
    update.UpdatedMovement.Position = {1.f, 2.f, 3.f};
    update.ActionEvents.emplace_back().EventName = "attackStart";
    CheckEveryCutFails(Written(move), RequestMessageFactory{});

    NotifyPartyItems items;
    items.Items.resize(2);
    items.Items[0].BaseId = GameId(0, 0x12EB7);
    items.Items[0].ExtraName = "[Q] Iron Sword";
    items.Items[1].BaseId = GameId(0, 0x93B08);
    CheckEveryCutFails(Written(items), NotifyMessageFactory{});

    AuthenticationRequest join;
    join.Username = "Lydia";
    join.HeldSaves = {std::string(32, 'a')};
    join.Choosing = true;
    auto bytes = Written(join);
    // Its last two bytes hold only Choosing and CharacterId (0): without them, it is another build's request (below),
    // cut anywhere before.
    bytes.resize(bytes.size() - 2);
    CheckEveryCutFails(bytes, RequestMessageFactory{});
}

TEST_CASE("Another build's join request without Choosing still reads, for the version check's refusal",
          "[encoding.decoder]")
{
    AuthenticationRequest join;
    join.Version = "other-build";
    join.HeldSaves = {std::string(32, 'a')};
    join.Choosing = true;
    join.CharacterId = 7;
    auto bytes = Written(join);
    bytes.resize(bytes.size() - 2); // Choosing and CharacterId
    Buffer::Reader reader{std::span(bytes)};
    const auto pMessage = RequestMessageFactory{}.Extract(reader);
    REQUIRE(pMessage);
    const auto& cRead = static_cast<const AuthenticationRequest&>(*pMessage);
    CHECK(cRead.Version == "other-build");
    CHECK(cRead.HeldSaves == join.HeldSaves);
    CHECK_FALSE(cRead.Choosing);
    CHECK(cRead.CharacterId == 0);
}

TEST_CASE("A join request's last flag reads from one left bit, its saves' ids only as digests", "[encoding][join]")
{
    Payloads::AuthenticationRequest sent;
    sent.Username = "abc";
    sent.Choosing = true;
    sent.HeldSaves = {std::string(32, 'a'), std::string(32, 'b')};
    // As a build before CharacterId wrote it: up to Choosing, the last byte padded.
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::WriteArchive archive(writer);
    archive(sent.Game, sent.Version, sent.UserMods, sent.Username, sent.WorldSpaceId, sent.CellId, sent.Level,
            sent.PlayerTime, sent.PlayerKey, sent.WantsWorld, sent.HasCharacter,
            Wire::List(sent.HeldSaves, Payloads::AuthenticationRequest::kMaxHeldSaves), sent.Choosing);
    Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
    Payloads::AuthenticationRequest read;
    Wire::Read(reader, read);
    CHECK(read.Choosing);
    CHECK(read.CharacterId == 0);
    CHECK(read.HeldSaves == sent.HeldSaves);

    sent.HeldSaves[1] = "short";
    CHECK(Wire::Quantized(sent).HeldSaves.empty());
}

TEST_CASE("A crime's owner quantity past 32 bits stays too large, and its lines share one budget", "[encoding][crime]")
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, GameId(0, 0x12EB7));
    Wire::Serialization::WriteVarInt(writer, 0x1'0000'0005ull);
    Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
    CrimeItemOwner owner;
    Wire::Read(reader, owner);
    CHECK(owner.Count == UINT32_MAX);

    // Two lines, the first with every owner the budget leaves: the second's list has room for none.
    Payloads::Crime crime;
    crime.Items.resize(2);
    crime.Items[0].Owners.resize(Payloads::Crime::kMaxEntries - 2, CrimeItemOwner{GameId(0, 7), 1});
    crime.Items[1].Owners.resize(1, CrimeItemOwner{GameId(0, 7), 1});
    Wire::Buffer crimeBuffer;
    Wire::Buffer::Writer crimeWriter(&crimeBuffer);
    Wire::Write(crimeWriter, crime);
    Wire::Buffer::Reader crimeReader(std::span(crimeBuffer.GetData(), crimeWriter.Size()));
    Payloads::Crime read;
    Wire::Read(crimeReader, read);
    CHECK(crimeReader.Failed());
}

TEST_CASE("Follower requests and observations preserve both actor lives", "[encoding.followers]")
{
    const Coop::ActorLife player{Coop::SubjectId{87}, Coop::LifeId{4}};
    const Coop::ActorLife dog{Coop::SubjectId{0x80000000ff000037}, Coop::LifeId{13}};
    const auto check = [](const auto& aMessage, auto aFactory) {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        aMessage.Serialize(writer);
        Wire::Buffer::Reader reader(std::span(buffer.GetData(), writer.Size()));
        const auto decoded = aFactory.Extract(reader);
        REQUIRE(decoded);
        using Message = std::remove_cvref_t<decltype(aMessage)>;
        const auto* result = MessageAs<Message>(*decoded);
        REQUIRE(result);
        using Payload = Message::Payload;
        CHECK(static_cast<const Payload&>(*result) == static_cast<const Payload&>(aMessage));
    };
    check(MessageFrom<RequestFollowerPress>({player, dog, 777}), RequestMessageFactory{});
    check(MessageFrom<NotifyFollower>({dog, player, true, false}), NotifyMessageFactory{});
    check(MessageFrom<NotifyFollower>({dog, {}, true, true}), NotifyMessageFactory{});
    check(MessageFrom<NotifyFollower>({dog, {}, false, false}), NotifyMessageFactory{});
}
