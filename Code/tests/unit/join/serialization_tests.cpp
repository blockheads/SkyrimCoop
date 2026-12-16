#include <catch2/catch.hpp>
#include <cstddef>
#include <join/rules/CoSaveFiles.h>
#include <memory>
#include <optional>
#include <plugin/Play/CoSave.h>
#include <plugin/Play/SaveGate.h>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace Coop;
using namespace Coop::CoSave;

namespace
{
constexpr uint32_t kHandle = 17;
constexpr uint32_t kLegacy = 0x43484152; // CHAR

struct Record
{
    std::string bytes;
    uint32_t type{kWorldRecordType};
    uint32_t version{kWorldRecordVersion};
    std::optional<uint32_t> length;
};

// SKSE's functions have no context argument. One registry lives through all swaps in a case.
struct Serialization
{
    inline static Serialization* s_current{};
    Serialization()
    {
        s_current = this;
    }
    Serialization(const Serialization&) = delete;
    Serialization(Serialization&&) = delete;
    Serialization& operator=(const Serialization&) = delete;
    Serialization& operator=(Serialization&&) = delete;
    ~Serialization()
    {
        Detach();
        s_current = nullptr;
    }

    Registry::Event save{}, load{}, revert{};
    std::vector<uint32_t> ids;
    std::vector<Record> records;
    size_t next{};
    size_t reads{};
    std::string_view unread;
    bool accept{true};
    Registry skse{
        .version = 4,
        .SetUniqueID =
            [](uint32_t handle, uint32_t id) {
                CHECK(handle == kHandle);
                s_current->ids.push_back(id);
            },
        .SetRevertCallback =
            [](uint32_t handle, Registry::Event event) {
                CHECK(handle == kHandle);
                s_current->revert = event;
            },
        .SetSaveCallback =
            [](uint32_t handle, Registry::Event event) {
                CHECK(handle == kHandle);
                s_current->save = event;
            },
        .SetLoadCallback =
            [](uint32_t handle, Registry::Event event) {
                CHECK(handle == kHandle);
                s_current->load = event;
            },
        .WriteRecord =
            [](uint32_t type, uint32_t version, const void* data, uint32_t count) {
                s_current->records.push_back({std::string(static_cast<const char*>(data), count), type, version});
                return s_current->accept;
            },
        .GetNextRecordInfo =
            [](uint32_t* type, uint32_t* version, uint32_t* length) {
                auto& registry = *s_current;
                registry.unread = {};
                if (registry.next == registry.records.size())
                    return false;
                const auto& record = registry.records[registry.next++];
                *type = record.type;
                *version = record.version;
                *length = record.length.value_or(static_cast<uint32_t>(record.bytes.size()));
                registry.unread = record.bytes;
                return true;
            },
        .ReadRecordData =
            [](void* data, uint32_t count) {
                ++s_current->reads;
                auto& remaining = s_current->unread;
                const auto copied = remaining.copy(static_cast<char*>(data), count);
                remaining.remove_prefix(copied);
                return static_cast<uint32_t>(copied);
            },
    };

    static void* Query(uint32_t aId)
    {
        return aId == 3 ? &s_current->skse : nullptr;
    }

    WorldRecord snapshot;
    std::optional<bool> written;
    std::optional<WorldRecord> received;
    unsigned reverts{};
    Callbacks callbacks{
        .saving = [] { return std::exchange(s_current->snapshot, {}); },
        .loaded =
            [](WorldRecord record) {
                CHECK_FALSE(s_current->received);
                s_current->received = std::move(record);
            },
        .revert = [] { ++s_current->reverts; },
        .written =
            [](bool result) {
                CHECK_FALSE(s_current->written.has_value());
                s_current->written = result;
            },
    };

    void Read(std::vector<Record> aRecords, LoadStatus aExpected)
    {
        received.reset();
        records = std::move(aRecords);
        next = 0;
        reads = 0;
        load(&skse);
        REQUIRE(received);
        CHECK(received->Status() == aExpected);
        CHECK(next == records.size());
        if (aExpected == LoadStatus::Missing || received->damaged)
            CHECK_FALSE(received->bytes);
    }
};
} // namespace

TEST_CASE_METHOD(Serialization, "A loader swap keeps SKCP and replaces all three callbacks", "[join][serialization]")
{
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    REQUIRE(save);
    REQUIRE(load);
    REQUIRE(revert);
    CHECK(ids == std::vector<uint32_t>{kCoSavePluginId});
    CHECK_FALSE(Attach(Query, kHandle, true, callbacks));
    revert(&skse);
    CHECK(reverts == 1);

    const auto oldSave = save, oldLoad = load, oldRevert = revert;
    Detach();
    Detach();
    CHECK_FALSE(save);
    CHECK_FALSE(load);
    CHECK_FALSE(revert);
    snapshot.bytes = std::make_shared<const std::string>("new");
    oldSave(&skse);
    oldLoad(&skse);
    oldRevert(&skse);
    CHECK_FALSE(written);
    CHECK_FALSE(received);
    CHECK(reverts == 1);

    callbacks.revert = [] { s_current->reverts += 10; };
    REQUIRE(Attach(Query, kHandle, false, callbacks));
    REQUIRE(save);
    REQUIRE(load);
    REQUIRE(revert);
    save(&skse);
    load(&skse);
    revert(&skse);
    CHECK(written == true);
    REQUIRE(received);
    REQUIRE(received->bytes);
    CHECK(*received->bytes == "new");
    CHECK(reverts == 11);
    CHECK(ids.size() == 1);
}

TEST_CASE_METHOD(Serialization, "Bad handles and incomplete registries leave SKSE untouched", "[join][serialization]")
{
    CHECK_FALSE(Attach(nullptr, kHandle, true, callbacks));
    CHECK_FALSE(Attach([](uint32_t) -> void* { return nullptr; }, kHandle, true, callbacks));
    CHECK_FALSE(Attach(Query, 0, true, callbacks));
    CHECK_FALSE(Attach(Query, UINT32_MAX, true, callbacks));
    CHECK_FALSE(Attach(Query, kHandle, true, {}));
    skse.version = 3;
    CHECK_FALSE(Attach(Query, kHandle, true, callbacks));
    skse.version = 4;
    skse.ReadRecordData = nullptr;
    CHECK_FALSE(Attach(Query, kHandle, true, callbacks));
    CHECK(ids.empty());
    CHECK_FALSE(save);
    CHECK_FALSE(load);
    CHECK_FALSE(revert);
}

TEST_CASE_METHOD(Serialization, "SKSE writes one binary WRLD and hands back owned bytes", "[join][serialization]")
{
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    std::string world(2 * 1024 * 1024 + 13, '\0');
    world.front() = 'A';
    world.back() = 'Z';
    snapshot.bytes = std::make_shared<const std::string>(world);
    const std::weak_ptr<const std::string> borrowed = snapshot.bytes;
    save(&skse);
    CHECK(borrowed.expired());
    CHECK(written == true);
    REQUIRE(records.size() == 1);
    CHECK(records.front().type == kWorldRecordType);
    CHECK(records.front().version == kWorldRecordVersion);
    CHECK(records.front().bytes == world);
    Read({{"old", kLegacy}, records.front(), {"other", 99}}, LoadStatus::Present);
    records.clear();
    REQUIRE(received->bytes);
    CHECK(*received->bytes == world);
}

TEST_CASE_METHOD(Serialization, "No snapshot skips writing and a refused write reports failure once",
                 "[join][serialization]")
{
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    save(&skse);
    CHECK_FALSE(written);
    snapshot.bytes = std::make_shared<const std::string>();
    save(&skse);
    CHECK(written == false);
    CHECK(records.empty());

    written.reset();
    accept = false;
    snapshot.bytes = std::make_shared<const std::string>("world");
    save(&skse);
    CHECK(written == false);
    CHECK(records.size() == 1);
}

TEST_CASE_METHOD(Serialization, "Journal sees SKSE failure or silence even when Skyrim returns success",
                 "[join][serialization][save][req:features/session:R3]")
{
    callbacks.saving = &Runtime::PinnedRecords;
    callbacks.written = &Runtime::RecordWritten;
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    const auto party = std::make_shared<const std::string>("party");
    const auto write = [&] {
        save(&skse);
        return true;
    };
    CHECK(Runtime::SaveWrite::Run({party}, write) == SaveFailure::None);
    REQUIRE(records.size() == 1);
    CHECK(records.front().bytes == *party);
    CHECK_FALSE(Runtime::PinnedRecords().bytes);

    accept = false;
    CHECK(Runtime::SaveWrite::Run({party}, write) == SaveFailure::RecordFailed);
    accept = true;
    CHECK(Runtime::SaveWrite::Run({party}, [&] {
              save(&skse);
              return false;
          }) == SaveFailure::NativeFailed);

    Runtime::RecordWritten(true); // No active call. A later save must get its own answer.
    CHECK(Runtime::SaveWrite::Run({party}, [] { return true; }) == SaveFailure::MissingRecord);
    Detach();
    callbacks.written = nullptr;
    REQUIRE(Attach(Query, kHandle, false, callbacks));
    CHECK(Runtime::SaveWrite::Run({party}, write) == SaveFailure::MissingRecord);
}

TEST_CASE_METHOD(Serialization, "Solo saves may omit SKCP but a reported error still fails the save",
                 "[join][serialization][save]")
{
    callbacks.written = &Runtime::RecordWritten;
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    const auto write = [&] {
        save(&skse);
        return true;
    };
    CHECK(Runtime::SaveWrite::Run({}, write) == SaveFailure::None);
    CHECK(records.empty());
    snapshot.bytes = std::make_shared<const std::string>("solo");
    accept = false;
    CHECK(Runtime::SaveWrite::Run({}, write) == SaveFailure::RecordFailed);
    CHECK(Runtime::SaveWrite::Run({}, write) == SaveFailure::None);
}

TEST_CASE_METHOD(Serialization, "A solo overwrite requires the original party payload and its version",
                 "[join][serialization][save][req:features/session:R3]")
{
    callbacks.saving = &Runtime::PinnedRecords;
    callbacks.written = &Runtime::RecordWritten;
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    const WorldRecord newer{std::make_shared<const std::string>("opaque"), kWorldRecordVersion + 1};
    CHECK(Runtime::SaveWrite::Run(newer, [] { return true; }) == SaveFailure::MissingRecord);
    CHECK(Runtime::SaveWrite::Run(newer, [&] {
              save(&skse);
              return true;
          }) == SaveFailure::None);
    REQUIRE(records.size() == 1);
    CHECK(records.front().bytes == *newer.bytes);
    CHECK(records.front().version == newer.version);
}

TEST_CASE("Another writer cannot enter SKSE or replace the first save's records", "[join][serialization][save]")
{
    const auto party = std::make_shared<const std::string>("party");
    const auto other = std::make_shared<const std::string>("other");
    bool entered{};
    const auto attempt = [&] {
        return Runtime::SaveWrite::Run({other}, [&] {
            entered = true;
            return true;
        });
    };
    const auto result = Runtime::SaveWrite::Run({party}, [&] {
        CHECK(Runtime::SaveWrite::Active());
        CHECK(attempt() == SaveFailure::Busy);
        SaveFailure competing{};
        std::thread worker([&] {
            competing = attempt();
            Runtime::RecordWritten(false); // A result on a different stack cannot affect this save.
        });
        worker.join();
        CHECK(competing == SaveFailure::Busy);
        CHECK_FALSE(entered);
        CHECK(Runtime::PinnedRecords().bytes == party);
        Runtime::RecordWritten(true);
        return true;
    });
    CHECK(result == SaveFailure::None);
    CHECK_FALSE(Runtime::SaveWrite::Active());
    CHECK_FALSE(Runtime::PinnedRecords().bytes);
    CHECK(Runtime::SaveWrite::Run({other}, [] {
              Runtime::RecordWritten(false);
              Runtime::RecordWritten(true);
              return true;
          }) == SaveFailure::RecordFailed);
}

TEST_CASE_METHOD(Serialization, "Missing, legacy and malformed records never reuse an earlier world",
                 "[join][serialization]")
{
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    Read({{"valid"}}, LoadStatus::Present);
    Read({}, LoadStatus::Missing);
    Read({{"old", kLegacy}}, LoadStatus::Missing);
    CHECK(reads == 0);
    Read({{""}}, LoadStatus::Invalid);
    Read({{"future", kWorldRecordType, 2}}, LoadStatus::Invalid);
    Read({{"first"}, {"second"}}, LoadStatus::Invalid);
    Read({{"bad", kWorldRecordType, 0}, {"valid"}}, LoadStatus::Invalid);
    CHECK(reads == 1);
    CHECK_FALSE(received->bytes);
    Read({{"short", kWorldRecordType, 1, kMaxCoSaveRecordSize}}, LoadStatus::Invalid);
    CHECK(reads == 1);
    Read({{"oversize", kWorldRecordType, 1, kMaxCoSaveRecordSize + 1}}, LoadStatus::Invalid);
    CHECK(reads == 0);
}

TEST_CASE_METHOD(Serialization, "A solo save repeats a complete unsupported WRLD with its original version",
                 "[join][serialization][req:features/session:R3]")
{
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    const std::string bytes("future\0record", 13);
    constexpr uint32_t version = kWorldRecordVersion + 1;
    Read({{bytes, kWorldRecordType, version}}, LoadStatus::Invalid);
    REQUIRE(received->bytes);
    snapshot = *received;
    records.clear();
    save(&skse);
    REQUIRE(records.size() == 1);
    CHECK(records.front().type == kWorldRecordType);
    CHECK(records.front().version == version);
    CHECK(records.front().bytes == bytes);
}

TEST_CASE_METHOD(Serialization, "A late change marks the complete pinned party record for recovery",
                 "[save-freeze][serialization][req:features/session:R3]")
{
    callbacks.saving = &Runtime::PinnedRecords;
    callbacks.written = &Runtime::RecordWritten;
    REQUIRE(Attach(Query, kHandle, true, callbacks));
    const auto party = std::make_shared<const std::string>("party");
    const auto result = Runtime::SaveWrite::Run({party}, [&] {
        save(&skse);
        return true;
    }, [] { return false; });
    CHECK(result == SaveFailure::Interrupted);
    REQUIRE(records.size() == 1);
    CHECK(records.front().type == kWorldRecordType);
    CHECK(records.front().version == kInterruptedWorldVersion);
    CHECK(records.front().bytes == *party);
    Read({records.front()}, LoadStatus::Present);
}

TEST_CASE("An interrupted save that cannot write its record reports the write failure",
          "[save][save-freeze][req:features/session:R3]")
{
    const auto party = std::make_shared<const std::string>("party");
    const auto result = Runtime::SaveWrite::Run({party}, [] {
        static_cast<void>(Runtime::PinnedRecords());
        Runtime::RecordWritten(false);
        return true;
    }, [] { return false; });
    CHECK(result == SaveFailure::RecordFailed);
}

TEST_CASE("A blocked co-save cannot be confirmed by a later callback in the same save",
          "[save][save-freeze][req:features/session:R3]")
{
    const auto party = std::make_shared<const std::string>("party");
    bool ready = true;
    const auto check = [&] { return ready; };
    const auto result = Runtime::SaveWrite::Run({party}, [&] {
        ready = false;
        CHECK(Runtime::PinnedRecords().version == kInterruptedWorldVersion);
        CHECK(Runtime::PinnedRecords().bytes == party);
        ready = true;
        CHECK(Runtime::PinnedRecords().version == kInterruptedWorldVersion);
        CHECK(Runtime::PinnedRecords().bytes == party);
        Runtime::RecordWritten(true);
        return true;
    }, check);
    CHECK(result == SaveFailure::Interrupted);
    CHECK_FALSE(Runtime::SaveWrite::Active());

    CHECK(Runtime::SaveWrite::Run({party}, [&] {
              CHECK(Runtime::PinnedRecords().bytes == party);
              Runtime::RecordWritten(true);
              return true;
          }, check) == SaveFailure::None);
}
