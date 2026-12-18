#include <Messages/ArrivalMessages.h>
#include <fake/FakeCharacterMenu.h>
#include <fake/PlayerBase.h>
#include <fake/SaveGames.h>
#include <game/NetworkGame.h>
#include <join/CharacterMenu.h>
#include <join/Installation.h>
#include <join/rules/Compatibility.h>
#include <join/rules/Picker.h>
#include <party/rules/Ownership.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
Character Record(CharacterId aId, uint64_t aAccount, std::string aName, uint16_t aLevel)
{
    Character record{aId, first, {}, StoryId{77}, 0, true, aAccount};
    auto& sheet = record.sheet.emplace();
    sheet.name = std::move(aName);
    sheet.base = "base";
    sheet.level = aLevel;
    for (uint8_t id = 6; id <= 26; ++id)
        sheet.values[id] = 10;
    sheet.values[32] = 300;
    sheet.values[133] = 0;
    for (const uint8_t id : {24, 25, 26, 32})
        sheet.permanent[id] = sheet.values[id];
    return record;
}

struct GuestPicker : FakeCharacterMenu
{
    explicit GuestPicker(NetworkGame& aGuest) : guest(aGuest)
    {
    }
    const std::optional<Catalogue>& Offer() const override
    {
        return guest.Offer();
    }
    bool Choose(const Selection& aChoice) override
    {
        return guest.Choose(aChoice);
    }
    NetworkGame& guest;
};

struct SoloPicker final : GuestPicker
{
    SoloPicker(NetworkGame& aGuest, FakeSave& aFiles) : GuestPicker(aGuest), files(aFiles)
    {
    }
    bool BackUp() override
    {
        ++backups;
        status.hasBackup = files.BackUp();
        return status.hasBackup;
    }
    void ForgetBackup() override
    {
        files.observations.ForgetBackup();
        status.hasBackup = false;
    }
    FakeSave& files;
};

struct AdmissionGames
{
    FakeInventory here, there;
    FakeCopies home, away;
    FakeSave writer{here, home}, reader{there, away};
    LocalInstall install{"same", {1, 2}, {{{"Skyrim.esm", 0, false}}}};
    uint64_t account{707};
    NetworkGame host{
        {.inventory = here, .copies = &home, .saves = &writer}, install, 909, [this](uint16_t) { return account; }};
    NetworkGame guest{
        {.inventory = there, .copies = &away, .saves = &reader}, install, 707, [](uint16_t) { return 909u; }};
    Character local = Record(hostId, 909, "Halla", 9);
    Character carried = Record(guestId, 707, "Bryn", 13);
    uint64_t now{};
    int posted{};

    void Step(NetworkGame* apOther = nullptr)
    {
        host.BetweenFrames();
        guest.BetweenFrames();
        if (apOther)
            apOther->BetweenFrames();
        home.Render();
        away.Render();
        if (writer.saves > posted)
        {
            host.Playing()->Files({writer.key, writer.saved});
            ++posted;
        }
        host.Update(++now);
        guest.Update(now);
        if (apOther)
            apOther->Update(now);
    }
    void Until(auto aDone, NetworkGame* apOther = nullptr)
    {
        for (int frame = 0; frame < 1000 && !aDone(); ++frame)
            Step(apOther);
        CAPTURE(host.Problem(), guest.Problem());
        REQUIRE(aDone());
    }
    void HostNotice(const NotifyMessage& aNotice)
    {
        Session sender(world, PlayerId{1}, PlayerId{1});
        REQUIRE(sender.Admit(PlayerId{1}));
        REQUIRE(sender.Admit(PlayerId{2}));
        HostOutput(sender).SendTo(PlayerId{2}, aNotice);
        for (auto& packet : sender.Outgoing())
            guest.Playing()->Bind(PlayerId{1}).Receive(std::move(packet.bytes));
        Step();
        REQUIRE(guest.Playing());
    }
    void Open()
    {
        local.bag = here.bag = {{goldStack, 22}};
        carried.bag = there.bag = {{goldStack, 13}, {StackKey{boots}, 1}};
        const auto port = host.Host(world, local);
        REQUIRE(port);
        REQUIRE(guest.Connect(port));
        Until([&] { return guest.Offer().has_value(); });
        REQUIRE(guest.Offer()->records.empty());
        CHECK(writer.saves == 0);
    }
    void Select()
    {
        GuestPicker picker(guest);
        picker.current.player = carried;
        CharacterMenu menu(picker);
        menu.Start(carried.account);
        menu.Observe();
        const auto panel = DescribeJoin(menu.Facts(RoomState::Connected));
        REQUIRE(panel.choices.size() == 2);
        REQUIRE(panel.choices.front().character);
        REQUIRE(panel.choices.front().character->source == CharacterSourceRow::Current);
        menu.Respond(DecideJoinAction(panel, panel.revision, 0));
        REQUIRE(menu.Facts(RoomState::Connected).choiceSent);
        CHECK(picker.selected == 1);
        CHECK(picker.backups == 1); // Even an imported character returns to the pre-visit solo world.
    }
    void Connect()
    {
        Open();
        Select();
    }
};
} // namespace

TEST_CASE_METHOD(AdmissionGames, "A real ENet selection installs the transferred world and authenticates its player",
                 "[transport][join][save-sync][req:features/session:R2]")
{
    reader.result = LoadResult::Pending;
    Connect();
    for (int frame = 0; frame < 1000 && !reader.loads; ++frame)
        Step();
    REQUIRE(reader.loads == 1);
    REQUIRE_FALSE(guest.InParty());
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
    const auto old = guest.Callbacks();
    old->replaced = true;
    const auto file = GENERATE("SkyrimCoopa13f.ess", "AnotherSave.ess");
    const auto update = reader.FinishLoad(file);
    REQUIRE(update.transfer);
    guest.Playing()->Loaded(*update.transfer);
    if (std::string_view(file) == "AnotherSave.ess")
    {
        for (int frame = 0; frame < 20 && !guest.Closed(); ++frame)
            Step();
        CHECK(guest.Closed());
        CHECK_FALSE(guest.InParty());
        CHECK(guest.Reason() == JoinReason::TransferFailed);
        CHECK(guest.Problem() == DescribeJoin({.reason = JoinReason::TransferFailed}).message);
        return;
    }
    for (int frame = 0; frame < 500 && !guest.InParty(); ++frame)
        Step();
    INFO(guest.Problem());
    REQUIRE(guest.InParty());
    CHECK(old != guest.Callbacks());
    REQUIRE(reader.sheet);
    CHECK(reader.sheet->name == "Bryn");
    CHECK(reader.sheet->level == 13);
    CHECK(there.bag[goldStack] == 13);
    CHECK(here.bag[goldStack] == 22);
    CHECK(reader.inherited[goldStack] == 22);
    guest.Close();
    for (int frame = 0; frame < 100 && host.HasGuests(); ++frame)
        Step();
    CHECK(host.Playing()->SavedCharacters(909).empty());
    REQUIRE(host.Playing()->SavedCharacters(707).size() == 1);
    CHECK(host.Playing()->SavedCharacters(707).front().id == guestId);
}

TEST_CASE_METHOD(AdmissionGames, "A guest with a customised face joins with its hair color and face",
                 "[transport][join][save-sync][req:features/session:R2]")
{
    // Every earlier join carried no head data. A hair color is a color form (CLFM 133), not eyes (13).
    carried.sheet->base = CustomBase();
    reader.forms = CustomBaseForms();
    reader.result = LoadResult::Pending;
    Connect();
    for (int frame = 0; frame < 1000 && !reader.loads; ++frame)
        Step();
    REQUIRE(reader.loads == 1);
    const auto update = reader.FinishLoad("SkyrimCoopa13f.ess");
    REQUIRE(update.transfer);
    guest.Playing()->Loaded(*update.transfer);
    for (int frame = 0; frame < 500 && !guest.InParty() && !guest.Closed(); ++frame)
        Step();
    INFO(guest.Problem());
    REQUIRE(guest.InParty());
    REQUIRE(reader.sheet);
    CHECK(reader.sheet->base == CustomBase());
}

TEST_CASE_METHOD(AdmissionGames, "A second invite cannot replace the live offer after a refused backup",
                 "[transport][join][pick][save-identity][req:features/session:R1][req:features/session:R2]")
{
    Open();
    SoloPicker picker(guest, reader);
    picker.current.player = carried;
    picker.profiles.push_back(Record(CharacterId{803}, account, "Sigrid", 11));
    const auto row = GENERATE(0u, 1u, 2u); // Local, current or new.
    reader.identity = reader.display = {42, false};
    reader.gameModded = true;
    reader.refuseSelection = true;
    CharacterMenu menu(picker);
    menu.Start(carried.account);
    menu.Observe();
    const auto panel = [&] { return DescribeJoin(menu.Facts(RoomState::Connected)); };
    const auto original = panel();
    REQUIRE(original.choices.size() == 3);
    menu.Respond(DecideJoinAction(original, original.revision, row));
    const auto refusal = panel();
    REQUIRE(refusal.state == JoinState::Refused);
    REQUIRE(guest.Offer());
    const auto again = DecideJoinCommand(menu.Facts(RoomState::Connected), JoinCommand::Join);
    CHECK(again.action == JoinAction::Notify);
    CHECK(again.notice.contains("character"));
    CHECK(again.notice.contains("cancel"));
    CHECK(panel().revision == refusal.revision);
    Step();
    menu.Observe();
    CHECK_FALSE(host.HasGuests());
    CHECK(picker.selected == 0);
    CHECK(reader.saves == 0);
    CHECK_FALSE(reader.observations.HasBackup());
    CHECK(reader.identity == SaveIdentity{42, false});

    menu.Respond(DecideJoinAction(refusal, refusal.revision, std::nullopt));
    const auto retry = panel();
    REQUIRE(retry.state == JoinState::ChoosingCharacter);
    REQUIRE(retry.choices.size() == 3);
    CHECK(retry.choices[row].character == original.choices[row].character);
    reader.refuseSelection = false;
    reader.onSave = [&] {
        CHECK(reader.identity == SaveIdentity{42, true});
        CHECK(reader.display == reader.identity);
    };
    menu.Respond(DecideJoinAction(retry, retry.revision, row));
    REQUIRE(reader.observations.HasBackup());
    CHECK(reader.saves == 1);
    CHECK(picker.backups == 2);
    CHECK(picker.selected == 1);
    if (row == 2)
    {
        REQUIRE(menu.Creating());
        CHECK(picker.starts == 1);
        return;
    }
    Until([&] { return guest.InParty(); });
    CHECK(reader.sheet == (row == 0 ? picker.profiles.front().sheet : carried.sheet));
}

TEST_CASE_METHOD(AdmissionGames, "A refused effect restoration reports the problem and never plays that world",
                 "[transport][join][save-sync][req:features/session:R6]")
{
    reader.refusePersonal = true;
    Connect();
    for (int frame = 0; frame < 1000 && !guest.Closed(); ++frame)
        Step();
    CHECK_FALSE(guest.InParty());
    CHECK(guest.Closed());
    CHECK(guest.Reason() == JoinReason::TransferFailed);
    CHECK(guest.Problem() == "Skyrim could not restore active effects.");
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
}

TEST_CASE_METHOD(AdmissionGames, "A refusal after a seat is assigned survives cleanup until the next join",
                 "[transport][join][save-sync][req:features/session:R6]")
{
    const auto hostRefuses = GENERATE(true, false);
    writer.refuse = hostRefuses;
    reader.result = LoadResult::Refused;
    Connect();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    CHECK(reader.loads == (hostRefuses ? 0 : 1));
    CHECK(host.Reason() == JoinReason::None);
    CHECK(host.Problem().empty());
    Step();
    const auto lines = host.Playing()->Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text.starts_with("A guest couldn't join."));
    Step();
    CHECK(host.Playing()->Tools().DrainChat().empty());
    guest.Close();
    CHECK(guest.Reason() == JoinReason::TransferFailed);
    CHECK_FALSE(guest.Problem().empty());
    REQUIRE(guest.OpenGuest());
    CHECK(guest.Reason() == JoinReason::None);
    CHECK(guest.Problem().empty());
}

TEST_CASE_METHOD(AdmissionGames, "An incompatible game hears the host's reason before choosing a character",
                 "[transport][join][req:features/session:R6]")
{
    const auto reason = GENERATE(JoinReason::WrongBuild, JoinReason::WrongGame, JoinReason::ModsDiffer);
    auto changed = install;
    if (reason == JoinReason::WrongBuild)
        changed.build = "different";
    else if (reason == JoinReason::WrongGame)
        ++changed.versions.Skse;
    else
        for (uint16_t i = 1; i <= 160; ++i)
            changed.plugins.ModList.push_back({"Extra" + std::to_string(i) + ".esp", i, false});
    NetworkGame other{{there}, changed, 707, [](uint16_t) { return 909u; }};
    const auto port = host.Host(world, local);
    REQUIRE(port);
    REQUIRE(other.Connect(port));
    for (int frame = 0; frame < 500 && !other.Closed(); ++frame)
    {
        Step();
        other.Update(now);
        CHECK_FALSE(other.Offer());
    }
    const auto mismatch = CompareGames(install.View(), changed.View());
    REQUIRE(mismatch);
    CHECK(other.Problem() == DescribeMismatch(*mismatch));
    const auto panel = DescribeJoin({.reason = other.Reason(), .message = other.Problem()});
    CHECK(panel.reason == reason);
    CHECK(panel.message == mismatch->message);
    CHECK(panel.details == mismatch->details);
    if (reason == JoinReason::ModsDiffer)
    {
        CHECK(other.Problem().starts_with("Match the host's plugins and load order (160 differences)."));
        CHECK(other.Problem().ends_with("Only the guest loads Extra160.esp."));
        CHECK(other.Problem().size() > 4096);
    }
    CHECK(other.Reason() == reason);
    CHECK(host.Reason() == JoinReason::None);
    CHECK(host.Problem().empty());
    const auto lines = host.Playing()->Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text == "A guest couldn't join. " + mismatch->message);
    Step();
    CHECK(host.Playing()->Tools().DrainChat().empty());
    CHECK(writer.saves == 0);
    CHECK_FALSE(host.HasGuests());
}

TEST_CASE_METHOD(AdmissionGames, "Time spent choosing never consumes the installation deadline",
                 "[transport][join][req:features/session:R2][req:features/session:R6]")
{
    Open();
    now += 900000;
    Step();
    REQUIRE(guest.Offer());
    CHECK_FALSE(host.HasGuests());
    reader.result = LoadResult::Pending;
    Select();
    Until([&] { return reader.loads == 1; });
    REQUIRE_FALSE(guest.InParty());

    // An unresponsive native load prevents the guest game from dispatching even a host timeout.
    guest.Update(now + 180001);
    CHECK_FALSE(guest.Playing());
    CHECK(guest.Problem().contains("in time"));
    CHECK(guest.Reason() == JoinReason::TimedOut);
    guest.BetweenFrames();
    CHECK(guest.Closed());
    CHECK_FALSE(reader.sheet);
}

TEST_CASE_METHOD(AdmissionGames, "A silent guest loses its seat even if its last report was preparation",
                 "[transport][join][load][req:features/session:R6]")
{
    reader.result = LoadResult::Pending;
    Connect();
    Until([&] { return reader.loads == 1; });
    if (GENERATE(false, true))
        guest.Playing()->Loaded({reader.key, LoadResult::Reverting});
    for (int i = 0; i < 5; ++i)
        Step();
    REQUIRE(host.HasGuests());
    REQUIRE_FALSE(host.Playing()->Preview(carried));
    CHECK(host.Playing()->Tools().DrainChat().empty());

    // Stop pumping the guest. Reclaim its character and connection without a goodbye.
    now += 180001;
    host.Update(now);
    REQUIRE_FALSE(host.HasGuests());
    REQUIRE(host.Hosting());
    CHECK(host.Playing()->CanReceivePlayer());
    CHECK(host.Playing()->Preview(carried));
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
    Until([&] { return guest.Closed(); });
    CHECK_FALSE(reader.sheet);
    Step();
    const auto lines = host.Playing()->Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().system);
    CHECK(lines.front().text == "A guest couldn't join. The request timed out.");
    Step();
    CHECK(host.Playing()->Tools().DrainChat().empty());
}

TEST_CASE_METHOD(AdmissionGames, "A failed native load ends the wait even after preparation",
                 "[transport][join][load][req:features/session:R6]")
{
    reader.result = LoadResult::Pending;
    Connect();
    Until([&] { return reader.loads == 1; });
    guest.Playing()->Loaded({reader.key, LoadResult::Reverting});
    Step();
    Step();
    REQUIRE(host.HasGuests());
    REQUIRE_FALSE(guest.InParty());
    guest.Playing()->Loaded({reader.key, LoadResult::Failed});
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    CHECK(guest.Reason() == JoinReason::TransferFailed);
    CHECK(host.Playing()->Preview(carried));
    CHECK_FALSE(reader.sheet);
}

TEST_CASE_METHOD(AdmissionGames, "An account change between offer and choice cannot bind a player",
                 "[transport][join][req:features/session:R2]")
{
    Open();
    ++account;
    Select();
    Until([&] { return guest.Closed(); });
    CHECK_FALSE(host.HasGuests());
    CHECK(writer.saves == 0);
    CHECK(reader.loads == 0);
}

TEST_CASE_METHOD(AdmissionGames, "The guest refuses a well-formed save assigned to a different Steam account",
                 "[transport][join][save-sync][req:features/session:R2]")
{
    // This route is stable for the whole exchange, but the local choice belongs to 707.
    account = 708;
    Connect();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    CHECK(guest.Reason() == JoinReason::TransferFailed);
    CHECK(writer.saves == 1);
    CHECK(reader.loads == 0);
    CHECK_FALSE(reader.sheet);
    CHECK(there.bag == carried.bag);
}

TEST_CASE_METHOD(AdmissionGames, "An ordinary first entry cannot be redirected by a reload notice",
                 "[transport][join][load][req:features/session:R2]")
{
    writer.available = false;
    Connect();
    Until([&] { return guest.Playing() && writer.busyChecks > 0; });
    const auto seat = guest.Playing()->Actors().Status()->local;
    HostNotice(MessageFrom<NotifyReload>({rewindWorld, seat}));
    REQUIRE(guest.Playing()->World() == world);
    CHECK(reader.loads == 0);
    writer.available = true;
    Until([&] { return guest.InParty(); });
    CHECK(reader.loads == 1);
    CHECK(reader.sheet == carried.sheet);
}

TEST_CASE_METHOD(AdmissionGames, "A wipe waiter keeps the chosen identity when an older save changes its sheet",
                 "[transport][join][load][req:features/session:R2][req:features/respawn:R4]")
{
    const bool wrongAccount = GENERATE(false, true);
    if (wrongAccount)
        ++account;
    Open();
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    host.Playing()->SetPlayer(PlayerId{1}, {owner->body, false});
    Select();
    Until([&] { return guest.Playing() && guest.Playing()->Life().Waiting(); });
    REQUIRE(reader.loads == 0);
    const auto view = guest.Playing()->Actors().Status();
    REQUIRE(view);
    const auto seat = view->local;

    // Chat is open. Neither a transfer of the wiped game nor a different life can start entry.
    HostNotice(MessageFrom<NotifyEntry>({{world, ActionId{8}}, EntryPhase::Transfer, std::string(32, 'a')}));
    CHECK(guest.Playing()->Entry().phase == EntryPhase::Waiting);
    HostNotice(MessageFrom<NotifyReload>({rewindWorld, {seat.actor, LifeId{2}}}));
    REQUIRE(guest.Playing()->World() == world);

    auto earlier = Record(guestId, account, "Bryn", 7);
    earlier.body = {SubjectId{88}, LifeId{34}};
    WorldSave records;
    records.key = {rewindWorld, ActionId{8}};
    records.story = StoryId{56};
    records.player = owner->id;
    records.characters = {*owner, earlier};
    REQUIRE(host.ResumeHost(nextWorld, *owner, &records));
    if (wrongAccount)
    {
        Until([&] { return guest.Closed() && !host.HasGuests(); });
        CHECK(guest.Reason() == JoinReason::TransferFailed);
        CHECK(reader.loads == 0);
        return;
    }
    Until([&] { return guest.InParty(); });
    REQUIRE(reader.loads == 1);
    CHECK(reader.sheet == earlier.sheet);
    const auto loaded = ReadRecords(reader.loaded);
    REQUIRE(loaded);
    CHECK(loaded->player == guestId);
    REQUIRE(loaded->characters.size() == 1);
    CHECK(loaded->characters.front().body == seat);
    CHECK(loaded->characters.front().account == carried.account);
}

TEST_CASE_METHOD(AdmissionGames, "A short ESS with a matching digest never starts the guest's native load",
                 "[transport][join][save-sync][req:features/session:R6]")
{
    writer.onSave = [&] { writer.saved.game.resize(20); };
    Connect();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    CHECK(guest.Reason() == JoinReason::TransferFailed);
    CHECK(writer.saves == 1);
    CHECK(reader.loads == 0);
    CHECK_FALSE(reader.observations.Displaced());
}

TEST_CASE_METHOD(AdmissionGames, "A reservation refreshes a stale pick while the first save is still blocked",
                 "[transport][join][pick][req:features/session:R2]")
{
    const auto extra = Record(CharacterId{803}, account, "Ria", 25);
    WorldSave records;
    records.key = {rewindWorld, ActionId{1}};
    records.story = carried.lastWorld;
    records.characters = {local, carried, extra};
    FakeInventory bag;
    FakeCopies copies;
    FakeSave files{bag, copies};
    NetworkGame other{{.inventory = bag, .saves = &files}, install, 707, [](uint16_t) { return 909u; }};
    const auto port = host.Host(world, local, &records);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    REQUIRE(other.Connect(port));
    Until([&] { return guest.Offer() && other.Offer(); }, &other);
    REQUIRE(guest.Offer()->records.size() == 2);
    REQUIRE(guest.Offer() == other.Offer());
    const Selection pick{world, guest.Offer()->records.front()};
    writer.available = false;
    REQUIRE(guest.Choose(pick));
    Until([&] { return guest.Playing() != nullptr; }, &other);
    REQUIRE(other.Choose(pick));
    Until([&] { return other.Offer().has_value(); }, &other);
    REQUIRE(other.Offer()->records.size() == 1);
    REQUIRE(other.Offer()->records.front() == DescribeCharacter(extra));
    CHECK(writer.saves == 0);
    REQUIRE(other.Choose({world, other.Offer()->records.front()}));
    writer.available = true;
    Until([&] { return guest.InParty() && other.InParty(); }, &other);
    REQUIRE(reader.sheet == carried.sheet);
    REQUIRE(files.sheet == extra.sheet);
    CHECK(writer.saves == 2);
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 3);
}

TEST_CASE_METHOD(AdmissionGames, "An ordinary host load takes one new snapshot and retains the connected guest",
                 "[transport][join][load][req:features/session:R3]")
{
    Connect();
    for (int frame = 0; frame < 1000 && !guest.InParty(); ++frame)
        Step();
    REQUIRE(guest.InParty());
    constexpr PlayerId owner{1}, friendId{2};
    auto& game = *host.Playing();
    auto saved = game.SavePoint();
    REQUIRE(saved);
    REQUIRE(saved->player == hostId);
    auto current = game.PlayingCharacter(friendId);
    REQUIRE(current);
    auto changed = *current->sheet;
    changed.level += 2;
    guest.Playing()->ReportCharacter(guestId, current->body, changed);
    for (int frame = 0; frame < 20; ++frame)
        Step();
    REQUIRE(game.PlayingCharacter(friendId)->sheet == changed);

    const auto hostPlayer = game.PlayingCharacter(owner);
    REQUIRE(hostPlayer);
    const auto existing = GENERATE(true, false);
    const int saves = writer.saves;
    const int loads = reader.loads;
    const auto newWorld = WorldId{9774};
    REQUIRE(host.Hosting());
    CHECK_FALSE(guest.Hosting());
    CHECK_FALSE(guest.HoldHost());
    const auto previous = host.Callbacks();
    REQUIRE(host.HoldHost());
    previous->replaced = true;
    previous->pickups.Post(cup);
    auto late = changed;
    ++late.level;
    guest.Playing()->ReportCharacter(guestId, current->body, late);
    for (int frame = 0; frame < 10; ++frame)
        Step();
    REQUIRE(host.Hosting());
    REQUIRE(host.HasGuests());
    REQUIRE(host.Playing() == &game);
    CHECK(game.PlayingCharacter(friendId)->sheet == changed);
    CHECK(writer.saves == saves);
    now += 180001;
    REQUIRE(host.ResumeHost(newWorld, *hostPlayer, existing ? &*saved : nullptr));
    REQUIRE(host.Callbacks());
    CHECK(host.Callbacks() != previous);
    CHECK_FALSE(host.Callbacks()->replaced.load());
    CHECK(previous->pickups.Drain() == std::vector{cup});
    for (int frame = 0; frame < 1000 && (reader.loads == loads || !guest.InParty()); ++frame)
        Step();
    INFO(guest.Problem());
    CAPTURE(writer.saves, reader.loads, host.HasGuests());
    REQUIRE(guest.Playing());
    CAPTURE(static_cast<int>(guest.Playing()->Entry().phase), static_cast<int>(guest.Playing()->Loading()));
    REQUIRE(guest.InParty());
    CHECK(guest.Playing()->World() == newWorld);
    REQUIRE(reader.sheet);
    CHECK(reader.sheet->level == (existing ? carried.sheet->level : changed.level));
    CHECK(game.Story() == (existing ? saved->story : static_cast<StoryId>(newWorld)));
    CHECK(writer.loads == 0);
    CHECK(writer.saves == saves + 1);
    CHECK(reader.loads == loads + 1);
    auto image = ReadRecords(reader.loaded);
    REQUIRE(image);
    CHECK(image->player == guestId);
    REQUIRE(image->characters.size() == 1);
    CHECK(image->characters.front().id == guestId);
    CHECK(host.HasGuests());
}

TEST_CASE_METHOD(AdmissionGames, "A returning guest follows a second host load without choosing again",
                 "[transport][join][load][req:features/session:R3]")
{
    Connect();
    Until([&] { return guest.InParty(); });
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    const auto current = host.Playing()->PlayingCharacter(PlayerId{2});
    REQUIRE(owner);
    REQUIRE(current);
    auto earlier = *current;
    earlier.sheet->level = 7;
    earlier.bag[goldStack] = 40;
    earlier.body = {SubjectId{88}, LifeId{34}};
    WorldSave records;
    records.key = {world, ActionId{8}};
    records.story = StoryId{56};
    records.player = owner->id;
    records.characters = {*owner, earlier};
    REQUIRE(host.ResumeHost(rewindWorld, *owner, &records));

    SECTION("Both transitions are queued before the next transport update")
    {
        REQUIRE(guest.Playing()->World() == world);
    }
    SECTION("The guest has acknowledged the first world but capture is still busy")
    {
        writer.available = false;
        Until([&] { return guest.Playing() && guest.Playing()->World() == rewindWorld; });
        for (int i = 0; i < 5; ++i)
            Step();
        REQUIRE(writer.busyChecks > 0);
        now += 120000;
        Step();
    }
    SECTION("Skyrim has already accepted the first load")
    {
        reader.result = LoadResult::Pending;
        Until([&] { return reader.loads == 2; });
        REQUIRE_FALSE(guest.InParty());
    }

    // With no row in the next save, carry the host's last accepted character on the current seat.
    const int submitted = reader.loads;
    REQUIRE(host.ResumeHost(nextWorld, *owner, nullptr));
    if (!writer.available)
    {
        Until([&] { return guest.Playing() && guest.Playing()->World() == nextWorld; });
        now += 61000; // Past the first transfer's deadline, well within the second.
        Step();
        REQUIRE_FALSE(guest.Closed());
        writer.available = true;
    }
    if (reader.result == LoadResult::Pending)
    {
        Step();
        REQUIRE(reader.loads == submitted);
        REQUIRE(guest.Playing());
        const auto done = reader.FinishLoad();
        REQUIRE(done.transfer);
        guest.Playing()->Loaded(*done.transfer);
        reader.result = LoadResult::Loaded;
    }
    Until([&] { return guest.InParty() && guest.Playing()->World() == nextWorld; });
    CHECK(reader.loads == submitted + 1);
    CHECK(reader.sheet == earlier.sheet);
    CHECK(there.bag.at(goldStack) == 40);
    const auto restored = host.Playing()->PlayingCharacter(PlayerId{2});
    REQUIRE(restored);
    CHECK(restored->id == current->id);
    CHECK(restored->account == current->account);
    CHECK(restored->body == current->body);
    CHECK(restored->bag.at(goldStack) == 40);
}

TEST_CASE_METHOD(AdmissionGames, "A wipe waiter's first entry grants only the final world's rewards",
                 "[transport][join][load][req:features/session:R2][req:features/respawn:R4]")
{
    Open();
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    host.Playing()->SetPlayer(PlayerId{1}, {owner->body, false});
    Select();
    Until([&] { return guest.Playing() && guest.Playing()->Life().Waiting(); });

    WorldSave records;
    records.key = {world, ActionId{8}};
    records.story = StoryId{56};
    records.player = owner->id;
    records.characters = {*owner};
    records.rewards = {{token, 3}};
    writer.available = false;
    REQUIRE(host.ResumeHost(rewindWorld, *owner, &records));
    Until([&] { return guest.Playing() && guest.Playing()->World() == rewindWorld; });
    REQUIRE(reader.loads == 0);
    records.rewards = {{token, 7}};
    REQUIRE(host.ResumeHost(nextWorld, *owner, &records));
    writer.available = true;
    Until([&] { return guest.InParty(); });
    CHECK(guest.Playing()->World() == nextWorld);
    CHECK(reader.loads == 1);
    CHECK(there.bag.at(StackKey{token}) == 7);
    CHECK(there.bag.at(goldStack) == 13);
}

TEST_CASE_METHOD(AdmissionGames, "A host load holds new admissions and refreshes the open picker for the new save",
                 "[transport][join][load][pick][req:features/session:R3]")
{
    Open();
    const auto original = *guest.Offer();
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    // A different arrival has requested a capture, but Skyrim has not taken it yet.
    REQUIRE(host.Playing()->Enter(cy, {CharacterId{803}, third}));
    REQUIRE(host.HoldHost());
    const auto clicked = GENERATE(true, false);
    if (clicked)
        Select();
    for (int frame = 0; frame < 10; ++frame)
        Step();
    CHECK(writer.saves == 0);
    CHECK_FALSE(host.HasGuests());
    CHECK_FALSE(guest.Playing());

    WorldSave records;
    records.key = {rewindWorld, ActionId{2}};
    records.story = carried.lastWorld;
    records.characters = {*owner, carried};
    REQUIRE(host.ResumeHost(nextWorld, *owner, &records));
    Until([&] { return guest.Offer() && guest.Offer()->world == nextWorld; });
    CHECK_FALSE(guest.Choose({original.world, *DescribeCharacter(carried)}));
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({nextWorld, guest.Offer()->records.front()}));
    Until([&] { return guest.InParty(); });
    CHECK(guest.Playing()->World() == nextWorld);
    CHECK(reader.sheet == carried.sheet);
    CHECK(writer.saves == 1);
}

TEST_CASE_METHOD(AdmissionGames, "The host still hears a disconnect while Skyrim replaces the world",
                 "[transport][join][load][req:features/session:R4]")
{
    Connect();
    Until([&] { return guest.InParty(); });
    const auto owner = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    REQUIRE(host.HoldHost());
    guest.Close();
    Until([&] { return !host.HasGuests(); });
    REQUIRE(host.Hosting());
    REQUIRE(host.ResumeHost(nextWorld, *owner, nullptr));
    Step();
    CHECK(host.Playing()->World() == nextWorld);
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
    CHECK(writer.saves == 1);
}

TEST_CASE_METHOD(AdmissionGames, "A host load ending without a world closes the held game with its reason",
                 "[transport][join][load][req:features/session:R3]")
{
    Connect();
    Until([&] { return guest.InParty(); });
    REQUIRE(host.HoldHost());
    host.Close(DescribeFailure(JoinReason::HostLoadFailed));
    Until([&] { return host.Closed() && guest.Closed(); });
    CHECK(host.Reason() == JoinReason::HostLoadFailed);
    CHECK(DescribeJoin({.reason = host.Reason()}).state == JoinState::Ended);
    CHECK(host.Problem().contains("could not load"));
    CHECK(guest.Reason() == JoinReason::LostConnection);
    CHECK(here.freeAttempts == 0);
    CHECK_FALSE(host.Hosting());

    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    const auto retry = host.Host(nextWorld, local);
    REQUIRE(retry);
    REQUIRE(guest.Connect(retry));
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->world == nextWorld);
    Select();
    Until([&] { return guest.InParty(); });
    CHECK(guest.Playing()->World() == nextWorld);
    CHECK(there.objects.at(cup));
}

TEST_CASE_METHOD(AdmissionGames, "A failed resume closes the listener without cleaning up old handles in the new world",
                 "[transport][join][load][req:features/session:R3]")
{
    CHECK_FALSE(host.HoldHost());
    Open();
    REQUIRE(host.HoldHost());
    const auto previous = host.Callbacks();
    auto invalid = local;
    invalid.sheet.reset();
    CHECK_FALSE(host.ResumeHost(nextWorld, invalid, nullptr));
    CHECK(previous->replaced.load());
    CHECK_FALSE(host.Callbacks());
    CHECK_FALSE(host.Hosting());
    CHECK_FALSE(host.Playing());
    CHECK(host.Reason() == JoinReason::HostResumeFailed);
    CHECK(host.Problem().contains("Host again"));
    here.busy = true;
    Until([&] { return host.Closed() && guest.Closed(); });
    CHECK(here.freeAttempts == 0);
}

TEST_CASE_METHOD(AdmissionGames, "After an ordinary reload both games rebuild player copies with new registrations",
                 "[transport][load][copies][req:features/session:R3]")
{
    home.player = Dressed({});
    away.player = Dressed({});
    away.player->looks.name = "Bryn";
    Connect();
    Until([&] { return guest.InParty() && home.actors.size() == 1 && away.actors.size() == 1; });
    const auto visitor = home.actors.begin()->second.key;
    const auto owner = away.actors.begin()->second.key;
    // On 1.7.104 the transfer made on the deletion frame failed standalone Papyrus loading.
    writer.onSave = [&] { CHECK_FALSE(home.Deleting()); };
    const bool reused = GENERATE(false, true);
    if (reused)
        home.spawned.at(visitor.form) = 101; // The loaded world uses that form for a different actor.
    const auto saved = host.Playing()->SavePoint();
    REQUIRE(saved);
    const auto player = host.Playing()->PlayingCharacter(PlayerId{1});
    REQUIRE(player);
    here.supported.insert(cup);
    there.supported.insert(cup);
    REQUIRE(host.HoldHost());
    REQUIRE(host.ResumeHost(nextWorld, *player, &*saved));
    Until([&] { return guest.InParty() && guest.Playing()->World() == nextWorld; });
    Until([&] {
        const auto person = home.Observe(nextWorld, visitor.body.actor);
        const auto companion = away.Observe(nextWorld, owner.body.actor);
        return person && companion && person->looks == away.player->looks && companion->looks == home.player->looks;
    });
    REQUIRE(home.actors.size() == 1);
    REQUIRE(away.actors.size() == 1);
    const auto& person = home.actors.at(visitor.body.actor);
    const auto& companion = away.actors.at(owner.body.actor);
    CHECK_FALSE(here.supported.contains(cup));
    CHECK_FALSE(there.supported.contains(cup));
    CHECK(person.key.world == nextWorld);
    CHECK(person.key.registration > visitor.registration);
    CHECK(companion.key.world == nextWorld);
    CHECK(companion.key.registration > owner.registration);
    CHECK(person.looks == away.player->looks);
    CHECK(companion.looks == home.player->looks);
    CHECK(home.spawned.contains(visitor.form) == reused);
    if (reused)
        CHECK(home.spawned.at(visitor.form) == 101);
    CHECK(home.deleted.count(visitor.body.actor) == (reused ? 0 : 1));
    CHECK_FALSE(away.spawned.contains(owner.form));
    CHECK(away.deleted.count(owner.body.actor) == 1);
    CHECK(away.spawned.size() == 1);
    CHECK(home.spawned.size() == (reused ? 2 : 1));
}

TEST_CASE_METHOD(AdmissionGames, "An interrupted world replacement cannot retire a live actor through old handles",
                 "[transport][load][copies][req:features/session:R3]")
{
    home.player = Dressed({});
    away.player = Dressed({});
    Connect();
    Until([&] { return guest.InParty() && home.actors.size() == 1; });
    const auto visitor = home.actors.begin()->second.key;
    REQUIRE(host.HoldHost());
    host.Close();
    Until([&] { return host.Closed() && guest.Closed(); });
    CHECK(home.actors.empty());
    CHECK(home.deleted.empty());
    CHECK(home.spawned.at(visitor.form) == visitor.registration);
    // The process and its adapter outlive the network session.
    const bool reused = GENERATE(false, true);
    if (reused)
        home.spawned.at(visitor.form) = 101;
    REQUIRE(home.FinishRetirements());
    CHECK(home.deleted.count(visitor.body.actor) == (reused ? 0 : 1));
    if (reused)
        CHECK(home.spawned.at(visitor.form) == 101);
    else
        CHECK(home.spawned.empty());
}

TEST_CASE_METHOD(AdmissionGames, "A guest regains its own hands, potions and condition after rewind and reconnect",
                 "[transport][join][load][records][potions][magic][req:features/session:R2][req:features/session:R3]"
                 "[req:party/each-players-own:R2][req:party/each-players-own:R3][req:party/each-players-own:R6]")
{
    const auto port = host.Host(world, local);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    reader.inheritedSheet.personal.leftSpell = 51;
    reader.inheritedSheet.personal.voice = 53;
    reader.inheritedSheet.personal.training = 5;
    reader.afterEffects.damage = {-2, 0, 0};
    carried.bag[StackKey{boots}] = 1;
    carried.sheet->spells = {52};
    carried.sheet->personal.rightSpell = 52;
    Select();
    Until([&] { return guest.InParty(); });
    REQUIRE(reader.sheet);
    CHECK(reader.HeldMagic() == std::array<uint32_t, 3>{0, 52, 0});

    StackKey potion{kBrewed};
    potion.mixture = Mixture{false, {{ItemId{0x3eaf3}, 25, 0, 60, 30}}};
    there.bag[potion] = 2;
    guest.Playing()->Items().StackChanged(kBrewed);
    auto& own = reader.sheet->personal;
    own.training = 3;
    own.firstPerson = true;
    own.damage = {-40, -5, -1};
    own.favorites = {{StackKey{boots}, 3}};
    own.cooldowns = {{25, 40}};
    constexpr uint32_t blessing = 0xfb99a, familiar = 0x640b6;
    reader.archetypes[familiar] = {{18, 60}};
    // AltarTalosSpell, as every shrine's blessing: a lasting Fortify beside an instant Cure Disease (Skyrim.esm).
    reader.archetypes[blessing] = {{34, 28800}, {3, 0}};
    own.effects = {{blessing, 0, 30, 1440}, {familiar, 0, 5, 60}};
    const auto expected = ReadCharacter(reader).sheet;
    REQUIRE(expected);
    CHECK(expected->personal.effects == std::vector<TimedEffect>{{blessing, 0, 30, 1440}});
    constexpr PlayerId friendId{2};
    auto& game = *host.Playing();
    const auto player = game.PlayingCharacter(friendId);
    REQUIRE(player);
    guest.Playing()->ReportCharacter(guestId, player->body, *expected);
    Until([&] {
        return game.PlayingCharacter(friendId)->sheet == expected &&
               game.HostItems()->CountStack(friendId, potion) == 2;
    });
    const auto saved = game.SavePoint();
    REQUIRE(saved);
    const auto owner = game.PlayingCharacter(PlayerId{1});
    REQUIRE(owner);
    auto changed = *expected;
    ++changed.level;
    changed.personal = {};
    guest.Playing()->ReportCharacter(guestId, player->body, changed);
    Until([&] { return game.PlayingCharacter(friendId)->sheet == changed; });
    REQUIRE(host.HoldHost());
    REQUIRE(host.ResumeHost(nextWorld, *owner, &*saved));
    Until([&] { return reader.loads == 2 && guest.InParty(); });

    const auto check = [&] {
        CHECK(ReadCharacter(reader).sheet == expected);
        CHECK(reader.HeldMagic() == std::array<uint32_t, 3>{0, 52, 0});
        CHECK(reader.favorites == expected->personal.favorites);
        CHECK(reader.casts == std::vector<uint32_t>{blessing});
        CHECK(reader.instant == 0);
        CHECK(reader.deltas.damage[0] == -38);
        CHECK(reader.deltas.firstPerson == true);
        CHECK(there.bag.at(potion) == 2);
        CHECK_FALSE(here.bag.contains(potion));
        CHECK(game.PlayingCharacter(PlayerId{1})->sheet == owner->sheet);
    };
    check();
    guest.Close();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    there.bag.clear();
    reader.sheet.reset();
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    CHECK(guest.Offer()->records.front().level == expected->level);
    REQUIRE(guest.Choose({nextWorld, guest.Offer()->records.front()}));
    Until([&] { return guest.InParty(); });
    CHECK(reader.loads == 3);
    const auto returned = guest.Playing()->Actors().Status()->here;
    CHECK(returned != friendId);
    CHECK(game.HasSeat(returned));
    CHECK_FALSE(game.HasSeat(friendId));
    CHECK(guest.Playing()->Transfer().againstHeld);
    CHECK_FALSE(guest.Playing()->Transfer().fromStore);
    check();

    // Even a recast that produces no active effect must release the instant caster.
    reader.missImmediateCast = true;
    REQUIRE(host.ResumeHost(rewindWorld, *owner, &*saved));
    Until([&] { return reader.loads == 4 && guest.InParty(); });
    CHECK(reader.instant == 0);
    CHECK(reader.casts == std::vector<uint32_t>{blessing});
    REQUIRE(reader.sheet);
    CHECK(reader.sheet->personal.effects.empty());
}

TEST_CASE_METHOD(AdmissionGames, "A cancelled connection and a stale dial cannot replace a playing guest",
                 "[transport][join][req:features/session:R2][req:features/session:R6]")
{
    const auto port = host.Host(world, local);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    if (GENERATE(true, false))
        Until([&] { return guest.Offer().has_value(); });
    guest.Close();
    REQUIRE(guest.Closed());
    REQUIRE(guest.Connect(port));
    REQUIRE_FALSE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    Select();
    Until([&] { return guest.InParty(); });
    const auto before = guest.Callbacks();
    CHECK_FALSE(guest.Connect(port));
    Step();
    CHECK(guest.Callbacks() == before);
    CHECK(guest.InParty());
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 2);
    CHECK(writer.saves == 1);
    guest.Close();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    host.Close();
    Until([&] { return guest.Closed(); });
    CHECK(guest.Reason() == JoinReason::Unreachable);
    CHECK_FALSE(guest.Problem().empty());
    CHECK(reader.loads == 1);
}

TEST_CASE_METHOD(AdmissionGames, "A guest sees why the host cannot save and joins when the pause ends",
                 "[transport][join][req:features/session:R6]")
{
    writer.available = false;
    Connect();
    Until([&] { return guest.Playing() && guest.Playing()->Entry().key.action != ActionId{}; });
    REQUIRE(guest.Playing()->Entry().phase == EntryPhase::Waiting);
    REQUIRE(writer.saves == 0);
    now += 60000;
    Step();
    REQUIRE(guest.Playing());
    const auto panel = DescribeJoin({.room = RoomState::Connected,
                                     .hasGame = true,
                                     .entry = guest.Playing()->Entry().phase,
                                     .loading = guest.Playing()->Loading()});
    CHECK(panel.state == JoinState::ReceivingWorld);
    CHECK(panel.message.contains("host's game to save"));
    CHECK(writer.saves == 0);
    CHECK(reader.loads == 0);
    if (GENERATE(false, true))
    {
        host.Close();
        Until([&] { return guest.Closed(); });
        CHECK(guest.Reason() == JoinReason::LostConnection);
        CHECK_FALSE(guest.Problem().empty());
        CHECK(reader.loads == 0);
        return;
    }
    writer.available = true;
    Until([&] { return guest.InParty(); });
    CHECK(writer.saves == 1);
    CHECK(reader.loads == 1);
}

TEST_CASE_METHOD(AdmissionGames, "A retained outfit wears the bound sword on the left and leaves its twin loose",
                 "[transport][join][party-items][req:party/the-partys:R4]")
{
    const StackKey sword{ItemId{0x12eb7}};
    auto quest = sword;
    quest.alias = AliasId(0x39645, 30);
    local.bag = here.bag = {{quest, 1}};
    auto worn = quest;
    worn.wornLeft = true;
    carried.bag = {{sword, 1}, {worn, 1}};
    WorldSave saved;
    saved.key = {rewindWorld, ActionId{1}};
    saved.story = carried.lastWorld;
    saved.characters = {carried};
    const auto port = host.Host(world, local, &saved);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({world, guest.Offer()->records.front()}));
    Until([&] { return guest.InParty(); });
    CHECK(reader.inherited.at(quest) == 1);
    CHECK(there.bag.at(worn) == 1);
    CHECK(there.bag.at(sword) == 1);
    CHECK(there.CountStack(quest) == 0);
    CHECK(here.bag.at(quest) == 1);
    CHECK_FALSE(here.bag.contains(worn));
}

TEST_CASE_METHOD(AdmissionGames,
                 "Vampire appearance, abilities and counters belong to the selected player across visits",
                 "[transport][join][vampirism][records][req:party/each-players-own:R6][req:features/session:R2]")
{
    constexpr uint32_t vampire = 0xed06d, ability = 0x2e1c3, hunger = 0x2e1c4;
    const bool hostVampire = GENERATE(false, true);
    home.player = Dressed({});
    away.player = Dressed({});
    // The actor and save ports both see Bryn's ten-point pools from Record.
    away.player->state.health = {10, 0, 7};
    away.player->state.magicka = {10, 0, 8};
    away.player->state.stamina = {10, 0, 9};
    carried.sheet->personal.damage = {-3, -2, -1};
    home.player->looks.race = hostVampire ? 0x88794 : 0x13746;
    away.player->looks.race = 0x13745;
    local.sheet->base = hostVampire ? "Nord vampire" : "Nord";
    local.sheet->personal.counters[vampire] = hostVampire ? 1.f : 0.f;
    if (hostVampire)
        local.sheet->spells = {ability};
    carried.sheet->base = "Khajiit";
    carried.sheet->personal.counters[vampire] = 0;
    reader.inheritedSheet = *local.sheet;

    const auto port = host.Host(world, local);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    Select();
    Until([&] { return guest.InParty() && home.actors.size() == 1; });
    REQUIRE(ReadCharacter(reader).sheet == carried.sheet);
    if (!hostVampire)
    {
        // The native disease has already changed this player's base, appearance and ability.
        reader.sheet->base = "Khajiit vampire";
        reader.sheet->personal.counters[vampire] = 1;
        reader.sheet->spells = {ability};
        away.player->looks.race = 0x88845;
        const auto body = guest.Playing()->Actors().Status()->local;
        Until([&] { return home.actors.at(body.actor).looks.race == 0x88845; });
        CHECK(home.player->looks.race == 0x13746);
        reader.sheet->spells = {hunger};
        guest.Playing()->ReportCharacter(guestId, body, *reader.sheet);
        Until([&] { return host.Playing()->PlayingCharacter(PlayerId{2})->sheet == reader.sheet; });
    }
    const auto expected = ReadCharacter(reader).sheet;
    REQUIRE(expected);
    CHECK(host.Playing()->PlayingCharacter(PlayerId{2})->sheet == expected);
    CHECK(host.Playing()->PlayingCharacter(PlayerId{1})->sheet == local.sheet);
    guest.Close();
    Until([&] { return guest.Closed() && !host.HasGuests(); });
    reader.inheritedSheet = *local.sheet;
    reader.sheet.reset();
    REQUIRE(guest.Connect(port));
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(guest.Offer()->records.size() == 1);
    REQUIRE(guest.Choose({world, guest.Offer()->records.front()}));
    Until([&] { return guest.InParty(); });
    CHECK(ReadCharacter(reader).sheet == expected);
    CHECK(reader.inheritedSheet.personal.counters.at(vampire) == (hostVampire ? 0.f : 1.f));
    CHECK(host.Playing()->PlayingCharacter(PlayerId{1})->sheet == local.sheet);
}
