#include <AI/Movement/PlayerControls.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWeather.h>
#include <Forms/TESWorldSpace.h>
#include <Magic/MagicFavorites.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <TestHarness/Play/BaselineFixture.h>
#include <TestHarness/Play/BaselineRecord.h>
#include <TestHarness/Play/LocalPlay.h>
#include <Values/WorldSave.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Stacks.h>
#include <algorithm>
#include <cmath>
#include <death/rules/Spectating.h>
#include <format>
#include <join/Images.h>
#include <join/Installation.h>
#include <join/SavePort.h>
#include <join/rules/Restore.h>
#include <string>
#include <utility>
#include <vector>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
using Baseline::Form;

struct Guest
{
    Coop::WorldId world{};
    Coop::CharacterId id{};
    uint64_t account{};
    Coop::StoryId story{};
};

// The admission picker can be skipped after character creation. Observe the actual guest
// projection on its way to Skyrim. Submission alone never establishes the player's identity.
struct GuestSaves final : Coop::SavePort
{
    Guest submitted;

    Coop::LoadResult Load(Coop::SaveKey aKey, const Coop::NativeSave& aFiles) override
    {
        const auto result = Coop::Runtime::Saves().Load(aKey, aFiles);
        if (result != Coop::LoadResult::Pending)
            return result;
        submitted = {};
        const auto party = Coop::ReadRecords(aFiles);
        if (party && party->key == aKey && party->characters.size() == 1)
        {
            const auto& player = party->characters.front();
            if (party->player == player.id)
                submitted = {aKey.world, player.id, player.account, player.lastWorld};
        }
        return result;
    }

    Coop::PendingImage UnpackWorld(SaveTransfer::Stream aStream, Coop::SharedImage aBase) override
    {
        return Coop::Runtime::Saves().UnpackWorld(std::move(aStream), std::move(aBase));
    }
    [[nodiscard]] bool CanSave() const override { return Coop::Runtime::Saves().CanSave(); }
    bool Save(Coop::SaveKey aKey, const std::string& aRecords) override
    {
        return Coop::Runtime::Saves().Save(aKey, aRecords);
    }
    Coop::CharacterPort& Player() override { return Coop::Runtime::Saves().Player(); }
    Coop::EquipmentRead Equipment() override { return Coop::Runtime::Saves().Equipment(); }
    Coop::EquipmentAccess Unequip(const Coop::Quantity& aWorn) override { return Coop::Runtime::Saves().Unequip(aWorn); }
    Coop::EquipmentAccess Supply(const Coop::Quantity& aCarried, const Coop::Quantity& aWorn) override
    {
        return Coop::Runtime::Saves().Supply(aCarried, aWorn);
    }
    Coop::EquipmentAccess Equip(const Coop::Quantity& aCarried, const Coop::Quantity& aWorn) override
    {
        return Coop::Runtime::Saves().Equip(aCarried, aWorn);
    }
    void ClearFade() override { Coop::Runtime::Saves().ClearFade(); }
};
GuestSaves s_guestSaves;

Json Failure(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

void Identity(Json& aRow, Coop::CharacterId aId, uint64_t aAccount, Coop::StoryId aStory)
{
    if (aId != Coop::CharacterId{})
        aRow["key"] = std::format("{:016x}", static_cast<uint64_t>(aId));
    if (aAccount)
        aRow["account"] = std::format("steam:{}", aAccount);
    if (aStory != Coop::StoryId{})
        aRow["last_world"] = std::format("{:016x}", static_cast<uint64_t>(aStory));
}

Json PlayerRecord(const PlayerCharacter& aPlayer, const Coop::SaveAccess& aAccess)
{
    auto& saves = Coop::Runtime::Saves();
    const auto read = Coop::ReadCharacter(saves.Player());
    if (!read.sheet)
        return Failure(read.problem);
    if (!aPlayer.GetContainer())
        return Failure("player inventory unavailable");
    auto row = Baseline::Record(*read.sheet, Coop::Native::ReadBag());
    const auto& p = aPlayer.position;
    row["position"] = {p.x, p.y, p.z};
    if (const auto* cell = aPlayer.parentCell)
        row["cell"] = Form(cell->formID);
    const auto* world = aPlayer.GetWorldSpace();
    row["worldspace"] = Form(world ? world->formID : 0);

    // A guest's local archive still belongs to the game left behind. Only an installed pick
    // identifies this player. A fresh solo game has no character id until the first admission.
    if (aAccess.mode == Coop::SaveMode::Guest)
    {
        if (Coop::LocalPlay::Installed())
        {
            const auto& guest = s_guestSaves.submitted;
            if (!aAccess.world || guest.world != Coop::WorldId{aAccess.world})
                return Failure("installed guest identity unavailable");
            Identity(row, guest.id, guest.account, guest.story);
        }
    }
    else if (!saves.Displaced())
    {
        const auto party = saves.Archive().Open();
        if (party && (aAccess.mode == Coop::SaveMode::Solo || party->key.world == Coop::WorldId{aAccess.world}))
        {
            const auto it = std::ranges::find(party->characters, party->player, &Coop::Character::id);
            if (it != party->characters.end())
                Identity(row, it->id, it->account, it->lastWorld);
        }
    }
    return {{"ok", true}, {"record", std::move(row)}};
}

Json Records(const Coop::SaveAccess& aAccess)
{
    auto& saves = Coop::Runtime::Saves();
    if (aAccess.mode == Coop::SaveMode::Guest || saves.Displaced())
        return Failure("read the party records on the host");
    const bool host = aAccess.mode == Coop::SaveMode::Host;
    // Inventory edits close the save gate. The archive still holds the last complete roster
    // that pollers are watching for changes. Never cross a load or mix position publications.
    const auto bytes = aAccess.records ? aAccess.records : saves.Archive().Current();
    if (!bytes)
    {
        if (host || saves.InvalidRecords())
            return Failure("party records unavailable");
        return {{"ok", true}, {"records", Json::array()}};
    }
    auto party = Coop::ReadRecords(*bytes);
    if (!party || (host && party->key.world != Coop::WorldId{aAccess.world}))
        return Failure("invalid party records");
    if (aAccess.records)
        (void)Coop::ApplyGuestSamples(*party, aAccess.samples);

    auto rows = Json::array();
    for (const auto& character : party->characters)
    {
        if (!character.sheet)
            return Failure("saved character has no sheet");
        auto row = Baseline::Record(*character.sheet, character.bag);
        Identity(row, character.id, character.account, character.lastWorld);
        if (const auto& place = character.position)
        {
            row["position"] = {place->x, place->y, place->z};
            const auto cell = static_cast<uint64_t>(place->cell);
            if (cell > UINT32_MAX)
                row["worldspace"] = Form(static_cast<uint32_t>(cell >> 32));
            else
                row["cell"] = Form(static_cast<uint32_t>(cell));
        }
        rows.push_back(std::move(row));
    }
    return {{"ok", true}, {"records", std::move(rows)}};
}

Json PlayerState()
{
    const auto state = Coop::Runtime::Saves().Player().ReadPersonal();
    const auto* favorites = MagicFavorites::Get();
    const auto* controls = PlayerControls::GetInstance();
    if (!state || !favorites || !controls)
        return Failure("player settings unavailable");
    for (const auto* list : {&favorites->spells, &favorites->hotkeys})
        if (list->length > list->capacity || (list->length && !list->data))
            return Failure("invalid magic favorites");

    std::vector<std::string> spells, hotkeys;
    for (uint32_t i = 0; i < favorites->spells.length; ++i)
    {
        const auto* spell = favorites->spells[i];
        if (!spell)
            return Failure("missing favorite spell");
        spells.push_back(Form(spell->formID));
    }
    std::ranges::sort(spells);
    // Preserve gaps before bound keys. Skyrim can leave unused slots past the last binding.
    for (uint32_t i = 0; i < favorites->hotkeys.length; ++i)
        if (const auto* spell = favorites->hotkeys[i])
        {
            hotkeys.resize(i + 1);
            hotkeys[i] = Form(spell->formID);
        }

    auto row = Baseline::Personal(*state);
    auto damage = state->damage;
    for (auto& value : damage)
        value = std::round(value * 10.f) / 10.f;
    row["damage"] = damage;
    row["always_run"] = controls->Data.bRunning;
    row["favorite_spells"] = spells;
    row["spell_hotkeys"] = hotkeys;
    auto effects = Json::array();
    for (const auto& effect : state->effects)
        effects.push_back({{"spell", Form(effect.spell)}, {"index", effect.index}, {"elapsed", effect.elapsed}});
    auto cooldowns = Json::array();
    for (const auto& [id, seconds] : state->cooldowns)
        cooldowns.push_back({{"spell", Form(id)}, {"seconds", seconds}});
    row["effects"] = std::move(effects);
    row["cooldowns"] = std::move(cooldowns);
    row["ok"] = true;
    return row;
}
} // namespace

Coop::SavePort& BaselineGuestSaves()
{
    s_guestSaves.submitted = {};
    return s_guestSaves;
}

void ReadBaseline(Json& aGame)
{
    if (const auto* player = PlayerCharacter::Get(); player && !player->IsDeleted() && !player->IsStillLoading())
        aGame["level"] = player->GetLevel();
    if (const auto* sky = Sky::Get())
    {
        const auto* weather = sky->GetWeather();
        aGame["weather"] = weather ? weather->formID : 0u;
    }

    const auto screen = Coop::LocalPlay::ReadDeath();
    if (screen.visible || Coop::LocalPlay::InventoryStatus())
    {
        const bool host = Coop::Runtime::Access()->mode == Coop::SaveMode::Host;
        aGame["hosting"] = host;
        aGame["death"] = {{"down", screen.visible},
                          {"spectating", static_cast<uint32_t>(screen.watching)},
                          {"status", screen.visible ? Coop::RecoveryText(screen, host) : ""}};
    }
}

std::optional<nlohmann::json> BaselineFixture(std::string_view aCommand, const Json&)
{
    if (aCommand != "player_record" && aCommand != "records" && aCommand != "player_state")
        return {};
    const auto& saves = Coop::Runtime::Saves();
    if (!Coop::Runtime::Ready() || saves.ChangingWorld() || saves.Transferring())
        return Failure("world loading");
    if (aCommand == "records")
        return Records(*Coop::Runtime::Access());
    const auto* player = PlayerCharacter::Get();
    if (!player || player->IsDeleted() || player->IsStillLoading())
        return Failure("player unavailable");
    if (Coop::Native::ReadingItems() || Coop::Native::ReadingMenu())
        return Failure("inventory reader busy");
    return aCommand == "player_state" ? PlayerState() : PlayerRecord(*player, *Coop::Runtime::Access());
}
} // namespace TestHarness
