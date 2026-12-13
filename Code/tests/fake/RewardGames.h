#pragma once
#include <Opcodes.h>
#include <Wire/Archive.h>
#include <algorithm>
#include <fake/SaveGames.h>
#include <party/RewardPort.h>
#include <set>

namespace Coop::Tests
{
inline CharacterSheet Trained()
{
    CharacterSheet sheet;
    sheet.name = "Traveler";
    sheet.base = "player base";
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 15;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 0;
    return sheet;
}

struct FakeRewards final : RewardPort
{
    explicit FakeRewards(FakeSave& aSave) : save(aSave)
    {
    }
    FakeSave& save;
    float multiplier{1};
    bool readable{true}, ready{true}, deferred{}, available{true}, keepSpell{};
    int attempts{}, reads{};
    std::vector<RewardProblem> warnings;
    [[nodiscard]] bool Available() const override
    {
        return available;
    }
    void Warn(RewardProblem aProblem, uint64_t, const StoryReward&) override
    {
        warnings.push_back(aProblem);
    }
    std::vector<StoryReward> applied;
    std::vector<bool> quiet;
    std::shared_ptr<std::atomic_bool> returning;
    std::set<uint32_t> learned, factions;
    std::map<uint32_t, int32_t> ranks;
    std::optional<CharacterSheet> ReadSheet() override
    {
        ++reads;
        return readable ? save.sheet : std::nullopt;
    }
    bool Apply(const StoryReward& aReward, bool aQuiet, std::shared_ptr<std::atomic_bool> aDone) override
    {
        ++attempts;
        if (!ready || !save.sheet)
            return false;
        auto& sheet = *save.sheet;
        applied.push_back(aReward);
        quiet.push_back(aQuiet);
        using enum Award;
        switch (aReward.kind)
        {
        case AdvanceSkill: {
            // Skill rows begin at OneHanded (6).
            static const std::map<std::string, size_t> skills{
                {"OneHanded", 0}, {"Speechcraft", 11}, {"Alteration", 12}};
            sheet.skills.at(skills.at(aReward.name)).experience += aReward.amount * multiplier;
            break;
        }
        case IncrementSkill:
        case IncrementSkillBy:
            sheet.skills[0].level += aReward.kind == IncrementSkill ? 1.f : static_cast<float>(aReward.count);
            break;
        case AddPerkPoints:
            sheet.perkPoints = static_cast<uint8_t>(sheet.perkPoints + aReward.count);
            break;
        case AddPerk:
            sheet.perks[aReward.form] = 1;
            break;
        case RemovePerk:
            sheet.perks.erase(aReward.form);
            break;
        case ModActorValue:
            if (aReward.name == "DragonSouls")
                sheet.values[133] += aReward.amount;
            else
            {
                const uint8_t value = aReward.name == "Health" ? 24 : 32;
                sheet.permanent[value] += aReward.amount;
                sheet.values[value] += aReward.amount;
            }
            break;
        case TeachWord:
            learned.insert(aReward.form);
            break;
        case UnlockWord:
            sheet.words.push_back(aReward.form);
            break;
        case AddSpell:
            sheet.spells.push_back(aReward.form);
            break;
        case RemoveSpell:
            if (!keepSpell)
                std::erase(sheet.spells, aReward.form);
            break;
        case Relationship:
            ranks[aReward.form] = aReward.count;
            break;
        case AddToFaction:
            factions.insert(aReward.form);
            break;
        case RemoveFromFaction:
            factions.erase(aReward.form);
            break;
        default:
            FAIL("Unexpected progression call");
        }
        if (deferred)
            returning = std::move(aDone);
        else
            aDone->store(true);
        return true;
    }
};

struct RewardPlayer
{
    PlayerId seat;
    FakeInventory bag;
    FakeCopies copies;
    FakePlayback playback{copies};
    FakeSave save{bag, copies};
    FakeRewards native{save};
    Game game;
    std::vector<size_t> sheetBytes;
    Character profile;
    RewardPlayer(PlayerId aSeat, ActorLife aBody, CharacterId aId, uint64_t aAccount,
                 DialoguePort* apDialogue = nullptr, ScriptPort* apScripts = nullptr)
        : seat(aSeat), game(world, aSeat, ana, aBody,
                            {.inventory = bag,
                             .copies = &copies,
                             .movement = &playback,
                             .animation = &playback,
                             .saves = &save,
                             .dialogue = apDialogue,
                             .scripts = apScripts,
                             .rewards = &native}),
          profile{aId, aBody, {}, {}, 0, true, aAccount, Trained()}
    {
        save.sheet = profile.sheet;
    }
};

// A fresh connection for each arrival, including returning characters. No direct application to a guest.
struct RewardGames
{
    explicit RewardGames(DialoguePort* apHome = nullptr, DialoguePort* apAway = nullptr,
                         ScriptPort* apGuestScripts = nullptr, ScriptPort* apHostScripts = nullptr)
        : home(ana, first, hostId, 101, apHome, apHostScripts), away(ben, second, guestId, 202, apAway, apGuestScripts)
    {
    }
    RewardPlayer home, away;
    Game& host = home.game;
    std::map<PlayerId, RewardPlayer*> guests;
    uint64_t now{1200};

    void Start(const WorldSave* apSaved = nullptr)
    {
        REQUIRE(host.OpenHost(home.profile, apSaved));
        Frame(4);
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            for (const auto& [seat, peer] : guests)
                for (auto& packet : peer->game.Outgoing())
                {
                    Wire::Buffer::Reader reader(packet.bytes);
                    WorldId stamp{};
                    Wire::Read(reader, stamp);
                    uint64_t opcode{};
                    if (reader.ReadBits(opcode, sizeof(RequestOpcode) * 8) && opcode == kRequestCharacterSheet)
                        peer->sheetBytes.push_back(packet.bytes.size());
                    host.Bind(seat).Receive(std::move(packet.bytes));
                }
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guests.at(packet.destination)->game.Bind(ana).Receive(std::move(packet.bytes));
            host.BetweenFrames();
            home.copies.Render();
            for (const auto& [seat, peer] : guests)
            {
                peer->game.UpdateAt(now);
                peer->game.BetweenFrames();
                peer->copies.Render();
            }
            now += 20;
        }
    }
    void Begin(RewardPlayer& aPeer)
    {
        guests.emplace(aPeer.seat, &aPeer);
        const auto before = home.save.saves;
        REQUIRE(host.Enter(aPeer.seat, aPeer.profile));
        Frame(5);
        REQUIRE(home.save.saves == before + 1);
        REQUIRE(home.save.key == aPeer.game.Entry().key);
        // ApplyBase reads player-knows flags from the transferred world before installing personal unlocks.
        aPeer.save.shouts.learnedWords.assign(home.native.learned.begin(), home.native.learned.end());
    }
    void Finish(RewardPlayer& aPeer)
    {
        host.Files({home.save.key, home.save.saved});
        Frame(20);
        REQUIRE(aPeer.game.Entry().phase == EntryPhase::Ready);
    }
    void Join(RewardPlayer& aPeer)
    {
        Begin(aPeer);
        Finish(aPeer);
    }
    void Story(StoryReward aReward)
    {
        // As in Dispatch::Call the host has run the original before reporting the input.
        REQUIRE(home.native.Apply(aReward, false, std::make_shared<std::atomic_bool>(false)));
        host.ScriptInput()->Granted({std::move(aReward)});
    }
};
} // namespace Coop::Tests
