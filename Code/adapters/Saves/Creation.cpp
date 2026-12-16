#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Core.h>
#include <Functions/SaveLoad.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <SaveLoad.h>
#include <SaveLoadManager.h>
#include <TES.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Creation.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Saves/Talents.h>
#include <intrin.h>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kIntroQuest = 0x3372B;

TESObjectCELL* Room()
{
    const auto* mods = ModManager::Get();
    const auto* mod = mods ? mods->GetByName("SkyrimCoopStart.esp") : nullptr;
    auto* cell = mod && mod->IsLoaded() ? TESForm::GetById(mod->GetFormId(0x800)) : nullptr;
    return cell && cell->formType == FormType::Cell && !cell->IsDeleted() ? static_cast<TESObjectCELL*>(cell) : nullptr;
}

TESBoundObject* Clothing(uint32_t aId)
{
    auto* form = TESForm::GetById(aId);
    return form && form->formType == FormType::Armor && !form->IsDeleted() ? static_cast<TESBoundObject*>(form)
                                                                           : nullptr;
}

void InChargen(bool aOn)
{
    ENGINE_FUNCTION(setInChargen, 55576);
    setInChargen(nullptr, 0, nullptr, aOn, aOn, false);
}

const BSFixedString& RaceMenuName()
{
    static const BSFixedString name("RaceSex Menu");
    return name;
}

struct NoArguments final : BSScript::IFunctionArguments
{
    bool Prepare(Statement* apArguments) const noexcept override
    {
        return apArguments->SetSize(0);
    }
};

constinit std::atomic<uint32_t> s_raceSpellCallbacks{};

// Papyrus may return on a script thread after the session has abandoned this start.
struct RaceSpellsReturned final : BSScript::IStackCallbackFunctor
{
    NO_COPY_MOVE(RaceSpellsReturned);
    explicit RaceSpellsReturned(const std::shared_ptr<std::atomic<bool>>& aDone) : done(aDone)
    {
        ++s_raceSpellCallbacks;
    }
    ~RaceSpellsReturned() override
    {
        --s_raceSpellCallbacks;
    }
    void operator()(BSScript::Variable) override
    {
        done->store(true);
    }
    std::shared_ptr<std::atomic<bool>> done;
};
} // namespace

bool Creation::CallbacksIdle()
{
    return s_raceSpellCallbacks.load() == 0;
}

bool Creation::Available() const
{
    return Room() != nullptr;
}

bool Creation::MainMenu()
{
    static const BSFixedString name("Main Menu");
    const auto* ui = UI::Get();
    return ui && ui->GetMenuOpen(name);
}

bool Creation::Loading()
{
    static const BSFixedString name("Loading Menu");
    const auto* ui = UI::Get();
    return !ui || ui->GetMenuOpen(name);
}

CreationMenus Creation::Menus() const
{
    const auto* game = BGSSaveLoadGame::Get();
    if (Loading() || (game && game->IsSavingOrLoading()))
        return {.loading = true};
    return {.mainMenu = MainMenu(), .raceMenu = RaceMenu(), .naming = Naming()};
}

bool Creation::ReturnToMenu()
{
    return RequestMainMenu();
}

bool Creation::EnterRoom()
{
    auto* player = PlayerCharacter::Get();
    auto* saves = BGSSaveLoadManager::Get();
    auto* room = Room();
    if (m_character || !player || !saves || !room || !MainMenu() || Loading())
        return false;

    // The main menu's usual new game gives a character id and starts the intro. COC skips both.
    const auto previous = saves->currentCharacterId;
    const bool modded = saves->currentCharacterModded != 0;
    ENGINE_FUNCTION(generateCharacter, 35757);
    generateCharacter(saves);
    const auto character = saves->currentCharacterId;
    InChargen(true);
    if (!character || !player->CenterOnCell(nullptr, room))
    {
        InChargen(false);
        saves->SetCurrentCharacter(previous, modded);
        return false;
    }
    m_character = character;
    return true;
}

bool Creation::InRoom() const
{
    const auto* saves = BGSSaveLoadManager::Get();
    if (!m_character || !saves || saves->currentCharacterId != m_character || MainMenu() || Loading())
        return false;
    const auto* vm = GameVM::Get();
    auto* player = PlayerCharacter::Get();
    return vm && vm->virtualMachine && !vm->isFrozen && player && player->parentCell && player->parentCell == Room() &&
           player->GetNiNode();
}

bool Creation::Dress()
{
    if (!InRoom() || RaceMenu())
        return false;
    std::array<TESBoundObject*, 2> garments{};
    for (size_t i = 0; i < garments.size(); ++i)
    {
        garments[i] = Clothing(m_outfit.garments[i]);
        if (!garments[i])
            return false;
    }
    auto* manager = EquipManager::Get();
    auto* slot = DefaultObjectManager::Get().rightEquipSlot;
    if (!manager || !slot)
        return false;

    auto* player = PlayerCharacter::Get();
    if (m_outfit.clear)
        player->RemoveAllItems();
    ENGINE_FUNCTION(equip, 38894);
    for (auto* item : garments)
    {
        player->AddObjectToContainer(item, nullptr, m_outfit.count, nullptr);
        // Force equip would prevent the player from taking it off.
        equip(manager, player, item, nullptr, m_outfit.count, slot, false, false, false, false);
    }
    player->UpdateItemList(nullptr);
    return true;
}

bool Creation::Dressed() const
{
    if (!InRoom())
        return false;
    return m_outfit.Matches(ReadBag());
}

bool Creation::RaceMenu()
{
    const auto* ui = UI::Get();
    return ui && ui->GetMenuOpen(RaceMenuName());
}

bool Creation::Naming()
{
    static const BSFixedString message("MessageBoxMenu");
    static const BSFixedString text("TextEntryMenu");
    const auto* ui = UI::Get();
    return ui && (ui->GetMenuOpen(message) || ui->GetMenuOpen(text));
}

bool Creation::OpenMenu()
{
    if (!InRoom() || RaceMenu())
        return false;
    ENGINE_FUNCTION(showRaceMenu, 55580);
    showRaceMenu();
    return true;
}

bool Creation::WatchName()
{
    auto* ui = UI::Get();
    if (!m_character || !ui || !RaceMenu())
        return false;
    const auto menu = reinterpret_cast<uintptr_t>(ui->FindMenuByName(RaceMenuName()));
    if (!menu)
        return false;
    m_expectedMenu.store(menu);
    m_watching = true;
    return true;
}

void Creation::ChangedName(uintptr_t aMenu, bool aNonempty)
{
    // 52415 starts closing the menu. Match its 'this' during that call, without dereferencing it.
    if (NameEvent{aMenu, aNonempty}.Completes(m_expectedMenu.load()))
        m_expectedMenu.compare_exchange_strong(aMenu, 0);
}

bool Creation::Named() const
{
    return NameEvent::Named(m_watching, m_expectedMenu.load());
}

bool Creation::AddRaceSpells()
{
    if (m_spells || !Named() || !InRoom() || RaceMenu() || Naming())
        return false;

    // A first join reaches creation before PlaySession has a game to watch.
    static_cast<void>(WatchProgress());

    // Use the installed quest script, including mod patches, without starting MQ101.
    auto* quest = TESForm::GetById(kIntroQuest);
    const auto* game = GameVM::Get();
    auto* vm = game ? game->virtualMachine : nullptr;
    auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
    if (!quest || quest->formType != FormType::Quest || quest->IsDeleted() || !policy)
        return false;
    const auto handle = policy->GetHandleForObject(static_cast<uint32_t>(quest->formType), quest);
    if (!handle || handle == policy->EmptyHandle())
        return false;
    BSScript::Variable self;
    self.SetForm(quest, vm);
    NoArguments args;
    m_spells = std::make_shared<std::atomic<bool>>(false);
    auto* callback = new RaceSpellsReturned(m_spells);
    callback->refCount = 1;
    // Dispatch takes a BSTSmartPointer by reference. Release the caller's remaining reference.
    void* raw = callback;
    static const BSFixedString script("MQ101QuestScript");
    static const BSFixedString method("AddRaceSpells");
    const bool queued = vm->DispatchMethodCall(handle, script, method, &args, &raw);
    auto* remaining = static_cast<BSScript::IStackCallbackFunctor*>(raw);
    if (remaining && _InterlockedDecrement(reinterpret_cast<volatile long*>(&remaining->refCount)) == 0)
        delete remaining;
    if (!queued)
        m_spells.reset();
    return queued;
}

bool Creation::SpellsGiven() const
{
    return m_spells && m_spells->load();
}

StartupProgress Creation::Startup() const
{
    StartupProgress progress{.revision = Native::ProgressRevision()};
    if (auto* player = PlayerCharacter::Get())
        ReadPerksAndSpells(*player, progress.perks, progress.spells);
    return progress;
}

void Creation::End()
{
    const auto* saves = BGSSaveLoadManager::Get();
    if (m_character && saves && saves->currentCharacterId == m_character && PlayerCharacter::Get())
        InChargen(false);
    m_character = 0;
    m_watching = false;
    m_expectedMenu.store(0);
    m_spells.reset();
}
} // namespace Coop::Native
