#pragma once
#include <copy/rules/Population.h>
#include <fake/FakeSave.h>
#include <fake/Party.h>
#include <game/GameInput.h>
#include <game/PlayPort.h>
#include <join/PartyArchive.h>
#include <join/SavePublication.h>
#include <join/rules/Progress.h>
#include <join/rules/Travelers.h>
#include <utility>

namespace Coop::Tests
{
// File operations use the same FakeSave as Game. Pump reports their completion at the next native boundary.
struct FakePlay final : PlayPort
{
    FakeSave& files;
    uint64_t account;
    PlayFrame frame{.ready = true, .idleStorage = true};
    WorldId nextWorld{world};
    bool readable{true};
    bool pauseLoad{};
    PartyArchive archive;
    SavePublication access;
    std::shared_ptr<GameInput> input;
    std::optional<Character> tracking;
    std::vector<ProgressBoundary> captures;
    std::vector<std::string> notices;
    int requests{}, restores{}, drains{}, publications{}, reads{};

    FakePlay(FakeSave& aFiles, uint64_t aAccount) : files(aFiles), account(aAccount)
    {
        files.result = LoadResult::Pending;
        files.onSave = [this] {
            if (files.key != SaveKey{})
                pickup = FilePickup{files.key, files.saved};
        };
    }

    [[nodiscard]] Character Current() const
    {
        Character record{CharacterId{account + 100}, first, files.inventory.bag, StoryId{77}, 0, true, account};
        auto& sheet = record.sheet.emplace();
        const auto& player = files.actors.player;
        sheet.name = player ? player->looks.name : std::to_string(account);
        sheet.base = "player base";
        sheet.level = 12;
        for (uint8_t id = 6; id <= 23; ++id)
            sheet.values[id] = 50;
        sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
        sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
        sheet.values[133] = 2;
        return record;
    }

    HostPlayer ReadHost(uint64_t aAccount, const WorldSave* apRecords) override
    {
        ++reads;
        const auto identity = DecideTraveler(TravelerUse::Host, aAccount, apRecords);
        if (!identity || !readable)
            return {.problem = "Unavailable player"};
        auto player = Current();
        if (identity->id != CharacterId{})
            player.id = identity->id;
        player.lastWorld = identity->story;
        player.body = {PlayerSubject(PlayerId{1}), LifeId{1}};
        return {nextWorld, std::move(player)};
    }

    PlayFrame Pump(Game* apGame) override
    {
        if (auto saved = std::exchange(pickup, {}); apGame && saved)
            apGame->Files(std::move(*saved));
        if (files.loads != completed)
            CompleteLoad(apGame);
        frame.readingItems = files.inventory.reader;
        frame.backup = backup.has_value();
        const auto observed = frame;
        frame.ordinary = LoadResult::Playing;
        return observed;
    }

    PartyArchive& Archive() override
    {
        return archive;
    }
    void BindInput(std::shared_ptr<GameInput> aInput) override
    {
        input = std::move(aInput);
    }
    void BeginSaves(SaveMode aMode, WorldId aWorld) override
    {
        access.Begin(aMode, static_cast<uint64_t>(aWorld));
    }
    void PublishSaves(PartyArchive::Record aRecords) override
    {
        if (aRecords)
        {
            REQUIRE(access.Publish(access.Read(), std::move(aRecords)));
            ++publications;
        }
    }
    void DrainSaves() override
    {
        ++drains;
    }
    std::optional<Character> TakeGuest() override
    {
        return std::exchange(guest, {});
    }
    void Track(std::optional<Character> aCharacter) override
    {
        tracking = std::move(aCharacter);
    }
    void Capture(Game&, bool, ProgressBoundary aBoundary) override
    {
        captures.push_back(aBoundary);
    }
    void BackUp()
    {
        original = archive.Current();
        REQUIRE(files.Save({}, original ? *original : "Solo"));
        backup = files.saved;
        restoration = LoadResult::Playing;
    }
    LoadResult RestoreBackup() override
    {
        REQUIRE(backup);
        if (restoration == LoadResult::Playing)
        {
            ++restores;
            restoration = files.Load({}, *backup);
        }
        return restoration;
    }
    void ForgetBackup() override
    {
        backup.reset();
        original.reset();
    }
    void ClearFade() override
    {
        files.ClearFade();
    }
    void RequestMainMenu() override
    {
        ++requests;
    }
    void EndVisit() override
    {
        frame.displaced = false;
        guest.reset();
        ForgetBackup();
    }
    void Notify(std::string_view aMessage) override
    {
        notices.emplace_back(aMessage);
    }

  private:
    void CompleteLoad(Game* apGame)
    {
        if (files.result != LoadResult::Pending)
        {
            completed = files.loads;
            return;
        }
        const bool restoring = files.key == SaveKey{};
        if (!restoring)
            frame.displaced = true;
        if (pauseLoad)
        {
            if (!frame.transferring && apGame)
                apGame->Loaded({files.key, LoadResult::Reverting});
            frame.transferring = true;
            return;
        }
        frame.transferring = false;
        completed = files.loads;
        if (input)
            input->replaced = true;
        files.FinishLoad();
        const auto proof = FakeSave::NativeLoad("SkyrimCoop123", "SkyrimCoop123.ess");
        const auto result = CheckTransfer(proof, true, false);
        if (restoring)
        {
            restoration = result;
            archive.Replace(original);
        }
        else if (apGame)
        {
            auto records = ReadRecords(files.loaded);
            REQUIRE(records);
            REQUIRE(records->characters.size() == 1);
            guest = std::move(records->characters.front());
            apGame->Loaded({files.key, result});
        }
    }

    int completed{};
    std::optional<FilePickup> pickup;
    std::optional<Character> guest;
    std::optional<NativeSave> backup;
    PartyArchive::Record original;
    LoadResult restoration{};
};
} // namespace Coop::Tests
