#include <core/CopyRecords.h>
#include <core/Follows.h>
#include <catch2/catch.hpp>

#include <map>
#include <set>

// A row with a made-up state (a string a game's actor holds): the mechanism's eight worries, without Skyrim.
namespace
{
constexpr RecordKind kKind = RecordKind::kPerks;

struct Game
{
    explicit Game(Who aWho = Who::Actors, Row::Listen_t aListen = nullptr)
    {
        Row row;
        row.Kind = kKind;
        row.Of = aWho;
        row.Listen = aListen;
        row.Read = [this](uint32_t aFormId) -> std::optional<std::string> {
            const auto it = Owned.find(aFormId);
            return it != Owned.end() ? std::optional(it->second) : std::nullopt;
        };
        row.Apply = [this](uint32_t aFormId, const std::string& acBytes) {
            if (!Loaded.contains(aFormId))
                return Applied::Later;
            Shown[aFormId] = acBytes;
            ++Applies;
            return Applied::Done;
        };
        Records.Follow(row);
        Records.FindWith([this](uint32_t aId) {
            const auto it = FormOf.find(aId);
            return it != FormOf.end() ? it->second : 0u;
        });
        Records.SendWith([this](uint32_t aId, const RecordPart& acPart) { Sent.emplace_back(aId, acPart); });
    }
    // Its copy of aId is made as aFormId, loaded or not.
    void Copies(uint32_t aId, uint32_t aFormId, bool aLoaded = true)
    {
        FormOf[aId] = aFormId;
        if (aLoaded)
            Loaded.insert(aFormId);
        Records.OnSessionId(aId);
    }
    // The host: every part this game sent, to the others.
    void Relay(std::initializer_list<Game*> aOthers)
    {
        for (const auto& [cId, cPart] : std::exchange(Sent, {}))
            for (Game* pOther : aOthers)
                pOther->Records.Take(cId, cPart);
    }

    CopyRecords Records;
    std::map<uint32_t, uint32_t> FormOf;       // session id -> its actor here
    std::map<uint32_t, std::string> Owned;     // this game's actors' values, by form id
    std::map<uint32_t, std::string> Shown;     // what each copy shows, by form id
    std::set<uint32_t> Loaded;                 // copies whose actor the engine has
    std::vector<std::pair<uint32_t, RecordPart>> Sent;
    int Applies{};
};

constexpr uint32_t kId = 7;
constexpr uint32_t kOwnerForm = 0x14, kCopyForm = 0xFF000801;
} // namespace

TEST_CASE("A row sends only a change", "[records][rows]")
{
    Game owner;
    owner.Owned[kOwnerForm] = "a";
    CHECK(owner.Records.ReadEveryFrame(kId, kOwnerForm, false) == std::vector{kKind});
    CHECK(owner.Records.ReadEveryFrame(kId, kOwnerForm, false).empty());
    CHECK(owner.Records.ReadEveryFrame(kId, kOwnerForm, false).empty());
    owner.Owned[kOwnerForm] = "b";
    CHECK(owner.Records.ReadEveryFrame(kId, kOwnerForm, false) == std::vector{kKind});
    REQUIRE(owner.Sent.size() == 2);
    CHECK(owner.Sent[1].second.Version == 2);
    CHECK(owner.Sent[1].second.Bytes == "b");
}

TEST_CASE("A row's value that arrives before its copy is applied when the copy is made", "[records][rows]")
{
    Game owner, copy;
    owner.Owned[kOwnerForm] = "a";
    (void)owner.Records.ReadEveryFrame(kId, kOwnerForm, false);
    owner.Relay({&copy});
    CHECK(copy.Applies == 0);
    copy.Copies(kId, kCopyForm);
    CHECK(copy.Shown[kCopyForm] == "a");
}

TEST_CASE("A copy that says Later takes the value when it can, once", "[records][rows]")
{
    Game owner, copy;
    copy.Copies(kId, kCopyForm, false); // made, its 3D not there yet
    owner.Owned[kOwnerForm] = "a";
    (void)owner.Records.ReadEveryFrame(kId, kOwnerForm, false);
    owner.Relay({&copy});
    copy.Records.Retry();
    CHECK(copy.Applies == 0);
    copy.Loaded.insert(kCopyForm);
    copy.Records.Retry();
    copy.Records.Retry();
    CHECK(copy.Applies == 1);
    CHECK(copy.Shown[kCopyForm] == "a");
}

TEST_CASE("A removed copy and a disconnect leave nothing to retry", "[records][rows]")
{
    Game owner, copy;
    copy.Copies(kId, kCopyForm, false);
    owner.Owned[kOwnerForm] = "a";
    (void)owner.Records.ReadEveryFrame(kId, kOwnerForm, false);
    owner.Relay({&copy});
    copy.Loaded.insert(kCopyForm);

    SECTION("removal")
    {
        copy.Records.Forget(kId);
    }
    SECTION("disconnect")
    {
        copy.Records.Clear();
        // The owner's game too: connected again, it declares what it holds afresh.
        owner.Records.Clear();
        CHECK(owner.Records.ReadEveryFrame(kId, kOwnerForm, false) == std::vector{kKind});
    }
    copy.Records.Retry();
    CHECK(copy.Applies == 0);
    CHECK(copy.Records.Find(kId, kKind) == nullptr);
}

TEST_CASE("A late joiner's copy takes the current value from the spawn's record", "[records][rows]")
{
    Game owner, early, late;
    early.Copies(kId, kCopyForm);
    for (const char* cpValue : {"a", "b"})
    {
        owner.Owned[kOwnerForm] = cpValue;
        (void)owner.Records.ReadEveryFrame(kId, kOwnerForm, false);
    }
    owner.Relay({&early});
    // The host's spawn of it carries the parts it kept (HostRecords); here the owner's.
    for (const RecordPart& cPart : owner.Records.PartsOf(kId).Parts)
        late.Records.Take(kId, cPart);
    late.Copies(kId, 0xFF000900);
    CHECK(late.Shown[0xFF000900] == "b");
    CHECK(late.Applies == 1);
    CHECK(early.Shown[kCopyForm] == "b");
}

TEST_CASE("Two copies of one owner both follow it", "[records][rows]")
{
    Game owner, first, second;
    first.Copies(kId, kCopyForm);
    second.Copies(kId, 0xFF000900);
    owner.Owned[kOwnerForm] = "a";
    (void)owner.Records.ReadEveryFrame(kId, kOwnerForm, false);
    owner.Relay({&first, &second});
    CHECK(first.Shown[kCopyForm] == "a");
    CHECK(second.Shown[0xFF000900] == "a");
}

TEST_CASE("A new owner (a lease) goes on from the version its copy held", "[records][rows]")
{
    Game host, guest;
    constexpr uint32_t cHostForm = 0x1A2B3, cGuestForm = 0xFF000801;
    host.Owned[cHostForm] = "a";
    guest.Copies(kId, cGuestForm);
    (void)host.Records.ReadEveryFrame(kId, cHostForm, false);
    host.Relay({&guest});
    REQUIRE(guest.Shown[cGuestForm] == "a");

    // The guest's game simulates it now; the host's shows it.
    host.Owned.erase(cHostForm);
    host.Copies(kId, cHostForm);
    guest.Owned[cGuestForm] = "a";
    CHECK(guest.Records.ReadEveryFrame(kId, cGuestForm, false).empty()); // nothing changed by the handover
    guest.Owned[cGuestForm] = "b";
    CHECK(guest.Records.ReadEveryFrame(kId, cGuestForm, false) == std::vector{kKind});
    REQUIRE(guest.Sent.size() == 1);
    CHECK(guest.Sent[0].second.Version == 2); // newer than the host's: taken
    guest.Relay({&host});
    CHECK(host.Shown[cHostForm] == "b");
}

TEST_CASE("A players' row reads only a player; an event's row is not read every frame", "[records][rows]")
{
    Game players(Who::Players);
    players.Owned[0x1A2B3] = "npc";
    players.Owned[kOwnerForm] = "player";
    CHECK(players.Records.ReadEveryFrame(3, 0x1A2B3, false).empty());
    CHECK(players.Records.ReadAll(3, 0x1A2B3, false).Parts.empty());
    CHECK(players.Records.ReadAll(kId, kOwnerForm, true).Parts.size() == 1);

    Game onEvent(Who::Actors, [](entt::dispatcher&, Row::Changed_t&) { return entt::scoped_connection{}; });
    onEvent.Owned[kOwnerForm] = "a";
    CHECK(onEvent.Records.ReadEveryFrame(kId, kOwnerForm, false).empty());
    CHECK(onEvent.Records.Read(kId, kOwnerForm, false, kKind));
    CHECK_FALSE(onEvent.Records.Read(kId, kOwnerForm, false, kKind));
}

// The spelling: an engine's sides, its read and apply checked against each other by the compiler.
namespace
{
struct TestOwned
{
    uint32_t FormId;
};
struct TestCopy
{
    uint32_t FormId;
};
struct Pair
{
    uint32_t A{};
    uint32_t B{};
    bool operator==(const Pair&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(A, B); }
};
// The made-up engine: form id -> is a copy (absent: no actor), and each actor's value.
struct TestEngine
{
    std::map<uint32_t, bool> Copies;
    std::map<uint32_t, Pair> Values;
};
TestEngine& Engine()
{
    static TestEngine s_engine;
    return s_engine;
}

Pair ReadValues(TestOwned aOwner)
{
    return Engine().Values[aOwner.FormId];
}
Applied ApplyValues(TestCopy aCopy, const Pair& acValues)
{
    Engine().Values[aCopy.FormId] = acValues;
    return Applied::Done;
}
} // namespace

template <> std::optional<std::variant<TestOwned, TestCopy>> SideAt<TestOwned, TestCopy>::At(uint32_t aFormId) noexcept
{
    const auto& cCopies = Engine().Copies;
    const auto it = cCopies.find(aFormId);
    if (it == cCopies.end())
        return std::nullopt;
    if (it->second)
        return TestCopy{aFormId};
    return TestOwned{aFormId};
}

TEST_CASE("Follows makes a row from a read and an apply of one value type", "[records][rows]")
{
    const std::size_t cBefore = CopyRows().size();
    (void)Follows<kKind>(Actors, EveryFrame, &ReadValues, &ApplyValues);
    REQUIRE(CopyRows().size() == cBefore + 1);
    const Row row = CopyRows().back();
    CopyRows().pop_back();
    CHECK(row.Kind == kKind);
    CHECK(row.Listen == nullptr);

    auto& [copies, values] = Engine();
    copies = {{1, false}, {2, true}};
    values = {{1, {3, 4}}};
    const auto cBytes = row.Read(1);
    REQUIRE(cBytes);
    CHECK_FALSE(row.Read(2)); // a copy is never read
    CHECK_FALSE(row.Read(9)); // no actor
    CHECK(row.Apply(2, *cBytes) == Applied::Done);
    CHECK(values[2] == Pair{3, 4});
    CHECK(row.Apply(9, *cBytes) == Applied::Later); // not loaded yet
    values[1] = {};
    CHECK(row.Apply(1, *cBytes) == Applied::Done); // this game's own: nothing written
    CHECK(values[1] == Pair{});
}
