// Characters in the host's save and joining with the host's world (docs/design/join-flow.md, "As built"): a guest's
// record reaches the host's store and its saves (HostRecords, CharacterRecords); a friend joining from a game of its
// own brings its character into the host's save, a friend the host's save knows joins from the main menu as that
// character (JoinService, HostSaveTransfer).
#include "Party.h"
#include <join/SaveStore.h>
#include "Fixtures.h"

#include <core/MenuEvent.h>
#include <core/UpdateEvent.h>
#include <join/NewGameEvent.h>
#include <join/GameLoadedEvent.h>
#include <Messages/AuthenticationResponse.h>
#include <core/SessionNoticeEvent.h>
#include <join/JoinService.h>
#include <join/SaveService.h>
#include <items/PartyItems.h>
#include <core/SessionService.h>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;

Inventory::Entry Item(uint32_t aBase, int32_t aCount, bool aQuest = false)
{
    Inventory::Entry entry;
    entry.BaseId = GameId(0, aBase);
    entry.Count = aCount;
    entry.IsQuestItem = aQuest;
    return entry;
}

// A character of the guest's own, other than the host's player in every part the record has.
PlayerRecord LydiasCharacter()
{
    PlayerRecord record;
    record.Name = "Lydia";
    record.Level = 12;
    record.Base = std::string("lydia's base\0face", 17);
    record.BaseFlags = 0x03000E36;
    record.FaceTints.Entries.push_back({"SkinTone", 0.5f, 0xFF8080, 1});
    record.Weight = 87.5f;
    record.LevelExperience = 40.f;
    record.Skills[0] = {45.f, 3.f, 80.f, 0};
    record.PerkPoints = 1;
    record.Perks = {{GameId(0, 0xBABE4), 1}};
    record.Spells = {GameId(0, 0x12FCD)};
    record.Values = {{24, 180.f}};
    record.PermanentValues = {{24, 195.f}, {32, 350.f}};
    record.Items.Entries = {Item(0xF, 300)};
    return record;
}

PlayerRecord HostsCharacter()
{
    PlayerRecord record;
    record.Name = "Dovahkiin";
    record.Level = 30;
    record.Base = "the host's base";
    record.Perks = {{GameId(0, 0x79342), 3}};
    return record;
}

// The game's player is that character: its record's parts, its items in its inventory (as the engine keeps them).
void Plays(World& aGame, PlayerRecord aRecord)
{
    FakeEngine& engine = Party::Engine(aGame);
    engine.Actors.at(FakeEngine::kPlayer).Items = aRecord.Items;
    aRecord.Items = {};
    engine.Player = std::move(aRecord);
}

// The player loads a save of its own, playing aRecord: no longer the character it joined as.
void LoadsOwnGame(Party& aParty, World& aGame, PlayerRecord aRecord)
{
    Plays(aGame, std::move(aRecord));
    aParty.As(aGame, [&] { aGame.GetDispatcher().trigger(GameLoadedEvent{}); });
}

CharacterRecords& Records(World& aGame)
{
    return aGame.ctx().at<SaveService>().GetRecords();
}

JoinService& Join(World& aGame)
{
    return aGame.ctx().at<JoinService>();
}

// The character the game plays in the session (JoinService::CharacterId), its record's id.
uint64_t KeyOf(World& aGame)
{
    return aGame.ctx().at<JoinService>().CharacterId();
}

// The character as the record compares, without its place and who it is, its souls and words (party_share_flows.cpp).
PlayerRecord Character(PlayerRecord aRecord)
{
    aRecord.Account.clear();
    aRecord.CharacterId = 0;
    aRecord.LastWorld.clear();
    aRecord.Cell = {};
    aRecord.WorldSpace = {};
    aRecord.Position = {};
    std::erase_if(aRecord.Values, [](const PlayerRecord::Value& acValue) { return acValue.Index == 133; });
    aRecord.Words.clear();
    return aRecord;
}

std::string Describe(const JoinStatus& acStatus)
{
    return std::format("{} {} {}", ToString(acStatus.Current), acStatus.Reason, acStatus.Message);
}

std::string HostEndpoint(World& aHost)
{
    return std::format("127.0.0.1:{}", aHost.GetHostService().GetNetwork()->GetPort());
}

// The friend's game leaves the session and goes back to the main menu: no save loaded, its player the game's default.
void ToMainMenu(Party& aParty, World& aGuest)
{
    if (aGuest.GetTransport().IsConnected())
    {
        aParty.Leave(aGuest);
        aParty.Until([&] { return !aGuest.GetTransport().IsConnected(); }, "the friend's game left the session");
    }
    FakeEngine& engine = Party::Engine(aGuest);
    engine.AtMainMenu = true;
    Plays(aGuest, {});
}

// The player leaves as the session's menu does (SessionService::End): its game returns to the main menu.
void LeavesToMainMenu(Party& aParty, World& aGuest)
{
    FakeEngine& engine = Party::Engine(aGuest);
    aParty.As(aGuest, [&] { aGuest.GetSessionService().End(); });
    aParty.Until([&] { return !aGuest.GetTransport().IsConnected() && engine.AtMainMenu; }, "the friend's game left to the main menu");
    Plays(aGuest, {});
}

// The friend's game joins with the host's world, from wherever it is, until it plays in the session.
void JoinsWithWorld(Party& aParty, World& aHost, World& aGuest, const char* acpStep)
{
    bool started = false;
    aParty.As(aGuest, [&] { started = Join(aGuest).Join(HostEndpoint(aHost)); });
    REQUIRE(started);
    aParty.Until([&] { return aGuest.GetTransport().IsOnline() && !Join(aGuest).IsJoining(); }, acpStep,
                  [&] { return Describe(Join(aGuest).GetStatus()); });
}
// What a player's save keeps of it beside the character (player-save-state.md), one player's apart from another's.
PlayerOwnState OwnState(uint32_t aSpell, int8_t aKey, float aDamage, bool aFirstPerson)
{
    PlayerOwnState state{.Present = true};
    state.FavoriteItems = {{Item(0x12EB7, 1), aKey}};
    // One favorite (a count of 1 << 2, a form id as two varints: aKey stands for the spell), no keys.
    state.Globals[PlayerOwnState::kMagicFavorites] = std::string{'\x04', '\x00', static_cast<char>(aKey), '\x00'};
    state.Damage = {aDamage, 0.f, -5.f};
    state.Effects = {{GameId(0, 0xFB99A), 0, 30.f + aKey, 1440.f}};
    state.Cooldowns = {{GameId(0, aSpell), 400.f}};
    state.Trainings = static_cast<uint32_t>(aKey);
    state.FirstPerson = aFirstPerson;
    return state;
}

// The same own state, its effects and cooldowns allowed the few seconds the host's save aged them by.
bool SameOwn(PlayerOwnState aSeen, const PlayerOwnState& acWanted)
{
    if (aSeen.Effects.size() != acWanted.Effects.size() || aSeen.Cooldowns.size() != acWanted.Cooldowns.size())
        return false;
    for (size_t i = 0; i < aSeen.Effects.size(); ++i)
        if (std::abs(aSeen.Effects[i].Elapsed - acWanted.Effects[i].Elapsed) < 10.f)
            aSeen.Effects[i].Elapsed = acWanted.Effects[i].Elapsed;
    for (size_t i = 0; i < aSeen.Cooldowns.size(); ++i)
        if (std::abs(aSeen.Cooldowns[i].Seconds - acWanted.Cooldowns[i].Seconds) < 10.f)
            aSeen.Cooldowns[i].Seconds = acWanted.Cooldowns[i].Seconds;
    return aSeen == acWanted;
}

// The host's game saves aName now, its file and co-save written.
void HostSaves(Party& aParty, const std::string& acName)
{
    auto& host = Party::Engine(aParty.Host());
    aParty.As(aParty.Host(), [&] { (void)host.SaveNow(acName); });
    aParty.Until([&] { return host.MadeSave.has_value(); }, "the host writes the save and co-save");
    aParty.As(aParty.Host(), [&] { REQUIRE(host.SaveNow(acName).has_value()); });
}
} // namespace

SCENARIO("A guest keeps its own favorites, damage, effects, cooldowns, trainings and view over a host load and a rejoin",
         "[records][load][join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    const PlayerOwnState cHosts = OwnState(0x12FCC, 1, 0.f, true);
    const PlayerOwnState cGuests = OwnState(0x12FCD, 2, -40.f, false);
    hostEngine.Own = cHosts;
    guestEngine.Own = cGuests;
    JoinsWithWorld(party, host, guest, "the guest brings its character into the host's world");
    CHECK(guestEngine.Own == cGuests);

    const auto cKey = KeyOf(guest);
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"FavoritesMenu", false}); });
    party.Until([&] { const auto* cpRecord = Records(host).Find(cKey); return cpRecord && SameOwn(cpRecord->Own, cGuests); },
                "the host keeps the guest's own state for its saves");
    HostSaves(party, "Chosen");
    guestEngine.Own.Damage = {-90.f, 0.f, 0.f};
    party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Chosen")); });
    party.Until([&] { return guestEngine.Loaded.size() == 2 && guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                "the party loads the chosen save and the guest rejoins", {}, nullptr,
                std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
    CHECK(SameOwn(guestEngine.Own, cGuests));
    CHECK(hostEngine.Own == cHosts);

    ToMainMenu(party, guest);
    guestEngine.Own = {};
    JoinsWithWorld(party, host, guest, "the guest joins again from the main menu");
    CHECK(SameOwn(guestEngine.Own, cGuests));
    CHECK(hostEngine.Own == cHosts);
}

// guest_keeps_own_state_on_reload's hands: a load equips no spell its player only selected (Actor::FinishLoadGame
// 37652), so neither does a party load or a rejoin; a spell its hand held is held again, one readied as it leaves too
// (player-save-state.md, "Hands").
SCENARIO("A guest's hands hold after a host load and a rejoin what they held, not a spell a cast only selected",
         "[records][load][join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    constexpr uint32_t kBlessing = 0xFB99A; // the scenario's `player.cast FB99A player left`
    constexpr uint32_t kHealing = 0x12FCD;
    JoinsWithWorld(party, host, guest, "the guest brings its character into the host's world");
    party.As(guest, [&] {
        guestEngine.CastsFromHand(FakeEngine::kPlayer, GameId(0, kBlessing), 0);
        guestEngine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kHealing), 1);
    });
    const auto cHands = [&] {
        return std::array{guestEngine.GetEquippedWeaponFormId(FakeEngine::kPlayer, 0), guestEngine.GetEquippedWeaponFormId(FakeEngine::kPlayer, 1)};
    };
    REQUIRE(cHands() == std::array{0u, kHealing});
    const auto cKey = KeyOf(guest);
    party.Until([&] { const auto* cpRecord = Records(host).Find(cKey);
                      return cpRecord && cpRecord->Items.CurrentMagicEquipment.RightHandSpell == GameId(0, kHealing); },
                "the host keeps the guest's readied spell for its saves");
    // The host's player holds a spell in the hand the guest's holds none in, and a shout the guest has none of: the
    // guest's load of its save takes neither (JoinBridge clears the save's player's magic, then applies the record).
    constexpr uint32_t kUnrelentingForce = 0x13E07;
    party.As(host, [&] {
        hostEngine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kBlessing), 0);
        hostEngine.EquipsShout(FakeEngine::kPlayer, GameId(0, kUnrelentingForce));
    });
    HostSaves(party, "Chosen");
    // Readied after the save: the load rolls it back, in the host's kept record too (its leave for the load sends none).
    constexpr uint32_t kFlames = 0x12FCC;
    party.As(guest, [&] { guestEngine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kFlames), 0); });
    party.Frame();
    party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Chosen")); });
    party.Until([&] { return guestEngine.Loaded.size() == 2 && guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                "the party loads the chosen save and the guest rejoins", {}, nullptr,
                std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
    CHECK(cHands() == std::array{0u, kHealing});
    CHECK_FALSE(guestEngine.ReadPlayer().Items.CurrentMagicEquipment.Shout);
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK_FALSE(Records(host).Find(cKey)->Items.CurrentMagicEquipment.LeftHandSpell);
    CHECK_FALSE(Records(host).Find(cKey)->Items.CurrentMagicEquipment.Shout);

    // Readied as it leaves: the record its leave sends reaches the host (enet_peer_disconnect drops what is queued).
    party.As(guest, [&] { guestEngine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kFlames), 0); });
    REQUIRE(cHands() == std::array{kFlames, kHealing});
    party.Frame(); // the change's event runs on the next update (Runner::Trigger)
    ToMainMenu(party, guest);
    party.Until([&] { return Records(host).Find(cKey)->Items.CurrentMagicEquipment.LeftHandSpell == GameId(0, kFlames); },
                "the host keeps the record the guest's leave sent",
                [&] { return std::format("its left hand {:X}", ::ItemForm(Records(host).Find(cKey)->Items.CurrentMagicEquipment.LeftHandSpell)); });
    JoinsWithWorld(party, host, guest, "the guest joins again from the main menu");
    CHECK(cHands() == std::array{kFlames, kHealing});
}

// A hand holds one object (AIProcess::equippedObject): the spell or the weapon equipped last, and its record says so.
SCENARIO("A hand holds the spell or the weapon equipped last, and the record takes that one", "[records]")
{
    Party party(1, SmokeWorld, false);
    World& guest = party.Guest();
    Plays(guest, LydiasCharacter());
    auto& engine = Party::Engine(guest);
    constexpr uint32_t kHealing = 0x12FCD, kIronSword = 0x12EB7;
    const auto cRight = [&] { return std::pair{engine.GetEquippedWeaponFormId(FakeEngine::kPlayer, 1), ::ItemForm(engine.ReadPlayer().Items.CurrentMagicEquipment.RightHandSpell)}; };
    party.As(guest, [&] {
        engine.Actors.at(FakeEngine::kPlayer).Items.Entries.push_back({.BaseId = GameId(0, kIronSword), .Count = 1});
        engine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kHealing), 1);
    });
    CHECK(cRight() == std::pair{kHealing, kHealing});
    party.As(guest, [&] { engine.Equips(FakeEngine::kPlayer, kIronSword); });
    CHECK(cRight() == std::pair{kIronSword, 0u});
    party.As(guest, [&] { engine.EquipsSpell(FakeEngine::kPlayer, GameId(0, kHealing), 1); });
    CHECK(cRight() == std::pair{kHealing, kHealing});
    // A record's spell, applied over a held sword (SetMagicEquipment's EquipSpell 38896), replaces it too.
    party.As(guest, [&] {
        PlayerRecord record = engine.ReadPlayer();
        engine.Equips(FakeEngine::kPlayer, kIronSword);
        engine.ApplyPlayer(record);
    });
    CHECK(cRight() == std::pair{kHealing, kHealing});

    // A record's hands are what it holds, whatever the save's player held (ApplyItems unequips everything first).
    constexpr uint32_t kHuntingBow = 0x13985;
    const auto cHands = [&] { return std::pair{engine.GetEquippedWeaponFormId(FakeEngine::kPlayer, 0), engine.GetEquippedWeaponFormId(FakeEngine::kPlayer, 1)}; };
    PlayerRecord sword, bow, empty;
    party.As(guest, [&] {
        engine.Actors.at(FakeEngine::kPlayer).Items.Entries.push_back({.BaseId = GameId(0, kHuntingBow), .Count = 1});
        engine.Equips(FakeEngine::kPlayer, kIronSword);
        sword = engine.ReadPlayer();
        engine.Equips(FakeEngine::kPlayer, kHuntingBow);
        bow = engine.ReadPlayer();
        engine.Unequips(FakeEngine::kPlayer, kHuntingBow);
        empty = engine.ReadPlayer();
    });
    REQUIRE(cHands() == std::pair{0u, 0u});
    party.As(guest, [&] { engine.ApplyPlayer(sword); });
    CHECK(cHands() == std::pair{0u, kIronSword});
    party.As(guest, [&] { engine.ApplyPlayer(bow); });
    CHECK(cHands() == std::pair{kHuntingBow, kHuntingBow});
    party.As(guest, [&] { engine.ApplyPlayer(empty); });
    CHECK(cHands() == std::pair{0u, 0u});
}

// quest-rewards-kept-on-rejoin: a permanent reward the host's fragment gave the guest's character stays its own over a
// host-world join; one the host's player took while the guest was away never reaches it.
SCENARIO("A guest keeps its permanent rewards over a rejoin with the host's world and gets none granted while away", "[records][rewards][join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    constexpr int32_t kCarryWeight = 32;
    JoinsWithWorld(party, host, guest, "the guest brings its character into the host's world");
    REQUIRE(guestEngine.RewardStats[kCarryWeight] == 350.f);
    party.Until([&] { return PlayerCopy(hostEngine) != 0; }, "the host has the guest's character");

    const auto cReward = [&](uint32_t aActor, float aAmount) {
        party.As(host, [&] {
            hostEngine.RunScript({.Class = "Actor", .Function = "ModActorValue", .Self = LocalForm{aActor},
                                  .Arguments = {std::string("CarryWeight"), aAmount}},
                                 aActor, true);
        });
    };
    cReward(PlayerCopy(hostEngine), 10.f);
    party.Until([&] { return guestEngine.RewardStats[kCarryWeight] == 360.f; }, "the guest's character takes its reward");
    const auto cKey = KeyOf(guest);
    party.Until([&] {
        const auto* cpRecord = Records(host).Find(cKey);
        return cpRecord && std::ranges::any_of(cpRecord->PermanentValues, [](const PlayerRecord::Value& acValue) { return acValue.Index == kCarryWeight && acValue.Base == 360.f; });
    }, "the host keeps the guest's own permanent total");
    const float cHosts = hostEngine.RewardStats[kCarryWeight];

    ToMainMenu(party, guest);
    cReward(FakeEngine::kPlayer, 3.f);
    party.Until([&] { return hostEngine.RewardStats[kCarryWeight] == cHosts + 3.f; }, "the host's player takes a reward while the guest is away");

    JoinsWithWorld(party, host, guest, "the guest joins again from the main menu");
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(guestEngine.RewardStats[kCarryWeight] == 360.f);
}

SCENARIO("A guest brings and restores its own learned knowledge instead of the host's", "[records][knowledge]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    hostEngine.Knowledge = {.Present = true, .Ingredients = {{GameId(0, 0x77E1C), 8, 7}},
                           .Enchantments = {GameId(0, 0x10FB95)}};
    PlayerKnowledge own{.Present = true, .Ingredients = {{GameId(0, 0x77E1C), 1, 1}},
                        .Enchantments = {GameId(0, 0x10FB96)}};
    SECTION("a character with its own learned effects") {}
    SECTION("a new character that has learned nothing") { own = {.Present = true}; }
    guestEngine.Knowledge = own;
    JoinsWithWorld(party, host, guest, "the guest brings its knowledge into the host's world");
    CHECK(guestEngine.Knowledge == own);
    const auto cKey = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cKey) && Records(host).Find(cKey)->Knowledge == own; },
                "the host keeps the guest's knowledge");
    own.Ingredients = {{GameId(0, 0x77E1C), 5, 2}};
    guestEngine.Knowledge = own;
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"InventoryMenu", false}); });
    party.Until([&] { return Records(host).Find(cKey)->Knowledge == own; }, "the host receives newly learned knowledge");
    ToMainMenu(party, guest);
    guestEngine.Knowledge = {};
    JoinsWithWorld(party, host, guest, "a fresh guest restores its saved knowledge");
    CHECK(guestEngine.Knowledge == own);
    CHECK(hostEngine.Knowledge.Enchantments == std::vector<GameId>{GameId(0, 0x10FB95)});
}

SCENARIO("A character joining again keeps its brewed potions, made again from the record's recipes", "[records][potions]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& guestEngine = Party::Engine(guest);
    JoinsWithWorld(party, host, guest, "the guest joins with the host's world");
    const Recipe cFortify{false, {{25.f, 0, 60, 30.f, GameId(0, 0x3EAF3)}}};
    party.As(guest, [&] {
        guestEngine.PlayerBrews(cFortify, 2);
        guest.GetDispatcher().trigger(MenuEvent{"InventoryMenu", false});
    });
    const auto cKey = KeyOf(guest);
    party.Until([&] { const auto* cpRecord = Records(host).Find(cKey); return cpRecord && cpRecord->Recipes == std::vector{cFortify}; },
                "the host keeps the guest's record with its potion's recipe");

    // Back at the main menu, its game's created forms are gone (a save's load replaces them).
    ToMainMenu(party, guest);
    guestEngine.Brewed.clear();
    JoinsWithWorld(party, host, guest, "the guest joins again from the main menu");
    uint32_t made = 0;
    party.As(guest, [&] { made = ItemForm(cFortify.Id()); });
    CHECK(made != 0);
    CHECK(guestEngine.Brewed.at(made) == cFortify);
    int32_t carried = 0;
    for (const auto& cEntry : guestEngine.Actors.at(FakeEngine::kPlayer).Items.Entries)
        if (cEntry.BaseId == cFortify.Id())
            carried += cEntry.Count;
    CHECK(carried == 2);
}

SCENARIO("A guest's character reaches the host's save, and loading that save brings it back", "[records]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    party.Join(guest);
    const uint64_t cKey = KeyOf(guest);

    party.Until([&] { return Records(host).Find(cKey) != nullptr; }, "the host's game keeps the guest's character from its joining");
    THEN("it is the guest's character, under its key, and the host's own player has no record")
    {
        CHECK(Character(*Records(host).Find(cKey)) == Character(LydiasCharacter()));
        CHECK(Records(host).All().size() == 1);
    }

    WHEN("the guest's character changes, then the host saves")
    {
        Party::Engine(guest).Player.Level = 13;
        party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"StatsMenu", false}); });
        party.Until([&] { return Records(host).Find(cKey)->Level == 13; }, "the host's game has the guest's new level");

        // The guest walks off; the host's copy of it follows.
        auto& guestPlayer = Party::Engine(guest).Actors.at(FakeEngine::kPlayer);
        guestPlayer.Position[0] += 500.f;
        party.Until(
            [&] {
                for (const uint32_t cCopy : Party::Engine(host).CopiesOf())
                    if (std::abs(Party::Engine(host).Actors.at(cCopy).Position[0] - guestPlayer.Position[0]) < 1.f)
                        return true;
                return false;
            },
            "the host's copy of the guest walks with it");

        std::optional<IJoinBridge::SaveFiles> save;
        party.As(host, [&] { (void)Party::Engine(host).SaveNow("Save1"); });
        party.Frame();
        party.As(host, [&] { save = Party::Engine(host).SaveNow("Save1"); });
        REQUIRE(save);
        THEN("the save's co-save holds the guest's character at the place of the host's copy of it")
        {
            CharacterRecords saved;
            REQUIRE(saved.Decode(save->CoSave, CharacterRecords::kVersion));
            REQUIRE(saved.Find(cKey));
            CHECK(saved.Find(cKey)->Level == 13);
            CHECK(std::abs(saved.Find(cKey)->Position[0] - guestPlayer.Position[0]) < 1.f);
        }

        AND_WHEN("the host's game loads it again later")
        {
            party.As(host, [&] {
                Records(host).Clear();
                host.ctx().at<SaveService>().ReadCoSave(save->CoSave, CharacterRecords::kVersion);
            });
            THEN("the guest's character is back") CHECK(Records(host).Find(cKey)->Level == 13);
        }
    }

    WHEN("the guest picks up gold (our AddInventoryItem hook raises it)")
    {
        party.As(guest, [&] { Party::Engine(guest).GetsItem(FakeEngine::kPlayer, 0xF, 123); });
        const auto gold = [&](const PlayerRecord& acRecord) {
            int32_t count = 0;
            for (const auto& cEntry : acRecord.Items.Entries)
                if (cEntry.BaseId == GameId(0, 0xF))
                    count += cEntry.Count;
            return count;
        };
        // Its own gold: the 300 it brought and the 123.
        party.Until([&] { return gold(*Records(host).Find(cKey)) == 423; }, "the host's record of the guest has its gold");
    }

    WHEN("a game sends a record of another player's character")
    {
        PlayerRecordRequest request;
        request.Record = LydiasCharacter();
        request.Record.Account = "steam:76561198000000099";
        request.Record.CharacterId = 99;
        party.As(guest, [&] { guest.GetTransport().Send(request); });
        party.Frame();
        party.Frame();
        THEN("the host's game keeps nothing of it") CHECK(Records(host).Find(99) == nullptr);
    }
}

SCENARIO("A friend brings its character from a game of its own into the host's world, then joins from the main menu as it", "[join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    PlayerRecord own = LydiasCharacter();
    own.Items.Entries.push_back(Item(0x999A, 1, true)); // a quest item of its own world
    Plays(guest, own);

    bool refusedSave = false;
    party.As(guest, [&] { REQUIRE(Join(guest).Join(HostEndpoint(host))); });
    party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kReceivingWorld; },
                "the host's gate lets the friend's game in; the host's save is on its way",
                [&] { return Describe(Join(guest).GetStatus()); });
    party.As(guest, [&] { refusedSave = !Party::Engine(guest).PlayerSaves("Quicksave0"); });
    THEN("the friend's game cannot save while it joins") CHECK(refusedSave);

    party.Until([&] { return guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); }, "the friend's game loads the host's save and joins",
                [&] { return Describe(Join(guest).GetStatus()); });
    party.Until([&] { return Party::Engine(guest).CountOf(FakeEngine::kPlayer, 0xF) == 300; }, "it keeps the gold it brought");
    THEN("its game loaded the host's save once, and its player is the character it brought, where the save put it, "
         "without its own world's quest items, carrying its own gold")
    {
        CHECK(Party::Engine(guest).Loaded == std::vector<std::string>{JoinService::kJoinSave});
        CHECK(Party::Engine(host).Saves == std::vector<std::string>{JoinService::kTransferSave});
        CHECK(Character(Party::Engine(guest).ReadPlayer()) == Character(LydiasCharacter()));
        CHECK(Party::Engine(guest).Actors.at(FakeEngine::kPlayer).Cell == Party::Engine(host).Actors.at(FakeEngine::kPlayer).Cell);
        CHECK(Join(guest).GetStatus().Current == JoinStatus::State::kJoined);
    }
    party.Agree("each game has the other's player");
    const uint64_t cKey = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cKey) != nullptr; }, "the host's game keeps the character it brought");

    WHEN("its character levels up while it plays, then it leaves and joins again from the main menu")
    {
        Party::Engine(guest).Player.Level = 13;
        party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"LevelUp Menu", false}); });
        party.Until([&] { return Records(host).Find(cKey)->Level == 13; }, "the host's game has the friend's new level");
        ToMainMenu(party, guest);
        JoinsWithWorld(party, host, guest, "the friend's game joins from the main menu");
        THEN("it plays the character the host's save keeps, at its new level, with its own gold")
        {
            PlayerRecord expected = LydiasCharacter();
            expected.Level = 13;
            CHECK(Character(Party::Engine(guest).ReadPlayer()) == Character(expected));
        }
    }

    WHEN("it leaves and joins again from the game it still plays")
    {
        party.Leave(guest);
        party.Until([&] { return !guest.GetTransport().IsConnected(); }, "the friend's game left the session");
        JoinsWithWorld(party, host, guest, "the friend's game joins again from where it is");
        THEN("it is still Lydia, one character in the host's save")
        {
            CHECK(KeyOf(guest) == cKey);
            CHECK(Party::Engine(guest).ReadPlayer().Name == "Lydia");
            CHECK(Records(host).All().size() == 1);
        }
    }

    WHEN("it joins again from a game of its own with another character")
    {
        party.Leave(guest);
        party.Until([&] { return !guest.GetTransport().IsConnected(); }, "the friend's game left the session");
        PlayerRecord other = HostsCharacter();
        other.Name = "Uthgerd";
        LoadsOwnGame(party, guest, other);
        JoinsWithWorld(party, host, guest, "the friend's game joins from another game of its own");
        THEN("it plays that game's character, a new one beside Lydia in the host's save")
        {
            CHECK(Party::Engine(guest).ReadPlayer().Name == "Uthgerd");
            CHECK(KeyOf(guest) != cKey);
            party.Until([&] { return Records(host).All().size() == 2; }, "the host's game keeps both characters");
        }
    }
}

SCENARIO("A character joining another host carries that host's party items and its own gold, none of the world's it brought",
         "[join][party-items]")
{
    constexpr uint32_t kSword = 0x00012EB7;  // the host's party's, a quest alias holding it
    constexpr uint32_t kHelmet = 0x00012E4D; // the host's own, worn
    constexpr uint32_t kDagger = 0x0001397E; // the friend's own
    constexpr uint32_t kBreezehome = 0x00093B08;
    constexpr uint32_t kOtherKey = 0x0002B3A0;
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    for (FakeEngine* pEngine : {&hostEngine, &guestEngine})
    {
        pEngine->FormNames[kSword] = "Iron Sword";
        pEngine->ItemForms[kBreezehome].Type = PartyItems::cKeyFormType;
        pEngine->ItemForms[kOtherKey].Type = PartyItems::cKeyFormType;
    }
    PlayerRecord hosts = HostsCharacter();
    Inventory::Entry helmet = Item(kHelmet, 1);
    helmet.ExtraWorn = true;
    hosts.Items.Entries = {Item(0xF, 50), helmet};
    Plays(host, hosts);
    party.As(host, [&] { hostEngine.AliasCreatesIn(FakeEngine::kPlayer, kSword, {0x39645, 30, true}); });
    party.Until([&] { return hostEngine.CountOf(FakeEngine::kPlayer, kSword) == 1; }, "the host's party has the sword");

    // The friend's character comes from another party: its party key, a plain key it found there, its own dagger.
    PlayerRecord lydia = LydiasCharacter();
    Inventory::Entry stale = Item(kBreezehome, 1);
    stale.ExtraName = "[Q] Key to Breezehome";
    lydia.Items.Entries.push_back(stale);
    lydia.Items.Entries.push_back(Item(kOtherKey, 1));
    lydia.Items.Entries.push_back(Item(kDagger, 1));
    Plays(guest, lydia);
    JoinsWithWorld(party, host, guest, "the friend joins with the host's world");

    THEN("it carries the host's party's sword, its own gold and dagger, no key it brought and nothing of the host's own")
    {
        party.Until([&] { return guestEngine.CountOf(FakeEngine::kPlayer, kSword) == 1; }, "the friend carries the party's sword");
        CHECK(guestEngine.EntriesOf(FakeEngine::kPlayer, kSword).front().ExtraName == "[Q] Iron Sword");
        CHECK(guestEngine.CountOf(FakeEngine::kPlayer, 0xF) == 300);
        CHECK(guestEngine.CountOf(FakeEngine::kPlayer, kDagger) == 1);
        CHECK(guestEngine.CountOf(FakeEngine::kPlayer, kBreezehome) == 0);
        CHECK(guestEngine.CountOf(FakeEngine::kPlayer, kOtherKey) == 0);
        CHECK(guestEngine.CountOf(FakeEngine::kPlayer, kHelmet) == 0);
        party.Until([&] { const auto* cpRecord = Records(host).Find(KeyOf(guest)); return cpRecord != nullptr; }, "the host keeps its record");
        CHECK(std::ranges::none_of(Records(host).Find(KeyOf(guest))->Items.Entries,
                                   [](const Inventory::Entry& acEntry) { return PartyItems::IsParty(acEntry) || acEntry.BaseId.BaseId == kOtherKey; }));
    }
    THEN("joining again it wears the party's sword in its left hand, not a plain sword of its own of that kind")
    {
        party.Until([&] { return guestEngine.CountOf(FakeEngine::kPlayer, kSword) == 1; }, "the friend carries the party's sword");
        auto& items = guestEngine.Actors.at(FakeEngine::kPlayer).Items.Entries;
        std::ranges::find(items, std::string("[Q] Iron Sword"), &Inventory::Entry::ExtraName)->ExtraWornLeft = true;
        items.push_back(Item(kSword, 1));
        guestEngine.Player.Level = 13;
        party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"LevelUp Menu", false}); });
        party.Until([&] { const auto* cpRecord = Records(host).Find(KeyOf(guest)); return cpRecord && cpRecord->Level == 13; }, "the host keeps it");
        ToMainMenu(party, guest);
        JoinsWithWorld(party, host, guest, "the friend joins again");
        const auto cSwords = guestEngine.EntriesOf(FakeEngine::kPlayer, kSword);
        REQUIRE(cSwords.size() == 2);
        for (const auto& cSword : cSwords)
        {
            CHECK(cSword.ExtraWornLeft == (cSword.ExtraName == "[Q] Iron Sword"));
            CHECK_FALSE(cSword.ExtraWorn);
        }
    }
}

SCENARIO("A friend picks which of its characters joins: one the host's save keeps, the game's own, a new one", "[join][pick]")
{
    using enum CharacterOption::Kind;
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    auto& guestEngine = Party::Engine(guest);
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "the friend brings Lydia into the host's world");
    const uint64_t cLydia = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cLydia) != nullptr; }, "the host's game keeps Lydia");

    // The friend's join panel lists aWanted, then it picks row aRow and plays in the session.
    const auto picks = [&](const std::vector<std::pair<CharacterOption::Kind, std::string>>& acWanted, size_t aRow, const char* acpStep) {
        party.As(guest, [&] { REQUIRE(Join(guest).Join(HostEndpoint(host), true)); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kChoosingCharacter; },
                    "the host's gate answers with the friend's characters; the picker shows", [&] { return Describe(Join(guest).GetStatus()); });
        std::vector<std::pair<CharacterOption::Kind, std::string>> shown;
        for (const auto& cOption : Join(guest).GetStatus().Options)
            shown.emplace_back(cOption.Type, cOption.Name);
        CHECK(shown == acWanted);
        CHECK_FALSE(guest.GetTransport().IsConnected());
        party.As(guest, [&] { REQUIRE(Join(guest).Choose(aRow)); });
        party.Until([&] { return guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); }, acpStep,
                    [&] { return Describe(Join(guest).GetStatus()); });
    };
    const auto leaves = [&] {
        party.Leave(guest);
        party.Until([&] { return !guest.GetTransport().IsConnected(); }, "the friend's game left the session");
    };

    // In a game of its own as Mjoll: Lydia, or Mjoll.
    leaves();
    PlayerRecord mjoll = HostsCharacter();
    mjoll.Name = "Mjoll";
    mjoll.Level = 3;
    LoadsOwnGame(party, guest, mjoll);
    // Steam hosts a loaded world of the player's own (SteamService): its own session connects to itself, then steps down.
    party.As(guest, [&] { REQUIRE(guest.GetHostService().StartHosting(0)); });
    party.Until([&] { return guest.GetTransport().IsOnline(); }, "the friend's own world hosts alone");
    party.As(guest, [&] { guest.GetHostService().StopHosting(); });
    party.Until([&] { return !guest.GetTransport().IsConnected(); }, "its own session steps down for the join");
    picks({{kKept, "Lydia"}, {kBring, "Mjoll"}}, 1, "the friend joins as Mjoll, the character it plays");
    const uint64_t cMjoll = KeyOf(guest);
    THEN("it plays Mjoll, and the host's save keeps her beside Lydia")
    {
        CHECK(guestEngine.ReadPlayer().Name == "Mjoll");
        party.Until([&] { return Records(host).Find(cMjoll) != nullptr; }, "the host keeps Mjoll as the friend's second character");
        CHECK(Records(host).Find(cLydia)->Name == "Lydia");
    }

    // At the main menu: its characters, the last played first, or a new one.
    party.Until([&] { return Records(host).Find(cMjoll) != nullptr; }, "the host keeps Mjoll");
    ToMainMenu(party, guest);
    guestEngine.Loaded.clear();

    WHEN("it picks Lydia")
    {
        picks({{kKept, "Mjoll"}, {kKept, "Lydia"}, {kNew, ""}}, 1, "the friend joins as Lydia");
        THEN("it plays Lydia") CHECK(guestEngine.ReadPlayer().Name == "Lydia");
        CHECK(KeyOf(guest) == cLydia);
    }
    WHEN("it makes a new character, its join fails, and it joins again")
    {
        const std::string cEndpoint = HostEndpoint(host);
        party.As(guest, [&] { REQUIRE(Join(guest).Join(cEndpoint, true)); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kChoosingCharacter; }, "the picker shows");
        party.As(guest, [&] { REQUIRE(Join(guest).Choose(2)); });
        party.Until([&] { return Join(guest).IsCreatingCharacter(); }, "the creator opens");
        PlayerRecord rinara = HostsCharacter();
        rinara.Name = "Rinara";
        guestEngine.AtMainMenu = false;
        Plays(guest, rinara);
        guestEngine.CreationPhase = IJoinBridge::Creation::kComplete;
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kReceivingWorld; }, "Rinara passes the host's gate");
        party.As(host, [&] { host.GetHostService().StopHosting(); });
        party.Until([&] { return !Join(guest).IsJoining(); }, "the interrupted transfer fails");
        party.As(host, [&] { REQUIRE(host.GetHostService().StartHosting(static_cast<uint16_t>(std::stoi(cEndpoint.substr(cEndpoint.find(':') + 1))))); });
        Plays(guest, LydiasCharacter()); // whatever the failed load left: the made character is kept aside
        picks({{kKept, "Mjoll"}, {kKept, "Lydia"}, {kBring, "Rinara"}}, 2, "the friend joins again with the character it made");
        THEN("it plays Rinara as its third character, its first one kept as it was")
        {
            CHECK(guestEngine.ReadPlayer().Name == "Rinara");
            party.Until([&] { return Records(host).All().size() == 3; }, "the host keeps Rinara too");
            CHECK(Records(host).Find(cLydia)->Name == "Lydia");
        }
    }
    WHEN("it backs out of the picker")
    {
        party.As(guest, [&] { REQUIRE(Join(guest).Join(HostEndpoint(host), true)); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kChoosingCharacter; }, "the picker shows");
        party.As(guest, [&] { Join(guest).Decline(); });
        THEN("the join is over, nothing loaded")
        {
            CHECK_FALSE(Join(guest).IsJoining());
            CHECK(Join(guest).GetStatus().Current == JoinStatus::State::kIdle);
            CHECK_FALSE(guest.GetTransport().IsConnected());
            CHECK(guestEngine.Loaded.empty());
        }
    }
}

SCENARIO("A character that played with another host since comes back with that progress", "[join][pick][travel]")
{
    Party party(2, SmokeWorld, false);
    World& hostA = party.Host();
    World& guest = party.Guest(0);
    World& hostB = party.Guest(1); // another friend's game, hosting a world of its own
    auto& guestEngine = Party::Engine(guest);
    Plays(hostA, HostsCharacter());
    Plays(guest, LydiasCharacter());
    Party::Engine(hostB).IsGuest = false;
    party.As(hostB, [&] {
        const uint16_t cPort = static_cast<uint16_t>(hostA.GetHostService().GetNetwork()->GetPort() + 1);
        REQUIRE(hostB.GetHostService().StartHosting(cPort));
        hostB.GetTransport().ConnectLocal(*hostB.GetHostService().GetNetwork());
    });
    party.Until([&] { return hostB.GetTransport().IsOnline(); }, "the other friend's game hosts");

    JoinsWithWorld(party, hostA, guest, "Lydia joins host A's world");
    const uint64_t cLydia = KeyOf(guest);
    party.Until([&] { return Records(hostA).Find(cLydia) != nullptr; }, "host A keeps Lydia at level 12");

    ToMainMenu(party, guest);
    JoinsWithWorld(party, hostB, guest, "Lydia joins host B's world from the main menu");
    CHECK(KeyOf(guest) == cLydia);
    CHECK(guestEngine.ReadPlayer().Level == 12);
    guestEngine.Player.Level = 20;
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"LevelUp Menu", false}); });
    party.Until([&] { return Records(hostB).Find(cLydia) && Records(hostB).Find(cLydia)->Level == 20; }, "host B keeps Lydia at level 20");

    ToMainMenu(party, guest);
    JoinsWithWorld(party, hostA, guest, "Lydia comes back to host A");
    THEN("she has what she gained with host B, not host A's older copy")
    {
        CHECK(KeyOf(guest) == cLydia);
        CHECK(guestEngine.ReadPlayer().Level == 20);
        party.Until([&] { return Records(hostA).Find(cLydia)->Level == 20; }, "host A keeps her new level");
    }
}

SCENARIO("A host's load rolls a character back: it rejoins as the loaded save keeps it", "[join][pick][load]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "Lydia joins at level 12");
    const uint64_t cLydia = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cLydia) != nullptr; }, "the host keeps Lydia");
    HostSaves(party, "Older");
    guestEngine.Player.Level = 15;
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"LevelUp Menu", false}); });
    party.Until([&] { return Records(host).Find(cLydia)->Level == 15; }, "the host keeps Lydia at level 15");

    ToMainMenu(party, guest);
    party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Older")); });
    party.Until([&] { return Records(host).Find(cLydia) && Records(host).Find(cLydia)->Level == 12; }, "the host loads the older save");
    JoinsWithWorld(party, host, guest, "Lydia joins again from the main menu");
    THEN("she is as the loaded save keeps her, one timeline with the host's world")
    {
        CHECK(KeyOf(guest) == cLydia);
        CHECK(guestEngine.ReadPlayer().Level == 12);
    }
}

// The duo's guest-swaps-armor-after-join: the pick connected again on the one enet peer it had just reset, and the
// host's disconnect of the asking connection ended the new one (re/systems/enet-peers.md).
SCENARIO("A friend's pick joins on a new connection while the host still ends the one that asked", "[join][pick][rejoin]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "Lydia joins");
    const uint64_t cLydia = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cLydia) != nullptr; }, "the host keeps Lydia");
    LeavesToMainMenu(party, guest);

    JoinsWithWorld(party, host, guest, "Lydia joins again, picked while the host closes the connection that asked");
    THEN("she plays in the session") CHECK(KeyOf(guest) == cLydia);
}

// A connect given up before the host answered: enet resets its peer at once, so nothing of it may stay "left" and
// swallow the next connection's events on that peer (re/systems/enet-peers.md).
SCENARIO("A join right after a connect given up before the host answered is its own", "[join][rejoin]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    party.As(guest, [&] {
        REQUIRE(guest.GetTransport().Connect(HostEndpoint(host)));
        guest.GetTransport().Close();
    });
    JoinsWithWorld(party, host, guest, "Lydia joins at once on a new connection");
    THEN("she plays in the session") CHECK(guest.GetTransport().IsOnline());
}

// The same duo flows' failure came 20 s late: the left session's end still held (SessionService::IsEnding, cleared
// only by an accepted join), so the join ignored its connection's end until its own timeout.
SCENARIO("A join after leaving through the session's end fails at once when its connection ends", "[join][rejoin]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "Lydia joins");
    LeavesToMainMenu(party, guest);
    const std::string cEndpoint = HostEndpoint(host);
    party.As(host, [&] { host.GetHostService().StopHosting(); });

    party.As(guest, [&] { REQUIRE(Join(guest).Join(cEndpoint)); });
    party.Run(2000.0);
    THEN("the join gives up as the connection fails, not at its deadline")
    {
        CHECK_FALSE(Join(guest).IsJoining());
        CHECK(Join(guest).GetStatus().Reason == "unreachable");
    }
}

SCENARIO("A guest joining in the world keeps, on its own copy, the host's world it played in", "[join][travel]")
{
    Party party(1, SmokeWorld);
    World& host = party.Host();
    World& guest = party.Guest();
    auto& guestEngine = Party::Engine(guest);
    guestEngine.Player.Level = 13;
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"LevelUp Menu", false}); });
    party.Until([&] { return !guestEngine.CharacterFiles.empty(); }, "the guest writes its own copy");
    const auto cCopy = CharacterRecords::DecodeOne(guestEngine.CharacterFiles.front().second);
    REQUIRE(cCopy);
    CHECK(cCopy->LastWorld == Join(host).WorldId());
}

SCENARIO("A character joining again keeps its own souls and the words it unlocked; the party's words come with the host's save",
         "[join][dragonborn]")
{
    constexpr uint32_t kFus = 0x13E22;
    constexpr uint32_t kRo = 0x13E23;
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    FakeEngine& hostEngine = Party::Engine(host);
    FakeEngine& guestEngine = Party::Engine(guest);
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "the friend's game joins with the host's world");
    const uint64_t cKey = KeyOf(guest);

    // A word from the host's script, a dragon's soul for both; the friend spends its own on the word.
    party.As(host, [&] { hostEngine.TeachesWord(kFus); });
    party.As(host, [&] { hostEngine.ModifiesSouls(FakeEngine::kPlayer, 1.f, FakeEngine::kPlayer); });
    party.Until([&] { return guestEngine.WordsKnown.contains(kFus) && guestEngine.Souls[FakeEngine::kPlayer] == 1.f; },
                "the friend's player learns the word and gains the soul");
    party.As(guest, [&] {
        guestEngine.SpendsSoul(kFus);
        guest.GetDispatcher().trigger(MenuEvent{"MagicMenu", false});
    });
    party.Until([&] { const auto* cpRecord = Records(host).Find(cKey); return cpRecord && !cpRecord->Words.empty(); },
                "the host's game keeps the friend's unlocked word");

    WHEN("the host's script teaches another word while the friend is away, and the friend joins again from the main menu")
    {
        ToMainMenu(party, guest);
        party.As(host, [&] { hostEngine.TeachesWord(kRo); });
        JoinsWithWorld(party, host, guest, "the friend's game joins again from the main menu");
        THEN("the friend's player knows both words, has Fus unlocked and no soul; the host's player keeps its own")
        {
            CHECK(guestEngine.WordsKnown.contains(kFus));
            CHECK(guestEngine.WordsKnown.contains(kRo));
            CHECK(guestEngine.WordsUnlocked.contains(kFus));
            CHECK(guestEngine.Souls[FakeEngine::kPlayer] == 0.f);
            CHECK(hostEngine.Souls[FakeEngine::kPlayer] == 1.f);
            CHECK(!hostEngine.WordsUnlocked.contains(kFus));
            CHECK(guestEngine.SoulsAbsorbedShown == 1); // the dragon's, not the join's
        }
    }

    WHEN("the host spends a soul while the friend is away")
    {
        ToMainMenu(party, guest);
        party.As(host, [&] {
            hostEngine.TeachesWord(kRo);
            hostEngine.SpendsSoul(kRo);
        });
        REQUIRE(hostEngine.WordsUnlocked.contains(kRo));
        JoinsWithWorld(party, host, guest, "the friend joins without inheriting the host's purchased unlock");
        CHECK(guestEngine.WordsKnown.contains(kRo));
        CHECK(guestEngine.WordsUnlocked.contains(kFus));
        CHECK_FALSE(guestEngine.WordsUnlocked.contains(kRo));
        CHECK(hostEngine.WordsUnlocked.contains(kRo));
        CHECK(guestEngine.Souls[FakeEngine::kPlayer] == 0.f);
    }
}

SCENARIO("A returning character gets story spells granted and removed while it was away", "[join][dragonborn][story-spells]")
{
    constexpr uint32_t kBeastForm = 0x92C48;
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "the friend joins with its own character");
    party.Until([&] { return Records(host).Find(KeyOf(guest)) != nullptr; }, "the host keeps the friend's character");
    ToMainMenu(party, guest);
    party.As(host, [&] { hostEngine.AddsSpell(FakeEngine::kPlayer, kBeastForm, true); });
    party.Frame();
    JoinsWithWorld(party, host, guest, "the friend returns after the story gave Beast Form");
    CHECK(guestEngine.AddedSpells[FakeEngine::kPlayer].contains(kBeastForm));
    CHECK(guestEngine.ReadPlayer().Spells == std::vector<GameId>{GameId(0, 0x12FCD), GameId(0, kBeastForm)});
    ToMainMenu(party, guest);
    party.As(host, [&] { hostEngine.AddsSpell(FakeEngine::kPlayer, kBeastForm, false); });
    party.Frame();
    JoinsWithWorld(party, host, guest, "the friend returns after the story removed Beast Form");
    CHECK_FALSE(guestEngine.AddedSpells[FakeEngine::kPlayer].contains(kBeastForm));
    CHECK(guestEngine.ReadPlayer().Spells == LydiasCharacter().Spells);
}

TEST_CASE("Story spell state survives the co-save and older character-only saves still load", "[records][story-spells]")
{
    CharacterRecords records;
    records.SetStorySpell(GameId(0, 0x92C48), true);
    records.SetStorySpell(GameId(0, 0x12FCD), false);
    CharacterRecords loaded;
    REQUIRE(loaded.Decode(records.Encode(), CharacterRecords::kVersion));
    auto character = LydiasCharacter();
    loaded.ApplyStorySpells(character);
    CHECK(character.Spells == std::vector<GameId>{GameId(0, 0x92C48)});
    CHECK(character.Skills == LydiasCharacter().Skills);
    CHECK(character.Perks == LydiasCharacter().Perks);
    REQUIRE(loaded.Decode(std::string(1, '\0'), CharacterRecords::kVersion));
    character = LydiasCharacter();
    loaded.ApplyStorySpells(character);
    CHECK(character == LydiasCharacter());
    const std::string truncated("\0\1", 2); // no records, one spell, no spell bytes
    CHECK_FALSE(loaded.Decode(truncated, CharacterRecords::kVersion));
    character = LydiasCharacter();
    loaded.ApplyStorySpells(character);
    CHECK(character == LydiasCharacter());
    const auto cEncoded = records.Encode();
    for (size_t size = 2; size < cEncoded.size(); ++size)
    {
        INFO("truncated to " << size << " of " << cEncoded.size() << " bytes");
        CHECK_FALSE(loaded.Decode(std::string_view(cEncoded).substr(0, size), CharacterRecords::kVersion));
        character = LydiasCharacter();
        loaded.ApplyStorySpells(character);
        CHECK(character == LydiasCharacter());
    }
    CHECK_FALSE(loaded.Decode(std::string("\0\x80", 2), CharacterRecords::kVersion));
}

SCENARIO("A join that cannot finish says why", "[join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();

    WHEN("nothing listens at the address")
    {
        party.As(guest, [&] { Join(guest).Join("127.0.0.1:9"); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kRefused; }, "the friend's game gives up");
        CHECK(Join(guest).GetStatus().Reason == "unreachable");
        CHECK(!Join(guest).IsJoining());
    }

    WHEN("the bundled creation data is unavailable to an unknown friend at the main menu")
    {
        ToMainMenu(party, guest);
        Party::Engine(guest).CreationAvailable = false;
        party.As(guest, [&] { Join(guest).Join(HostEndpoint(host)); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kRefused; }, "the friend's game is refused",
                    [&] { return Describe(Join(guest).GetStatus()); });
        CHECK(Join(guest).GetStatus().Reason == "creation_unavailable");
        CHECK(Party::Engine(guest).Loaded.empty());
        CHECK(Party::Engine(host).Saves.empty());
    }

    WHEN("the host stops hosting while its save is on its way")
    {
        Party::Engine(host).RefusesSaves = true; // the transfer waits for the host's game to save
        party.As(guest, [&] { Join(guest).Join(HostEndpoint(host)); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kReceivingWorld; }, "the gate passes");
        party.As(host, [&] { host.GetHostService().StopHosting(); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kRefused; }, "the friend's game gives up",
                    [&] { return Describe(Join(guest).GetStatus()); });
        CHECK(Join(guest).GetStatus().Reason == "lost_connection");
        THEN("its game can save again") CHECK(guest.ctx().at<SaveService>().MaySave());
    }
}

SCENARIO("A brought character lands beside the host after checked placement", "[join][join-placement]")
{
    Party party(1, SmokeWorld, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    auto& engine = Party::Engine(guest);
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    SECTION("there is room immediately")
    {
        JoinsWithWorld(party, host, guest, "the guest brings its character into the host's world");
    }
    SECTION("joining waits until checked placement finds room")
    {
        engine.PlacementClear = false;
        party.As(guest, [&] { REQUIRE(Join(guest).Join(HostEndpoint(host))); });
        party.Until([&] { return engine.PlacementChecks > 0; }, "the loaded world's first checked placement");
        CHECK_FALSE(guest.GetTransport().IsOnline());
        CHECK(Join(guest).GetStatus().Current == JoinStatus::State::kCreatingCharacter);
        engine.PlacementClear = true;
        party.Until([&] { return guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                    "joining finishes after a clear spot is found");
    }
    const auto& cHost = Party::Engine(host).Actors.at(FakeEngine::kPlayer);
    const auto& cGuest = engine.Actors.at(FakeEngine::kPlayer);
    CHECK(std::hypot(cHost.Position[0] - cGuest.Position[0], cHost.Position[1] - cGuest.Position[1]) >= 100.f);
    CHECK(engine.PlacementChecks > 0);
}

SCENARIO("A guest that leaves and joins again arrives where it left, never on the host's spot", "[join][join-placement]")
{
    Party party(1, SmokeWorld, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    JoinsWithWorld(party, host, guest, "the guest brings its character into the host's world");
    const auto cKey = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cKey) != nullptr; }, "the host's game keeps the guest's character");
    const auto& cHost = Party::Engine(host).Actors.at(FakeEngine::kPlayer);
    const auto cApart = [&] {
        const auto& cGuest = Party::Engine(guest).Actors.at(FakeEngine::kPlayer);
        return std::hypot(cHost.Position[0] - cGuest.Position[0], cHost.Position[1] - cGuest.Position[1]);
    };

    WHEN("it walks off, quits to the main menu and joins again (the host saves for it after it left)")
    {
        auto& walker = Party::Engine(guest).Actors.at(FakeEngine::kPlayer);
        walker.Position[0] += 500.f;
        const float cLeftAt = walker.Position[0];
        party.Until(
            [&] {
                for (const uint32_t cCopy : Party::Engine(host).CopiesOf())
                    if (std::abs(Party::Engine(host).Actors.at(cCopy).Position[0] - cLeftAt) < 1.f)
                        return true;
                return false;
            },
            "the host's copy of the guest walks with it");
        // Its record changing after the save it was placed at must not lose its place (a record carries none).
        Party::Engine(guest).Player.Level = 14;
        party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"StatsMenu", false}); });
        party.Until([&] { return Records(host).Find(cKey)->Level == 14; }, "the host has the guest's new level");
        ToMainMenu(party, guest);
        party.Until([&] { return host.GetSessionService().GetPlayers().empty(); }, "the host's game drops the guest that left");
        CHECK(Records(host).Find(cKey)->Position[0] == Approx(cLeftAt));
        JoinsWithWorld(party, host, guest, "the guest joins again as its kept character");
        THEN("it stands where it left")
        CHECK(std::abs(Party::Engine(guest).Actors.at(FakeEngine::kPlayer).Position[0] - cLeftAt) < 1.f);
    }

    WHEN("the host's save keeps its character without a place")
    {
        ToMainMenu(party, guest);
        PlayerRecord placeless = *Records(host).Find(cKey);
        party.As(host, [&] {
            Records(host).Remove(cKey);
            placeless.Cell = {};
            placeless.WorldSpace = {};
            placeless.Position = {};
            Records(host).Put(placeless);
        });
        JoinsWithWorld(party, host, guest, "the guest joins again as its kept character");
        THEN("checked placement puts it beside the host, not on the host's spot") CHECK(cApart() >= 100.f);
    }
}

SCENARIO("An unknown friend creates a character as part of its original join", "[join][creation]")
{
    Party party(1, SmokeWorld, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    auto& engine = Party::Engine(guest);
    ToMainMenu(party, guest);
    const auto endpoint = HostEndpoint(host);
    party.As(guest, [&] { REQUIRE(Join(guest).Join(endpoint)); });
    party.Until([&] { return Join(guest).IsCreatingCharacter(); }, "the host asks the unknown friend to create a character");
    CHECK(Join(guest).GetStatus().Current == JoinStatus::State::kCreatingCharacter);
    CHECK(engine.CreationRequests == 1);
    CHECK(engine.Loaded.empty());
    CHECK(Party::Engine(host).Saves.empty());
    CHECK_FALSE(guest.IsHosting());
    party.As(guest, [&] {
        CHECK_FALSE(Join(guest).Join(endpoint));
        AuthenticationResponse duplicate;
        duplicate.Type = AuthenticationResponse::ResponseType::kNoCharacter;
        guest.GetDispatcher().trigger(duplicate);
        guest.GetDispatcher().trigger(NewGameEvent{});
        guest.GetDispatcher().trigger(MenuEvent{"Loading Menu", false});
    });
    CHECK(engine.CreationRequests == 1);
    CHECK_FALSE(guest.IsHosting());
    engine.AtMainMenu = false;
    engine.CreationPhase = IJoinBridge::Creation::kCustomizing;
    party.As(guest, [&] { guest.GetDispatcher().trigger(UpdateEvent{JoinService::kLoadSeconds * 4}); });
    REQUIRE(Join(guest).IsJoining());
    REQUIRE(engine.Loaded.empty());

    SECTION("naming and setup finish, then its character joins and is kept for the next invite")
    {
        auto made = LydiasCharacter();
        made.Name = "Rinara";
        made.Knowledge = {.Present = true};
        Plays(guest, made);
        engine.Knowledge = {.Present = true};
        engine.CreationPhase = IJoinBridge::Creation::kFinalizing;
        party.Frame();
        CHECK(engine.Loaded.empty());
        CHECK(Party::Engine(host).Saves.empty());
        engine.CreationPhase = IJoinBridge::Creation::kComplete;
        party.Until([&] { return guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); }, "creation automatically resumes the original join");
        party.Until([&] { return Character(engine.ReadPlayer()) == Character(made); }, "it plays the character it made, its own gold too");
        CHECK(engine.Knowledge.Present);
        party.Until([&] { return Records(host).Find(KeyOf(guest)) != nullptr; }, "the host keeps the new character");
        ToMainMenu(party, guest);
        JoinsWithWorld(party, host, guest, "the next invite uses the kept character");
        CHECK(engine.Player.Name == "Rinara");
        CHECK(engine.CreationRequests == 1);
    }
    SECTION("cancelling leaves the creator usable and never automatically joins")
    {
        party.As(guest, [&] { Join(guest).Cancel(""); });
        Plays(guest, LydiasCharacter());
        engine.CreationPhase = IJoinBridge::Creation::kComplete;
        party.Frame();
        CHECK_FALSE(Join(guest).IsJoining());
        CHECK(engine.Player.Name == "Lydia");
        CHECK(engine.Loaded.empty());
        CHECK(Party::Engine(host).Saves.empty());
    }
    SECTION("losing the host leaves the creator usable and clears automatic joining")
    {
        party.As(guest, [&] { Join(guest).CreationHostLost(); });
        CHECK(Join(guest).GetStatus().Reason == "lost_connection");
        Plays(guest, LydiasCharacter());
        engine.CreationPhase = IJoinBridge::Creation::kComplete;
        party.Frame();
        CHECK_FALSE(Join(guest).IsJoining());
        CHECK(engine.Loaded.empty());
    }
    SECTION("finalization has the loading deadline")
    {
        engine.CreationPhase = IJoinBridge::Creation::kFinalizing;
        party.As(guest, [&] { guest.GetDispatcher().trigger(UpdateEvent{JoinService::kLoadSeconds + 1}); });
        CHECK(Join(guest).GetStatus().Reason == "creation_failed");
        CHECK_FALSE(Join(guest).IsJoining());
    }
    SECTION("a failed final load keeps the created character available for retry")
    {
        Plays(guest, LydiasCharacter());
        engine.CreationPhase = IJoinBridge::Creation::kComplete;
        party.As(guest, [&] { guest.GetDispatcher().trigger(UpdateEvent{0.01}); });
        party.Until([&] { return Join(guest).GetStatus().Current == JoinStatus::State::kReceivingWorld; }, "the finished character passes the host's gate");
        party.As(host, [&] { host.GetHostService().StopHosting(); });
        party.Until([&] { return !Join(guest).IsJoining(); }, "the interrupted transfer fails");
        CHECK(engine.Player.Name == "Lydia");
        CHECK(engine.CreationRequests == 1);
        party.As(host, [&] { REQUIRE(host.GetHostService().StartHosting(static_cast<uint16_t>(std::stoi(endpoint.substr(endpoint.find(':') + 1))))); });
        JoinsWithWorld(party, host, guest, "the created character can retry joining");
        CHECK(engine.Player.Name == "Lydia");
        CHECK(engine.CreationRequests == 1);
    }
}

SCENARIO("Character startup has a deadline before the customization menu opens", "[join][creation]")
{
    Party party(1, SmokeWorld, false);
    auto& guest = party.Guest();
    ToMainMenu(party, guest);
    party.As(guest, [&] { REQUIRE(Join(guest).Join(HostEndpoint(party.Host()))); });
    party.Until([&] { return Join(guest).IsCreatingCharacter(); }, "the bundled start is requested");
    party.As(guest, [&] { guest.GetDispatcher().trigger(UpdateEvent{JoinService::kLoadSeconds + 1}); });
    CHECK(Join(guest).GetStatus().Reason == "creation_failed");
    CHECK(Party::Engine(guest).Loaded.empty());
}

SCENARIO("A game joining again gets the host's current world as its difference from the one it holds", "[join][save-sync]")
{
    Party party(1, [](FakeEngine& aEngine) {
        SmokeWorld(aEngine);
        aEngine.References[0x2000] = {.Cell = 0x31D2E};
    }, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& guestEngine = Party::Engine(guest);
    JoinsWithWorld(party, host, guest, "the first join receives a whole save");
    CHECK(Join(guest).GetMetrics().Outcome == "joined");
    CHECK(Join(guest).GetMetrics().HeldSaves == 0);
    CHECK_FALSE(Join(guest).GetMetrics().AgainstHeld);
    CHECK(Join(guest).GetMetrics().PayloadBytes > 0);
    CHECK_FALSE(guestEngine.ReadSave(JoinService::kJoinSave)); // the scratch save goes once loaded
    REQUIRE(guestEngine.HeldSaveFiles.size() == 1);
    const auto cKey = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cKey) != nullptr; }, "the host keeps this guest before it leaves");

    ToMainMenu(party, guest);
    JoinsWithWorld(party, host, guest, "the second join comes against the first one's save");
    const auto metrics = Join(guest).GetMetrics();
    CHECK(metrics.Outcome == "joined");
    CHECK(metrics.HeldSaves == 1);
    CHECK(metrics.AgainstHeld);
    CHECK(metrics.Chunks > 0);
    CHECK(metrics.WorldBytes > 0);
    CHECK(metrics.TransferMs >= 0);
    CHECK(metrics.DecodeMs >= 0);
    // Each world held is the one loaded: the newest first, and never more than the store keeps.
    REQUIRE(guestEngine.HeldSaveFiles.size() == 2);
    const auto cLoaded = SaveTransfer::Unpack(guestEngine.HeldSaveFiles.front().second);
    REQUIRE(cLoaded);
    CHECK(*cLoaded == guestEngine.LoadedFiles);
    auto& hostEngine = Party::Engine(host);
    for (int i = 0; i < 3; ++i)
    {
        ToMainMenu(party, guest);
        // Each of the host's saves differs, as Skyrim's do.
        hostEngine.References[0x2000].Locked = !hostEngine.References[0x2000].Locked;
        JoinsWithWorld(party, host, guest, "another join");
    }
    CHECK(guestEngine.HeldSaveFiles.size() == SaveStore::kKept);

    bool damaged = false;
    SECTION("a held save damaged on disk is dropped, and the world comes whole or against another")
    {
        damaged = true;
        for (auto& [id, data] : guestEngine.HeldSaveFiles)
            data = "damaged disk save";
    }
    SECTION("the host's world changes while the guest is away") {}
    ToMainMenu(party, guest);
    REQUIRE_FALSE(hostEngine.References.empty());
    const auto cObject = hostEngine.References.begin()->first;
    hostEngine.References[cObject].Locked = !hostEngine.References[cObject].Locked;
    const bool cLocked = hostEngine.References[cObject].Locked;
    JoinsWithWorld(party, host, guest, "the host's current world is the one loaded");
    CHECK(guestEngine.References[cObject].Locked == cLocked);
    CHECK(Join(guest).GetMetrics().Outcome == "joined");
    CHECK(Join(guest).GetMetrics().PayloadBytes > 0);
    CHECK(Join(guest).GetMetrics().AgainstHeld == !damaged);
    CHECK(guestEngine.HeldSaveFiles.size() == (damaged ? 1 : SaveStore::kKept));
}

// A join while joined (2026-11-18, Riverwood Trader): the guest's second connect found its one ENet peer in use, lost the
// live one and every later join was unreachable while the host kept showing its character (join-flow.md, Leaving and kick).
SCENARIO("A reference the host's game created is one on a guest joining with the host's world", "[join][save-sync][summon]")
{
    // Skyrim (2026-11-21): the joining guest's load of the host's save holds it by the host's id, then the host's
    // create row made a second (vampirism-kept-across-rejoin's marker, a dropped dagger).
    constexpr uint32_t kXMarker = 0x3B;
    Party party(1, SmokeWorld, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    uint32_t marker = 0;
    party.As(host, [&] { marker = hostEngine.ScriptPlaces(FakeEngine::kPlayer, kXMarker); });
    JoinsWithWorld(party, host, guest, "the guest joins with the host's world");
    const auto cMarkers = [&] {
        return std::ranges::count_if(guestEngine.References, [](const auto& acReference) { return acReference.second.Base == kXMarker; });
    };
    for (int i = 0; i < 60; ++i)
        party.Frame(); // the host's cell state, its create row in it
    CHECK(cMarkers() == 1);
    CHECK(guestEngine.References.contains(marker));
}

SCENARIO("A host's creation whose id is a guest's copy of another keeps both apart", "[summon]")
{
    // PR #88's review: each game numbers its own created forms, so the host's second marker can take the id of the
    // guest's copy of its first; it is no reference the guest's save held.
    constexpr uint32_t kXMarker = 0x3B;
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    const auto cMarkers = [](const FakeEngine& acEngine) {
        std::vector<uint32_t> markers;
        for (const auto& [cId, cReference] : acEngine.References)
            if (cReference.Base == kXMarker)
                markers.push_back(cId);
        return markers;
    };
    guest.NextTemporaryIs(0xFF00F000); // a range the host's game does not use
    party.As(party.Host(), [&] { host.ScriptPlaces(FakeEngine::kPlayer, kXMarker); });
    party.Until([&] { return cMarkers(guest).size() == 1; }, "the guest has its copy of the first marker");
    const uint32_t cFirstCopy = cMarkers(guest)[0];
    REQUIRE((!host.References.contains(cFirstCopy) && !host.Actors.contains(cFirstCopy)));
    party.As(party.Host(), [&] {
        host.NextTemporaryIs(cFirstCopy);
        CHECK(host.ScriptPlaces(FakeEngine::kPlayer, kXMarker) == cFirstCopy);
    });
    party.Until([&] { return cMarkers(guest).size() == 2; }, "the guest has a copy of each");
    CHECK(guest.References.contains(cFirstCopy));
}

SCENARIO("A guest's script placing an actor gets its copy, the host's answer waiting for its announcement", "[summon]")
{
    // PR #88's review: the host's PlaceActorAtMe returns before its discovery gives the actor a session id.
    constexpr uint32_t kGuard = 0x0001A67C;
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    host.MadeActors3D = false; // the actor's 3D, and so its discovery, comes after the call returned
    party.As(party.Guest(), [&] {
        guest.RunScript({.Class = "ObjectReference", .Function = "PlaceActorAtMe", .Self = LocalForm{FakeEngine::kPlayer},
                         .Arguments = {LocalForm{kGuard}}}, FakeEngine::kPlayer);
    });
    REQUIRE(guest.LastWaiting != 0);
    const auto cPlaced = [&] {
        for (const auto& [cId, cActor] : host.Actors)
            if (cActor.Base == kGuard && !cActor.Copy)
                return cId;
        return 0u;
    };
    party.Until([&] { return cPlaced() != 0; }, "the host's game placed it");
    for (int i = 0; i < 20; ++i)
        party.Frame();
    host.Actors.at(cPlaced()).Loaded = true;
    party.Until([&] { return guest.ScriptReturns.contains(guest.LastWaiting); }, "the guest's script got its answer");
    REQUIRE(guest.CopiesOf(kGuard).size() == 1);
    CHECK(guest.ScriptReturns.at(guest.LastWaiting) == LocalValue{LocalForm{guest.CopiesOf(kGuard)[0]}});
}

SCENARIO("A guest leaving while its script waits for the host's reference goes on with None", "[summon]")
{
    constexpr uint32_t kXMarker = 0x3B;
    Party party(1, SmokeWorld);
    FakeEngine& guest = Party::Engine(party.Guest());
    party.As(party.Guest(), [&] {
        guest.RunScript({.Class = "ObjectReference", .Function = "PlaceAtMe", .Self = LocalForm{FakeEngine::kPlayer},
                         .Arguments = {LocalForm{kXMarker}}}, FakeEngine::kPlayer);
        party.Guest().GetTransport().Close(); // before the host's answer
    });
    REQUIRE(guest.LastWaiting != 0);
    party.Until([&] { return guest.ScriptReturns.contains(guest.LastWaiting); }, "the waiting script goes on");
    CHECK(std::holds_alternative<std::monostate>(guest.ScriptReturns.at(guest.LastWaiting)));
}

SCENARIO("A guest's join while joined keeps its session, and it rejoins after leaving", "[join][rejoin]")
{
    Party party(1, SmokeWorld);
    World& guest = party.Guest();
    FakeEngine& host = Party::Engine(party.Host());
    const auto cClients = [&] { return party.Host().GetHostService().GetNetwork()->GetClientCount(); };
    const std::string cEndpoint = std::format("127.0.0.1:{}", party.Host().GetHostService().GetNetwork()->GetPort());
    party.As(party.Host(), [&] { host.LoadNpc(0xA2C8E, kSmoke, {}); });
    party.Until([&] { return Party::Engine(guest).CopiesOf(0xA2C8E).size() == 1; }, "the guest copies the host's NPC");
    party.Agree("each game has the other's player and the NPC");
    const std::string cWas = guest.GetTransport().GetEndpoint();

    party.As(guest, [&] { CHECK_FALSE(guest.GetTransport().Connect(cEndpoint)); });
    for (int i = 0; i < 30; ++i)
        party.Frame();
    CHECK(guest.GetTransport().IsOnline());
    CHECK(guest.GetTransport().GetEndpoint() == cWas);
    CHECK(cClients() == 1);
    party.Agree("the refused join changed nothing");

    party.Leave(guest);
    party.Until([&] { return cClients() == 0; }, "the host drops the guest that left");
    // A connect still resolving its address holds the peer too.
    party.As(guest, [&] {
        REQUIRE(guest.GetTransport().Connect(cEndpoint));
        CHECK_FALSE(guest.GetTransport().Connect(cEndpoint));
    });
    party.Until([&] { return guest.GetTransport().IsOnline() && cClients() == 1; }, "the guest rejoins");
    party.Agree("after the rejoin each game agrees again");
}

// A join while the host's dialogue menu is open (no save then: UI::IsSavingAllowed, re/systems/dialogue.md): the guest
// gave up after 30 s with "the host's world didn't arrive".
SCENARIO("A join while the host's game cannot save waits as long as the host does, says why, and goes on once it can", "[join]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Party::Engine(host).RefusesSaves = true; // Save_Impl refuses: a conversation's menu is open
    party.As(guest, [&] { Join(guest).Join(HostEndpoint(host)); });
    party.Until([&] { return Join(guest).GetStatus().Message == JoinService::kWaitingForSave; }, "the guest is told the host can't save yet",
                [&] { return Describe(Join(guest).GetStatus()); });
    // Past the guest's own wait for the first piece (kChunkSeconds, its frames at 1/60 s).
    for (int frame = 0; frame < static_cast<int>(JoinService::kChunkSeconds * 60) + 600; ++frame)
        party.Frame();
    THEN("it still waits") CHECK(Join(guest).GetStatus().Current == JoinStatus::State::kReceivingWorld);

    Party::Engine(host).RefusesSaves = false; // the conversation ends
    party.Until([&] { return !Join(guest).IsJoining() && guest.GetTransport().IsOnline(); }, "the guest joins with the host's world",
                [&] { return Describe(Join(guest).GetStatus()); }, nullptr, std::chrono::seconds(20));
}

// Characters live in the host's save (its co-save): a friend's belongs to the save the host plays, not to the friend.
SCENARIO("A friend with no character in the host's loaded save brings its own; a save that has it brings that one back", "[join][saves]")
{
    Party party(1, SmokeWorld, false);
    auto& host = party.Host();
    auto& guest = party.Guest();
    auto& hostEngine = Party::Engine(host);
    auto& engine = Party::Engine(guest);
    const auto cSave = [&](const std::string& acName) {
        party.As(host, [&] { (void)hostEngine.SaveNow(acName); });
        party.Until([&] { return hostEngine.MadeSave.has_value(); }, "the host's save is written");
        party.As(host, [&] { REQUIRE(hostEngine.SaveNow(acName).has_value()); });
    };
    const auto cLoad = [&](const std::string& acName) {
        const size_t cLoads = hostEngine.Loaded.size();
        party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads(acName)); });
        party.Until([&] { return hostEngine.Loaded.size() == cLoads + 1 && host.GetTransport().IsOnline(); }, "the host loads its save");
    };
    Plays(host, HostsCharacter());
    hostEngine.CharacterId = 0x0BADF00D; // the playthrough the host plays
    const std::string cBefore = "Save1_0BADF00D_0_4C79646961_WhiterunWorld_000010_20261101120000_1_1";
    const std::string cAfter = "Save2_0BADF00D_0_4C79646961_WhiterunWorld_000020_20261101130000_1_1";
    cSave(cBefore);
    Plays(guest, LydiasCharacter());
    party.Join(guest);
    const auto cKey = KeyOf(guest);
    party.Until([&] { return Records(host).Find(cKey) != nullptr; }, "the host keeps the friend's character");
    cSave(cAfter);
    ToMainMenu(party, guest);

    cLoad(cBefore);
    CHECK(Records(host).Find(cKey) == nullptr);
    JoinsWithWorld(party, host, guest, "the save without the friend's character takes this machine's copy of it");
    CHECK(KeyOf(guest) == cKey);
    CHECK(engine.Player.Name == "Lydia");
    CHECK(engine.CreationRequests == 0);

    ToMainMenu(party, guest);
    cLoad(cAfter);
    REQUIRE(Records(host).Find(cKey) != nullptr);
    JoinsWithWorld(party, host, guest, "the save with the friend's character brings it back");
    CHECK(engine.Player.Name == "Lydia");
    CHECK(engine.CreationRequests == 0);
}

SCENARIO("A guest's active summon spell does not stick the instant caster on a host party load", "[records][load][join][magic]")
{
    Party party(1, SmokeWorld, false);
    World& host = party.Host();
    World& guest = party.Guest();
    Plays(host, HostsCharacter());
    Plays(guest, LydiasCharacter());
    auto& hostEngine = Party::Engine(host);
    auto& guestEngine = Party::Engine(guest);
    guestEngine.Own = OwnState(0x12FCD, 2, -40.f, false);
    guestEngine.Own.Effects.clear();
    guestEngine.TimedEffects.clear();

    JoinsWithWorld(party, host, guest, "the guest joins the party");
    const auto cKey = KeyOf(guest);
    guestEngine.TimedEffects = {{0x000FB99A, 0, 30.f, 1440.f}, {FakeEngine::kConjureFamiliar, 0, 5.f, 60.f}};
    party.As(guest, [&] { guest.GetDispatcher().trigger(MenuEvent{"FavoritesMenu", false}); });
    party.Until([&] { const auto* p = Records(host).Find(cKey); return p && !p->Own.Effects.empty(); },
                "the host receives the guest's record with its active self buff");
    const auto* cpKept = Records(host).Find(cKey);
    REQUIRE(cpKept != nullptr);
    const PlayerRecord cKept = *cpKept;
    REQUIRE(cKept.Own.Effects.size() == 1);
    CHECK(cKept.Own.Effects[0].Spell == GameId(0, 0x000FB99A));

    hostEngine.TimedEffects = {{FakeEngine::kConjureFamiliar, 0, 5.f, 60.f}};
    HostSaves(party, "Chosen");
    guestEngine.Casts.clear();
    party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Chosen")); });
    party.Until([&] { return guestEngine.Loaded.size() == 2 && guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                "the party loads the chosen save and the guest rejoins", {}, nullptr,
                std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
    CHECK(guestEngine.GetCastingSpellFormId(FakeEngine::kPlayer, 3) == 0);
    CHECK(guestEngine.Casts.empty());
    REQUIRE(guestEngine.TimedEffects.size() == 1);
    CHECK(guestEngine.TimedEffects[0].Spell == 0x000FB99A);

    THEN("loading a legacy guest record with a summon neither recreates the summon nor sticks the instant caster")
    {
        PlayerRecord legacy = cKept;
        legacy.Own.Effects.push_back({GameId(0, FakeEngine::kConjureFamiliar), 0, 5.f, 60.f});
        party.As(host, [&] { Records(host).Put(std::move(legacy)); });
        HostSaves(party, "Legacy");

        guestEngine.AimingFloor = true;
        guestEngine.Casts.clear();
        party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Legacy")); });
        party.Until([&] { return guestEngine.Loaded.size() == 3 && guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                    "the party loads the legacy save and the guest rejoins", {}, nullptr,
                    std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
        CHECK(guestEngine.GetCastingSpellFormId(FakeEngine::kPlayer, 3) == 0);
        CHECK(guestEngine.Casts.empty());
        REQUIRE(guestEngine.TimedEffects.size() == 1);
        CHECK(guestEngine.TimedEffects[0].Spell == 0x000FB99A);

        guestEngine.MissImmediateCast = true;
        guestEngine.Casts.clear();
        party.As(host, [&] { CHECK_FALSE(hostEngine.PlayerLoads("Legacy")); });
        party.Until([&] { return guestEngine.Loaded.size() == 4 && guest.GetTransport().IsOnline() && !Join(guest).IsJoining(); },
                    "a permitted recast that misses on load still clears the instant caster", {}, nullptr,
                    std::chrono::seconds{static_cast<int64_t>(JoinService::kLoadSeconds)});
        CHECK(guestEngine.GetCastingSpellFormId(FakeEngine::kPlayer, 3) == 0);
        CHECK(guestEngine.Casts.empty());
        CHECK(guestEngine.TimedEffects.empty());
        CHECK(guestEngine.ReadPlayer().Own.Effects.empty());
    }
}
