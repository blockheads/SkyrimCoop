#include <Messages/CharacterSheetMessages.h>
#include <fake/RewardGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(RewardGames, "Only the offered character and current life can advance the next reward with a sheet",
                 "[rewards][authority]")
{
    Start();
    Join(away);
    away.native.ready = false;
    const auto send = [&](CharacterId id, ActorLife body, uint64_t through) {
        Session sender(world, ben, ana);
        auto sheet = Trained();
        sheet.perkPoints = 33;
        sender.Send(MessageFrom<RequestCharacterSheet>({id, body, sheet, through}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        Frame();
    };
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    send(guestId, second, 1);
    CHECK(host.PlayingCharacter(ben) == before);
    Story({.kind = Award::AddPerkPoints, .count = 3});
    Frame();
    REQUIRE(host.Grant({token, 1}));
    Story({.kind = Award::AddPerkPoints, .count = 5});
    Frame(3);
    send(hostId, second, 1);
    send(guestId, first, 1);
    send(guestId, second, 2); // The item is a barrier, even when another award follows it.
    send(guestId, second, 3);
    CHECK(host.PlayingCharacter(ben) == before);
    away.native.ready = true;
    now += 1000;
    Frame(12);
    const auto after = host.PlayingCharacter(ben);
    REQUIRE(after);
    CHECK(after->receivedThrough == 3);
    CHECK(after->bag.at(StackKey{token}) == 1);
    CHECK(after->sheet->perkPoints == 8);
    send(guestId, second, 3);
    CHECK(host.PlayingCharacter(ben) == after);
}

TEST_CASE_METHOD(RewardGames, "Practice can update only the sending character's current life and settled sheet",
                 "[progress][authority][req:party/each-players-own:R5]")
{
    Start();
    Join(away);
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    const auto send = [&](CharacterId id, ActorLife body, SkillUpdates skills) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestSkillPractice>({id, body, std::move(skills)}));
        for (auto& packet : sender.Outgoing())
        {
            CHECK(packet.bytes.size() < 96);
            host.Bind(ben).Receive(std::move(packet.bytes));
        }
        Frame();
    };
    send(hostId, first, {{2, 99}});
    send(guestId, first, {{2, 88}});
    send(guestId, second, {{2, 4}, {18, 44}});
    CHECK(host.PlayingCharacter(ben) == before);
    CHECK(host.PlayingCharacter(ana)->sheet->skills[2].experience == 0);

    const auto old = host.SavingRecords();
    send(guestId, second, {{2, 4.25f}});
    auto expected = *before;
    expected.sheet->skills[2].experience = 4.25f;
    CHECK(host.PlayingCharacter(ben) == expected);
    const auto changed = host.SavingRecords();
    REQUIRE(changed);
    CHECK(changed != old);
    send(guestId, second, {{2, 4.25f}});
    CHECK(host.SavingRecords() == changed);

    away.native.deferred = true;
    Story({.kind = Award::AdvanceSkill, .amount = 4, .name = "OneHanded"});
    Frame(4);
    send(guestId, second, {{0, 4}});
    CHECK(host.PlayingCharacter(ben) == expected);
}

TEST_CASE_METHOD(RewardGames, "Personal field reports can only update existing slots on the sender's settled life",
                 "[progress][scripts][authority][req:party/each-players-own:R9]")
{
    auto& quest = away.profile.sheet->personal.scripts[100];
    quest.fields = {{"needs", "stage", FieldKind::Integer, 1}, {"needs", "age", FieldKind::ElapsedDays, 0},
                    {"cold", "stage", FieldKind::Boolean, 0}};
    quest.clocksKnown = true;
    quest.game = {300, true};
    home.profile.sheet->personal.scripts[100] = quest;
    Start();
    Join(away);
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    REQUIRE(before->sheet);
    REQUIRE(before->sheet->personal.scripts.at(100) == quest);
    const auto send = [&](CharacterId id, ActorLife body, const ScriptUpdates& updates) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestScriptFields>({id, body, updates}));
        auto packets = sender.Outgoing();
        REQUIRE(packets.size() == 1);
        CHECK(packets.front().reliable);
        if (updates.size() == 1 && updates.front().fields.size() == 1)
            CHECK(packets.front().bytes.size() < 96);
        host.Bind(ben).Receive(std::move(packets.front().bytes));
        Frame();
    };

    const ScriptField stage{"needs", "stage", FieldKind::Integer, 4};
    const ScriptUpdates update{{100, {stage}}};
    const auto old = host.SavingRecords();
    REQUIRE(old);
    send(hostId, first, update); // Both players have this slot. Ben still cannot update Ana's sheet.
    send(hostId, second, update);
    send(guestId, first, update);
    send(guestId, {second.actor, LifeId{99}}, update);
    send(guestId, second, {{100, {stage}}, {100, {quest.fields.back()}}});
    send(guestId, second, {{100, {stage}}, {101, {stage}}});
    send(guestId, second, {{100, {stage, stage}}});
    send(guestId, second, {{100, {stage, {"other", "stage", FieldKind::Integer, 1}}}});
    send(guestId, second, {{100, {stage, {"cold", "unknown", FieldKind::Boolean, 1}}}});
    send(guestId, second, {{100, {stage, {"cold", "stage", FieldKind::Integer, 1}}}});
    send(guestId, second, {{100, {stage, {"cold", "stage", static_cast<FieldKind>(255), 1}}}});
    send(guestId, second, {{100, {stage, {"cold", "stage", FieldKind::Boolean, 2}}}});
    send(guestId, second, {{100, {stage, quest.fields[1]}}});
    CHECK(host.PlayingCharacter(ben) == before);
    CHECK(host.SavingRecords() == old);
    CHECK(host.PlayingCharacter(ana)->sheet->personal.scripts.at(100) == quest);

    send(guestId, second, update);
    auto expected = *before;
    expected.sheet->personal.scripts.at(100).fields.front() = stage;
    CHECK(host.PlayingCharacter(ben) == expected);
    const auto changed = host.SavingRecords();
    REQUIRE(changed);
    CHECK(changed != old);
    const auto refused = host.ScriptInput()->PersonalStatus().refusedFields;
    send(guestId, second, update);
    CHECK(host.SavingRecords() == changed);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == refused);

    away.native.deferred = true;
    Story({.kind = Award::AdvanceSkill, .amount = 4, .name = "OneHanded"});
    Frame(4);
    send(guestId, second, {{100, {quest.fields.front()}}});
    CHECK(host.PlayingCharacter(ben) == expected);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == refused + 1);
}

TEST_CASE("Personal row packets bound both counts before reading the fields",
          "[progress][scripts][authority][req:party/each-players-own:R9]")
{
    Payloads::ScriptFieldUpdate report{guestId, second, {}};
    for (uint32_t id = 1; id <= kMaxPersonalQuests; ++id)
    {
        auto& quest = report.quests.emplace_back();
        quest.quest = id;
        for (uint32_t i = 0; i < kMaxScriptFields; ++i)
            quest.fields.push_back({"needs", std::to_string(i), FieldKind::Integer, i});
    }
    Payloads::ScriptFieldUpdate received;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(report), received));
    REQUIRE(received == report);
    SECTION("Too many quests")
    {
        report.quests.emplace_back();
    }
    SECTION("Too many fields on one quest")
    {
        report.quests.front().fields.emplace_back();
    }
    SECTION("Overlong variable name")
    {
        report.quests.front().fields.front().name.resize(129, 'a');
    }
    CHECK_FALSE(Wire::FromBytes(Wire::ToBytes(report), received));
}

TEST_CASE_METHOD(RewardGames, "Only a current well-formed field mismatch can ask a guest for another sheet",
                 "[scripts][progress][authority][req:party/each-players-own:R9]")
{
    Start();
    Join(away);
    const ScriptField row{"needs", "stage", FieldKind::Integer, 4};
    const ScriptUpdates missing{{100, {row}}};
    const auto send = [&](CharacterId id, ActorLife body, const ScriptUpdates& updates) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestScriptFields>({id, body, updates}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };
    const auto requests = [&] {
        host.UpdateAt(now);
        int count{};
        for (const auto& packet : host.Outgoing())
        {
            Wire::Buffer::Reader reader(packet.bytes);
            WorldId stamp{};
            Wire::Read(reader, stamp);
            uint64_t opcode{};
            if (reader.ReadBits(opcode, sizeof(NotifyOpcode) * 8) && opcode == kNotifySheetRequest)
            {
                CHECK(packet.reliable);
                CHECK(packet.destination == ben);
                Payloads::SheetRequest request;
                Wire::Read(reader, request);
                CHECK_FALSE(reader.Failed());
                CHECK(request.id == guestId);
                CHECK(request.body == second);
                ++count;
            }
        }
        host.BetweenFrames();
        return count;
    };
    send(hostId, second, missing);
    send(guestId, first, missing);
    send(guestId, second, {{100, {row, row}}});
    send(guestId, second, {{100, {row}}, {101, {{"cold", "stage", FieldKind::Boolean, 2}}}});
    CHECK(requests() == 0);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == 4);

    send(guestId, second, missing);
    send(guestId, second, missing);
    CHECK(requests() == 1);
    ++now;
    send(guestId, second, missing);
    CHECK(requests() == 0);
    now += 10000;
    send(guestId, second, missing);
    CHECK(requests() == 1);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == 8);
    CHECK(host.PlayingCharacter(ben)->sheet->personal.scripts.empty());
}
