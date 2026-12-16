#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraHotkey.h>
#include <Forms/TESBoundObject.h>
#include <Functions/Actor.h>
#include <Functions/Magic.h>
#include <Interface/IMenu.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/Menus/LockpickingMenu.h>
#include <Interface/Menus/MapMenu.h>
#include <Interface/UI.h>
#include <Magic/MagicFavorites.h>
#include <Misc/BSFixedString.h>
#include <NetImmerse/NiNode.h>
#include <Play/Inputs.h>
#include <Play/Online.h>
#include <PlayerCharacter.h>
#include <Primitives.h>
#include <SaveLoad.h>
#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/MenuProbe.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Interface/Difficulty.h>
#include <adapters/Inventory/Stacks.h>
#include <cstdint>
#include <game/GameInput.h>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;
namespace Native = Coop::Native;

Json Failure(const char* apReason)
{
    return {{"ok", false}, {"error", apReason}};
}

Json Flags(const std::string& aName)
{
    auto* ui = UI::Get();
    if (!ui || aName.empty() || aName.find('\0') != std::string::npos)
        return Failure("expected an available UI and a menu name");
    const BSFixedString name(aName.c_str());
    Json result{{"ok", true},           {"flags", nullptr},           {"first_person_hidden", nullptr},
                {"local_map", nullptr}, {"local_map_ready", nullptr}, {"lockpick_built", nullptr}};
    {
        // 82082 and 82083 own the stack and pause count together, including on the loading thread.
        const auto menus = ui->TryMenus();
        if (!menus || ui->closingAllMenus)
            return {{"ok", false}, {"busy", true}, {"error", "menu stack busy"}};
        result["pauses"] = ui->numPausesGame;
        const auto* menu = ui->GetMenuOpen(name) ? ui->FindMenuByName(name) : nullptr;
        if (menu)
        {
            result["flags"] = menu->uiMenuFlags;
            if (name.Is("MapMenu"))
            {
                const auto* map = static_cast<const MapMenu*>(menu);
                result["local_map"] = map->localMapShown;
                result["local_map_ready"] = map->localMapControlsReady;
            }
            else if (name.Is("BarterMenu"))
            {
                const auto* barter = static_cast<const BarterMenu*>(menu);
                result["player_gold"] = barter->playerGold;
                result["merchant_gold"] = barter->merchantGold;
            }
            else if (name.Is("Lockpicking Menu"))
                result["lockpick_built"] = static_cast<const LockpickingMenu*>(menu)->built3D;
        }
    }
    const auto* player = PlayerCharacter::Get();
    if (const auto* model = player && !player->IsDeleted() ? player->firstPerson3D : nullptr)
        result["first_person_hidden"] = (model->flags & NiAVObject::kHidden) != 0;
    return result;
}

bool InRange(const Json& aNumber, int64_t aMin, int64_t aMax)
{
    if (!aNumber.is_number_integer() || (aNumber.is_number_unsigned() && aNumber.get<uint64_t>() > UINT32_MAX))
        return false;
    const auto value = aNumber.get<int64_t>();
    return value >= aMin && value <= aMax;
}

bool CanChange()
{
    const auto input = Coop::Runtime::ActionInput();
    return input ? input->CanControl() : !Coop::LocalPlay::Active() && !Coop::Runtime::OnlineBusy();
}

Json Difficulty(PlayerCharacter& aPlayer, const Json& aRequest)
{
    if (const auto it = aRequest.find("value"); it != aRequest.end())
    {
        if (!InRange(*it, 0, 5) || !CanChange())
            return Failure("difficulty requires a playable character and an integer from 0 to 5");
        // Journal 53310 writes the preference first. The real 40563 hook can refuse the guest's choice.
        const auto choice = it->get<uint32_t>();
        Native::SetDifficultyPreference(choice);
        ENGINE_FUNCTION(choose, 40563);
        choose(&aPlayer, static_cast<int32_t>(choice));
    }
    return {{"ok", true}, {"difficulty", Native::PlayerDifficulty()}, {"preference", Native::DifficultyPreference()}};
}

bool Valid(const MagicFavorites& aMagic)
{
    for (const auto* list : {&aMagic.spells, &aMagic.hotkeys})
        if (list->length > list->capacity || (list->length && !list->data))
            return false;
    return true;
}

std::optional<int8_t> Hotkey(const ExtraDataList* apList)
{
    if (!apList)
        return {};
    const BSReadLockGuard guard(apList->lock);
    const auto* key = static_cast<const ExtraHotkey*>(apList->GetByTypeUnlocked(ExtraDataType::Hotkey));
    return key ? std::optional{key->hotkey} : std::nullopt;
}

// Staging must never displace a different binding, including one from the other favorites list.
bool Occupied(const PlayerCharacter& aPlayer, const MagicFavorites& aMagic, const TESForm& aForm, int8_t aKey)
{
    for (uint32_t i = 0; i < aMagic.hotkeys.length; ++i)
        if (const auto* form = aMagic.hotkeys[i];
            form && (form == &aForm || (aKey >= 0 && i == static_cast<uint32_t>(aKey))))
            return true;
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return false;
    for (const auto* entry : *changes->entries)
    {
        if (!entry || !entry->dataList)
            continue;
        for (const auto* list : *entry->dataList)
            if (const auto key = Hotkey(list); key && (entry->form == &aForm || (aKey >= 0 && *key == aKey)))
                return true;
    }
    return false;
}

bool FavoriteMagic(MagicFavorites& aMagic, TESForm& aForm, int8_t aKey)
{
    ENGINE_FUNCTION(favorite, 52004);
    ENGINE_FUNCTION(prune, 52011);
    favorite(&aMagic, &aForm);
    prune(&aMagic); // Drops unknown spells and shouts and grows the hotkey list.
    if (MagicFavorites::Get() != &aMagic || !Valid(aMagic))
        return false;
    for (uint32_t i = 0; i < aMagic.spells.length; ++i)
        if (aMagic.spells[i] == &aForm)
        {
            if (aKey < 0)
                return true;
            const auto slot = static_cast<uint8_t>(aKey);
            if (slot >= aMagic.hotkeys.length || aMagic.hotkeys[slot])
                return false;
            aMagic.hotkeys[slot] = &aForm;
            return true;
        }
    return false;
}

ExtraDataList* FavoriteList(const PlayerCharacter& aPlayer, const TESForm& aForm)
{
    if (PlayerCharacter::Get() != &aPlayer || Native::ReadingItems() || Native::ReadingMenu())
        return nullptr;
    const auto* changes = aPlayer.FindContainerChanges();
    if (changes && changes->entries)
        for (auto* entry : *changes->entries)
            if (entry && entry->form == &aForm)
                return entry->GetFavoriteList();
    return nullptr;
}

bool FavoriteItem(const PlayerCharacter& aPlayer, const TESForm& aForm, int8_t aKey)
{
    if (!Native::HeldBase(aForm))
        return false;
    auto* changes = aPlayer.GetContainerChanges();
    if (!changes || PlayerCharacter::Get() != &aPlayer || Native::ReadingItems() || Native::ReadingMenu())
        return false;
    const auto stack = Native::FindRemoval(aPlayer, Coop::StackKey{Coop::ItemId{aForm.formID}});
    if (stack.base != &aForm || stack.count <= 0)
        return false;
    // 16098 borrows the selected entry's first list and may split it. Resolve the mark again afterwards.
    GameList<ExtraDataList> lists{};
    lists.entry.data = stack.list;
    ExtraContainerChanges::Entry entry{stack.base, stack.list ? &lists : nullptr, stack.count};
    changes->SetFavorite(&entry, stack.list);
    if (aKey >= 0)
    {
        auto* marked = FavoriteList(aPlayer, aForm);
        if (!marked || Hotkey(marked) != -1)
            return false;
        marked->SetHotkey(aKey);
    }
    return Hotkey(FavoriteList(aPlayer, aForm)) == aKey;
}

Json Favorite(const PlayerCharacter& aPlayer, const Json& aRequest)
{
    if (!aRequest.contains("form") || !InRange(aRequest["form"], 1, UINT32_MAX) ||
        (aRequest.contains("hotkey") && !InRange(aRequest["hotkey"], -1, 7)))
        return Failure("expected a form and a hotkey from -1 to 7");
    if (!CanChange() || Native::ReadingItems() || Native::ReadingMenu())
        return Failure("player cannot act or an inventory reader is active");
    auto* form = TESForm::GetById(aRequest["form"].get<uint32_t>());
    auto* magic = MagicFavorites::Get();
    if (!form || form->IsDeleted() || form->IsStillLoading() || form->IsTemporary() || !magic || !Valid(*magic))
        return Failure("form or magic favorites unavailable");
    const auto key = aRequest.value("hotkey", int8_t{-1});
    if (Occupied(aPlayer, *magic, *form, key))
        return Failure("favorite or hotkey already in use");
    const bool spell = form->formType == FormType::Spell || form->formType == FormType::Shout;
    if (!(spell ? FavoriteMagic(*magic, *form, key) : FavoriteItem(aPlayer, *form, key)))
        return Failure("expected a known spell or shout or a plain carried stack");
    return {{"ok", true}, {"staged", true}, {"form", form->formID}, {"hotkey", key}};
}
} // namespace

std::optional<Json> MenuProbe(std::string_view aCommand, const Json& aRequest)
{
    if (aCommand == "menu_flags")
    {
        if (!aRequest.contains("name") || !aRequest["name"].is_string())
            return Failure("expected a menu name");
        return Flags(aRequest["name"].get_ref<const std::string&>());
    }
    if (aCommand != "difficulty" && aCommand != "favorite")
        return {};
    auto* player = PlayerCharacter::Get();
    const auto* save = BGSSaveLoadGame::Get();
    if (!player || player->IsDeleted() || player->IsStillLoading() || !save || save->IsSavingOrLoading())
        return Failure("player unavailable");
    return aCommand == "difficulty" ? Difficulty(*player, aRequest) : Favorite(*player, aRequest);
}
} // namespace TestHarness
