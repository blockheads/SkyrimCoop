#include <fake/TransportGames.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
SaveAction ManualSave(const TransportPlayer& aPlayer)
{
    return DecideSaveRequest(SaveRequest::Save, *aPlayer.native.access.Read());
}

void Prepare(TransportPlayer& aPlayer)
{
    auto& frame = aPlayer.native.frame;
    frame.ordinary = LoadResult::Reverting;
    frame.changingWorld = true;
    frame.ready = false;
}

void Loaded(TransportPlayer& aPlayer)
{
    auto& frame = aPlayer.native.frame;
    frame.ordinary = LoadResult::Loaded;
    frame.changingWorld = false;
    frame.ready = true;
}
} // namespace

TEST_CASE_METHOD(TransportGames, "A boot load precedes hosting and a refused later load keeps the party",
                 "[play][transport][load][req:features/session:R3]")
{
    Loaded(local);
    Connect();
    CHECK(local.native.reads == 1);
    REQUIRE(ManualSave(local) == SaveAction::Write);
    const auto old = local.native.input;
    REQUIRE(old);
    auto& frame = local.native.frame;
    frame.ordinary = LoadResult::Pending;
    frame.changingWorld = true;
    Step();
    CHECK_FALSE(host.Held());
    CHECK_FALSE(old->replaced.load());
    frame.ordinary = LoadResult::Refused;
    frame.changingWorld = false;
    Step();
    REQUIRE(host.HasGuests());
    CHECK(guest.InParty());
    CHECK(local.native.input == old);
    CHECK(local.native.notices == std::vector<std::string>{std::string(LoadRefusalNotice())});
    const auto before = local.native.publications;
    Step();
    CHECK(local.native.publications == before + 1);
    CHECK(local.native.access.Read()->records == local.native.archive.Current());
    CHECK(host.Reason() == JoinReason::None);
}

TEST_CASE_METHOD(TransportGames, "A held host polls departures and stages the replacement with a new input",
                 "[play][transport][load][req:features/session:R3]")
{
    Connect();
    const auto old = local.native.input;
    REQUIRE(old);
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    CHECK(old->replaced.load());
    CHECK_FALSE(local.native.input);
    CHECK_FALSE(local.native.tracking);
    CHECK(ManualSave(local) == SaveAction::Refuse);
    const bool leaves = GENERATE(true, false);
    if (leaves)
    {
        visitor.play.Leave();
        Until([&] { return !host.HasGuests(); });
    }
    Step();
    CHECK(host.Held());
    CHECK(host.Playing()->World() == world);
    CHECK(local.files.saves == 1);
    local.native.nextWorld = WorldId{42};
    local.native.archive.Replace({});
    // Skyrim can spend longer than an entire arrival budget inside the native load.
    now += 180001;
    Loaded(local);
    Step();
    REQUIRE(host.Hosting());
    REQUIRE(local.native.input);
    CHECK(local.native.input != old);
    CHECK_FALSE(local.native.input->replaced.load());
    CHECK(host.Playing()->World() == WorldId{42});
    CHECK(local.native.reads == 2);
    if (!leaves)
    {
        REQUIRE(host.Playing()->Saving() != SaveResult::TimedOut);
        Until([&] { return guest.InParty() && guest.Playing()->World() == WorldId{42}; });
    }
    CHECK(visitor.files.loads == (leaves ? 1 : 2));
    CHECK(host.HasGuests() == !leaves);
}

TEST_CASE_METHOD(TransportGames, "A failed native load and a failed player read end the held session differently",
                 "[play][transport][load][req:features/session:R3]")
{
    Connect();
    Prepare(local);
    Step();
    REQUIRE(host.Held());
    auto& frame = local.native.frame;
    const auto reason = GENERATE(JoinReason::HostLoadFailed, JoinReason::HostResumeFailed);
    if (reason == JoinReason::HostLoadFailed)
    {
        frame.changingWorld = false;
        if (GENERATE(true, false))
            frame.mainMenu = true;
        else
            frame.ordinary = LoadResult::Failed;
    }
    else
    {
        Loaded(local);
        local.native.readable = false;
    }
    Until([&] { return local.play.Idle() && guest.Closed(); });
    CHECK(host.Reason() == reason);
    CHECK(local.play.Problem() == JoinReasonText(reason));
    CHECK_FALSE(local.native.input);
    CHECK(here.freeAttempts == 0);
    CHECK(ManualSave(local) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "A picker leaves solo saves alone until a choice actually goes out",
                 "[play][transport][pick][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    const auto saved = visitor.native.access.Read();
    CHECK(ManualSave(visitor) == SaveAction::Forward);
    CHECK_FALSE(guest.Choose({WorldId{42}, {}}));
    Step();
    CHECK(visitor.native.access.Read() == saved);
    const bool submitted = GENERATE(true, false);
    if (submitted)
    {
        visitor.files.result = LoadResult::Refused;
        Choose(visitor);
        CHECK(ManualSave(visitor) == SaveAction::Refuse);
        CHECK(DecideSaveRequest(SaveRequest::Load, *visitor.native.access.Read()) == SaveAction::Refuse);
    }
    else
        visitor.play.Leave();
    Until([&] { return visitor.play.Idle(); });
    CHECK(visitor.files.fades == (submitted ? 1 : 0));
    CHECK(visitor.native.requests == 0);
    CHECK(visitor.native.restores == 0);
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "Losing the host during creation restores the backed-up solo game after cleanup",
                 "[play][transport][creation][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    there.bag[plainMug] = 3;
    visitor.native.BackUp();
    visitor.play.Selected();
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.play.Displaced();
    there.bag.clear();
    host.Close();
    for (int i = 0; i < 1000 && !guest.Closed(); ++i)
        visitor.Frame(++now, true);
    REQUIRE(guest.Closed());
    CHECK(visitor.play.Leaving());
    CHECK(visitor.native.restores == 0);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.pauseLoad = true;
    Step();
    Step();
    CHECK(visitor.native.restores == 1);
    CHECK(visitor.play.Leaving());
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.pauseLoad = false;
    Until([&] { return visitor.play.Idle(); });
    CHECK(there.bag.at(plainMug) == 3);
    CHECK(visitor.native.restores == 1);
    CHECK(visitor.native.requests == 0);
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "A failed backup return or a successful arrival needs a confirmed menu exit",
                 "[play][transport][session-exit][req:features/session:R4]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    auto& native = visitor.native;
    native.BackUp();
    visitor.play.Selected();
    visitor.play.Displaced();
    const bool arrived = GENERATE(true, false);
    if (arrived)
    {
        Choose(visitor);
        Until([&] { return guest.InParty(); });
        REQUIRE(native.tracking);
        there.busy = true;
        visitor.play.Leave();
        Step();
        CHECK(visitor.play.Leaving());
        CHECK_FALSE(guest.Closed());
        CHECK(native.captures.back() == ProgressBoundary::Exit);
        CHECK(native.requests == 0);
        there.busy = false;
    }
    else
    {
        visitor.files.result = LoadResult::Refused;
        visitor.play.Leave(GuestDeparture::FailedArrival);
    }
    Until([&] { return native.requests == 1; });
    CHECK(native.restores == (arrived ? 0 : 1));
    CHECK(visitor.files.fades == (arrived ? 0 : 1));
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    now += 4998;
    Step();
    CHECK(native.requests == 1);
    Step();
    CHECK(native.requests == 2);
    now += 5000;
    Step();
    Step();
    REQUIRE(visitor.play.Stalled());
    CHECK(visitor.play.Leaving());
    CHECK(native.notices.size() == 1);
    CHECK(native.requests == 2);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    native.frame.mainMenu = true;
    Step();
    CHECK(visitor.play.Idle());
    CHECK_FALSE(visitor.play.Stalled());
    CHECK(ManualSave(visitor) == SaveAction::Forward);
}

TEST_CASE_METHOD(TransportGames, "A prepared guest load outlives the join clock and protects the world after loss",
                 "[play][transport][session-exit][req:features/session:R4]")
{
    Host();
    Dial(visitor);
    visitor.native.pauseLoad = true;
    Choose(visitor);
    Until([&] { return guest.Playing() && guest.Playing()->Loading() == LoadResult::Reverting; });
    guestOffset = 180001;
    Step();
    REQUIRE(guest.Playing());
    // The listener remains while PrepareForLoad has already closed the old inbox.
    CHECK(guest.Callbacks()->replaced.load());
    host.Close();
    Until([&] { return guest.Closed(); });
    CHECK(there.freeAttempts == 0);
    CHECK(visitor.play.Leaving());
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    CHECK(visitor.native.requests == 0);
    visitor.native.pauseLoad = false;
    Step();
    CHECK(visitor.native.requests == 1);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    visitor.native.frame.mainMenu = true;
    Step();
    CHECK(visitor.play.Idle());
}

TEST_CASE_METHOD(TransportGames, "A long prepared load keeps only its own place while another guest enters",
                 "[play][transport][join][load][req:features/session:R3][req:features/session:R6]")
{
    guestOffset = 900000;
    Host();
    Dial(visitor);
    visitor.native.pauseLoad = true;
    Choose(visitor);
    Until([&] { return guest.Playing() && guest.Playing()->Loading() == LoadResult::Reverting; });
    const auto joining = visitor.native.Current();
    auto& other = Add(install);
    Dial(other);
    Choose(other);
    Until([&] { return other.net.InParty(); });

    for (int i = 0; i < 9; ++i)
    {
        now += 45000;
        Step();
        REQUIRE(guest.Playing());
        REQUIRE_FALSE(host.Playing()->Preview(joining));
        CHECK_FALSE(guest.InParty());
        CHECK(other.net.InParty());
        CHECK(host.Playing()->HostItems()->JoinOrder().size() == 2);
    }
    visitor.native.pauseLoad = false;
    Until([&] { return guest.InParty(); });
    CHECK(visitor.files.loads == 1);
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 3);
    CHECK(guest.Reason() == JoinReason::None);
}

TEST_CASE_METHOD(TransportGames, "A fresh offer returns the original solo game to its own save gate",
                 "[play][transport][join][req:features/session:R2]")
{
    Host();
    Dial(visitor);
    Until([&] { return guest.Offer().has_value(); });
    REQUIRE(ManualSave(visitor) == SaveAction::Forward);
    Prepare(local);
    Step();
    Choose(visitor);
    REQUIRE(ManualSave(visitor) == SaveAction::Refuse);
    const bool created = GENERATE(false, true);
    if (created)
        visitor.play.Displaced();
    local.native.nextWorld = WorldId{42};
    Loaded(local);
    Until([&] { return guest.Offer() && guest.Offer()->world == WorldId{42}; });
    REQUIRE_FALSE(guest.Playing());
    CHECK(ManualSave(visitor) == (created ? SaveAction::Refuse : SaveAction::Forward));
    Choose(visitor);
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
    Until([&] { return guest.InParty(); });
    CHECK(guest.Playing()->World() == WorldId{42});
    CHECK(ManualSave(visitor) == SaveAction::Refuse);
}
