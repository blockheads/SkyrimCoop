#pragma once
#include <copy/rules/Population.h>
#include <fake/FakeSave.h>
#include <fake/Party.h>
#include <functional>
#include <game/GameInput.h>
#include <game/PlayPort.h>
#include <join/PartyArchive.h>
#include <join/ProgressPort.h>
#include <join/SavePublication.h>
#include <join/rules/Arrival.h>
#include <join/rules/Travelers.h>
#include <plugin/Play/LocalCharacters.h>
#include <utility>

namespace Coop::Tests
{
// File operations use the same FakeSave as Game. Pump reports their completion at the next native boundary.
struct FakePlay final : PlayPort, ProgressPort
{
    FakeSave& files;
    uint64_t account;
    PlayFrame frame{.ready = true, .idleStorage = true};
    WorldId nextWorld{world};
    bool readable{true};
    bool pauseLoad{};
    std::function<void()> afterLoad;
    PartyArchive& archive = files.observations.Archive();
    SavePublication access;
    std::shared_ptr<GameInput> input;
    uint64_t revision{}, skillUses{};
    int progressReads{}, practiceReads{}, scriptReads{}, writes{}, checks{};
    const LocalCharacters* disk{};
    std::optional<Character> stored;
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
        frame.backup = files.observations.HasBackup();
        frame.transferring = files.observations.Transferring();
        frame.displaced = files.observations.Displaced();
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
    SavePublication::View PublishSaves(PartyArchive::Record aRecords) override
    {
        auto view = access.Publish(access.Read(), std::move(aRecords), archive.TakeSamples());
        REQUIRE(view);
        ++publications;
        return view;
    }
    void DrainSaves() override
    {
        ++drains;
    }
    std::optional<Character> TakeGuest() override
    {
        return files.observations.TakeGuest();
    }
    ProgressPort& ProgressSource() override
    {
        return *this;
    }
    ProgressStamp ProgressRevision() override
    {
        return {revision, skillUses};
    }
    std::optional<SkillExperience> ReadPractice() override
    {
        ++practiceReads;
        if (!readable || !files.sheet)
            return {};
        SkillExperience result{};
        for (size_t i = 0; i < result.size(); ++i)
            result[i] = files.sheet->skills[i].experience;
        return result;
    }
    QuestStates ReadScriptFields() override
    {
        ++scriptReads;
        if (!readable || !files.sheet)
            return {};
        QuestStates result;
        for (const auto& [id, quest] : files.sheet->personal.scripts)
            result[id].fields = quest.fields;
        return result;
    }
    std::optional<Character> ReadProgress(const Character& aSelected, ActorLife aBody, bool aHosting) override
    {
        ++progressReads;
        if (!readable || files.inventory.reader || !OwnsTraveler(account, aSelected))
            return {};
        const auto& player = files.actors.player;
        const bool alive = player ? !player->state.dead : aSelected.alive;
        Character seen{aSelected.id, aBody, files.inventory.bag, aSelected.lastWorld, 0, alive, account};
        seen.sheet = aHosting ? Current().sheet : files.sheet;
        if (!ValidCharacter(seen))
            return {};
        return seen;
    }
    bool Stored(const Character& aCharacter) override
    {
        ++checks;
        return disk ? disk->Matches(aCharacter) : stored == aCharacter;
    }
    bool Store(const Character& aCharacter) override
    {
        ++writes;
        if (disk)
            return disk->Store(aCharacter);
        stored = aCharacter;
        return true;
    }
    void BackUp()
    {
        REQUIRE(files.observations.BackUp(files.identity, [this](const PartyArchive::Record& aRecord) {
            REQUIRE(files.Save({}, *aRecord));
            return std::optional{files.saved};
        }));
    }
    LoadResult RestoreBackup() override
    {
        const auto before = files.loads;
        const auto result = files.observations.RestoreBackup(
            files, frame.idleStorage, frame.now, [this](SaveIdentity aIdentity) {
                return files.RestoreIdentity(aIdentity);
            });
        restores += files.loads - before;
        return result;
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
        files.observations.EndVisit();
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
        if (!files.prepared)
        {
            if (input)
                input->PrepareLoad();
            const auto started = files.BeginLoad(FakeSave::kFile, apGame != nullptr);
            if (apGame && started.transfer)
                apGame->Loaded(*started.transfer);
        }
        if (pauseLoad)
            return;
        completed = files.loads;
        const auto result = files.FinishLoad(FakeSave::kFile, apGame != nullptr);
        if (afterLoad)
            afterLoad();
        if (apGame && result.transfer)
            apGame->Loaded(*result.transfer);
    }

    int completed{};
    std::optional<FilePickup> pickup;
};
} // namespace Coop::Tests
