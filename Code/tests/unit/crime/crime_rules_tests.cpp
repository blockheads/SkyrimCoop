// CrimeBridge::Judge's checks (docs/re/systems/crime.md, "A created item's theft names its owner").
#include <catch2/catch.hpp>

#include <crime/CrimeRules.h>
#include <Wire/RequestMessageFactory.h>

using namespace CrimeRules;

TEST_CASE("A theft of a placed item is checked against the item, in the guest's cell", "[CrimeRules]")
{
    for (const auto cAction : {CrimeAction::Theft, CrimeAction::ContainerTheft, CrimeAction::Lockpick})
    {
        const auto cChecks = ChecksFor(cAction, false);
        CHECK(cChecks.SameCell);
        CHECK(cChecks.Ownership);
    }
}

TEST_CASE("A created item's theft names its owner actor: in any loaded cell, no ownership check", "[CrimeRules]")
{
    const auto cChecks = ChecksFor(CrimeAction::Theft, true);
    CHECK_FALSE(cChecks.SameCell);
    CHECK_FALSE(cChecks.Ownership);
}

TEST_CASE("A pickpocket is left to its own alarm, in the guest's cell", "[CrimeRules]")
{
    const auto cChecks = ChecksFor(CrimeAction::Pickpocket, true);
    CHECK(cChecks.SameCell);
    CHECK_FALSE(cChecks.Ownership);
}

TEST_CASE("The alarm gets the owner the guest's alarm was given, else the target's", "[CrimeRules]")
{
    CHECK(AlarmOwner(0x13479u, 0u) == 0x13479u);
    CHECK(AlarmOwner(0x13479u, 0x5u) == 0x13479u);
    CHECK(AlarmOwner(0u, 0x5u) == 0x5u);
}

TEST_CASE("An NPC is hostile for a party crime for any grudge Skyrim keeps", "[CrimeRules]")
{
    CHECK_FALSE(PartyIsCriminalTo({}));
    CHECK(PartyIsCriminalTo({.FactionEnemy = true}));
    CHECK(PartyIsCriminalTo({.Victim = true}));
    // A theft's witness: angry (39631) with no faction flag and no crime against it (crime.md).
    CHECK(PartyIsCriminalTo({.AngryWithPlayer = true}));
    // A guard answering the alarm (39695): on the crime's witness list, nothing else.
    CHECK(PartyIsCriminalTo({.Witness = true}));
}

TEST_CASE("A guest's steal warning names the guest's copy where the engine names its player", "[CrimeRules]")
{
    constexpr int cPlayer = 1, cCopy = 2, cOwner = 3;
    CHECK(Warned(cPlayer, cPlayer, cCopy) == cCopy);
    CHECK(Warned(cOwner, cPlayer, cCopy) == cOwner); // only the player's place
    CHECK(Warned(cPlayer, cPlayer, 0) == cPlayer);   // the host's own theft
}

TEST_CASE("A guest's pending crime is looked at from the guest's copy, the host's own as the engine does", "[CrimeRules]")
{
    constexpr uintptr_t cWitness = 10, cOther = 11, cCrime = 100, cLater = 101;
    constexpr uint32_t cCopy = 0xFF000800;
    PendingCriminals pending;
    pending.Set(cWitness, cCrime, cCopy); // StealAlarm in Judge's scope (39557)
    CHECK(pending.Of(cWitness, cCrime) == cCopy);
    CHECK(pending.Of(cOther, cCrime) == 0);

    SECTION("a later crime of the host's replaces it")
    {
        pending.Set(cWitness, cLater, 0);
        CHECK(pending.Of(cWitness, cLater) == 0);
        CHECK(pending.Of(cWitness, cCrime) == 0);
        CHECK(pending.Size() == 0);
    }
    SECTION("a crime the engine put there without the hook is not the guest's")
    {
        CHECK(pending.Of(cWitness, cLater) == 0);
        CHECK(pending.Of(cWitness, 0) == 0);
    }
    SECTION("judged, the entry goes; still pending, it stays")
    {
        pending.Judged(cWitness, cCrime);
        CHECK(pending.Of(cWitness, cCrime) == cCopy);
        pending.Judged(cWitness, 0);
        CHECK(pending.Size() == 0);
    }
}

TEST_CASE("A caught pickpocket names only its victim", "[CrimeRules]")
{
    // AttemptPickpocket (40654) raises PickpocketAlarm (37423) with no item and count 0.
    CrimeRequest request;
    request.Sequence = 7;
    request.Action = CrimeAction::Pickpocket;
    request.TargetActor = 42;
    CHECK(ValidRequest(request));
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    request.Serialize(writer);
    Wire::Buffer::Reader reader(&buffer);
    const auto decoded = RequestMessageFactory{}.Extract(reader);
    REQUIRE(decoded);
    const auto& received = dynamic_cast<const CrimeRequest&>(*decoded);
    CHECK(ValidRequest(received));
    CHECK(received.Action == CrimeAction::Pickpocket);
    CHECK(received.TargetActor == 42);
    CHECK(!received.Item);
    CHECK(received.Count == 0);
    CrimeRequest nobody = request;
    nobody.TargetActor = 0;
    CHECK(!ValidRequest(nobody));
    CrimeRequest theft = request;
    theft.Action = CrimeAction::Theft;
    CHECK(!ValidRequest(theft)); // a theft still names what it took
}

TEST_CASE("Crime requests initialize omitted IDs and reject invalid ownership stacks", "[CrimeRules]")
{
    CrimeRequest request;
    CHECK_FALSE(request.Target);
    CHECK_FALSE(request.Item);
    request.Sequence = 1;
    request.Action = CrimeAction::ContainerTheft;
    request.Target = GameId(0, 0x1234);
    CrimeItem line;
    line.Item.BaseId = GameId(0, 0x64B3D);
    line.Item.Count = 7;
    line.Owners = {{GameId(0, 0x13479), 7}};
    request.Items.push_back(line);
    SECTION("A real stack quantity survives the wire")
    {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        request.SerializeRaw(writer);
        Wire::Buffer::Reader reader(&buffer);
        CrimeRequest decoded;
        decoded.DeserializeRaw(reader);
        REQUIRE(ValidRequest(decoded));
        REQUIRE(decoded.Items.size() == 1);
        REQUIRE(decoded.Items[0].Owners.size() == 1);
        CHECK(decoded.Items[0].Owners[0].Count == 7);
    }
    SECTION("Quantities cannot wrap into the native signed 16-bit count")
    {
        for (const auto count : {0u, 0x8000u, 0x10001u, 0xFFFFFFFFu})
        {
            request.Items[0].Owners[0].Count = count;
            Wire::Buffer buffer;
            Wire::Buffer::Writer writer(&buffer);
            request.SerializeRaw(writer);
            Wire::Buffer::Reader reader(&buffer);
            CrimeRequest decoded;
            decoded.DeserializeRaw(reader);
            CHECK_FALSE(ValidRequest(decoded));
        }
    }
    SECTION("The entry budget covers nested stacks as well as item lines")
    {
        request.Items[0].Owners.assign(CrimeRequest::kMaxEntries, {GameId{}, 1});
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        request.SerializeRaw(writer);
        Wire::Buffer::Reader reader(&buffer);
        CrimeRequest decoded;
        decoded.DeserializeRaw(reader);
        // Past the budget the read itself fails (the factory drops the message), before the rule is asked.
        CHECK(reader.Failed());
    }
}
