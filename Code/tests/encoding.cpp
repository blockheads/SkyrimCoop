#include <Messages/AdmissionMessages.h>
#include <Messages/BodyMessages.h>
#include <Messages/FollowerMessages.h>
#include <Messages/JoinMessages.h>
#include <Messages/JusticeMessages.h>
#include <Messages/PlaybackMessages.h>
#include <Messages/StealthMessages.h>
#include <Messages/WorldMessages.h>
#include <Values/Sorcery.h>
#include <Values/StackKey.h>
#include <Wire/NotifyMessageFactory.h>
#include <Wire/RequestMessageFactory.h>
#include <Wire/Serialization.h>

#include <array>
#include <bit>
#include <catch2/catch.hpp>
#include <glm/gtc/quaternion.hpp>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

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

TEST_CASE("Background save offers and chunks round-trip through their factories", "[encoding.join]")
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

    SECTION("A full library carries sixteen binary digests, including embedded zeroes")
    {
        SaveHeldRequest held;
        for (size_t i = 0; i < SaveHeldRequest::kMaxSaves; ++i)
            held.Saves.emplace_back(32, static_cast<char>(i));
        roundTrip(held, RequestMessageFactory{});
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

TEST_CASE("List sizes are rejected before allocation, including a short list with missing entries",
          "[encoding.decoder]")
{
    for (const uint64_t count : {uint64_t{8}, uint64_t{1} << 40})
    {
        const auto offer = Crafted(kSaveHeldRequest, {count});
        Buffer::Reader saves{std::span(offer)};
        CHECK_FALSE(RequestMessageFactory{}.Extract(saves));

        for (const auto opcode : {kNotifyGlobals, kNotifyPartyCrime})
        {
            const auto rows = Crafted(opcode, {count});
            Buffer::Reader reader{std::span(rows)};
            CHECK_FALSE(NotifyMessageFactory{}.Extract(reader));
        }
    }
}

TEST_CASE("Every truncation of a save offer, chunk or publication fails", "[encoding.decoder]")
{
    SaveHeldRequest offer;
    offer.Saves.emplace_back(32, 'h');
    CheckEveryCutFails(Written(offer), RequestMessageFactory{});
    NotifySaveChunk chunk;
    chunk.Save = offer.Saves.front();
    chunk.Base = std::string(32, 'b');
    chunk.Size = 100;
    chunk.Total = 3;
    chunk.Ahead = true;
    chunk.Data = "abc";
    CheckEveryCutFails(Written(chunk), NotifyMessageFactory{});
    NotifyPartyCrime crime;
    crime.holds.emplace_back();
    CheckEveryCutFails(Written(crime), NotifyMessageFactory{});
}

TEST_CASE("Actor samples keep the exact cell, place and life without forwarding the owner's light",
          "[encoding.movement]")
{
    RequestActorSample sample;
    sample.body = {Coop::SubjectId{174}, Coop::LifeId{8}};
    sample.action = Coop::ActionId{798};
    sample.tick = 99999;
    sample.place = {Coop::SubjectId{0x100040a}, -45687.625f, 250000.125f, -30000.625f, 1.2f, -0.8f};
    sample.light = -17;
    const auto request = Written(sample);
    Buffer::Reader reader{std::span(request)};
    auto decoded = RequestMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    CHECK(*CastUnique<RequestActorSample>(std::move(decoded)) == sample);
    const auto seen = MessageFrom<NotifyActorSample>(static_cast<const Coop::ActorSample&>(sample));
    CHECK(Written(seen).size() < request.size());
    CHECK(Written(seen).size() <= 65);
    CheckEveryCutFails(Written(seen), NotifyMessageFactory{});
}

TEST_CASE("Created enchantments keep their ordered effect values and distinguish a changed magnitude",
          "[encoding.items]")
{
    Coop::StackKey host{Coop::ItemId{0x12eb7}};
    host.weapon = true;
    host.effects.push_back({Coop::ItemId{0x4605a}, 25.f, 0, 1, 12.5f});
    host.effects.push_back({Coop::ItemId{0x4605c}, 1.f, 5, 2, 2.5f});
    Coop::StackKey guest;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(host), guest));
    CHECK(guest == host);
    guest.effects.front().magnitude = 30.f;
    CHECK_FALSE(guest == host);
    host.enchantment = Coop::ItemId{0x49bb7};
    guest = host;
    guest.enchantment = Coop::ItemId{0x45c2a};
    CHECK_FALSE(guest == host);
}

TEST_CASE("No oversized recipes", "[encoding.items]")
{
    Coop::SpellRecipe sent, read;
    sent.effects.resize(256, {Coop::ItemId{456}});
    CHECK(Wire::FromBytes(Wire::ToBytes(sent), read));
    sent.effects.push_back(sent.effects.front());
    CHECK_FALSE(Wire::FromBytes(Wire::ToBytes(sent), read));
}

TEST_CASE("A graph restore preserves its binary state beyond 64 KB and rejects incomplete state",
          "[encoding.graph]")
{
    const auto size = GENERATE(65536, 100000, 1024 * 1024);
    RequestGraphPoint point;
    point.state.assign(static_cast<size_t>(size), '\0');
    point.state.back() = 'x';
    point.variables.words = {0xff00ff00, 0, 1};
    point.clips.push_back({1, "walk"});
    auto bytes = Written(point);
    Buffer::Reader reader{std::span(bytes)};
    auto decoded = RequestMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    CHECK(*CastUnique<RequestGraphPoint>(std::move(decoded)) == point);
    bytes.pop_back();
    Buffer::Reader cut{std::span(bytes)};
    CHECK_FALSE(RequestMessageFactory{}.Extract(cut));
}

TEST_CASE("Graph runs keep the baseline, node picks, ordered variable updates and clip loads",
          "[encoding.graph]")
{
    using namespace Coop;
    GraphInput first{.kind = GraphOperation::Update, .tick = 42, .step = 1.f / 60.f};
    first.variables.words.resize(40, 0x7faabbcc);
    first.picks = {{12, -2}, {15, 22}};
    GraphInput delta{.kind = GraphOperation::Event, .event = 0x1234, .incremental = true};
    delta.variables.seed = 42;
    delta.changes = {{0, 0}, {7, 1}};
    const GraphInput load{.kind = GraphOperation::Load, .clip = {1, "walk"}};
    CHECK(Wire::ToBytes(delta).size() < Wire::ToBytes(first).size());
    NotifyGraphRun batch;
    batch.inputs = {first, delta, load};
    const auto bytes = Written(batch);
    CheckEveryCutFails(bytes, NotifyMessageFactory{});
    Buffer::Reader reader{std::span(bytes)};
    auto decoded = NotifyMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    CHECK(*CastUnique<NotifyGraphRun>(std::move(decoded)) == batch);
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
