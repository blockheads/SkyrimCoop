#include <Forms/TESObjectCELL.h>
#include <Functions/References.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/Menus/LockpickingMenu.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <adapters/Time/Time.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
constexpr auto kRest = "Sleep/Wait Menu";
constexpr uint32_t kPause = IMenu::kPausesGame | IMenu::kFreezeFrameBackground | IMenu::kFreezeFramePause;

const char* Name(ItemWindow aWindow)
{
    return aWindow == ItemWindow::Container ? "ContainerMenu" : "BarterMenu";
}

void Update(IMenu& aMenu, const char* apName)
{
    UIMessage update{};
    update.menu.Set(apName);
    update.eType = UIMessage::kUpdate;
    aMenu.ProcessMessage(update);
    aMenu.ClearFlag(IMenu::kFreezeFrameBackground);
}

bool Separated(const TESObjectREFR& aTarget, const PlayerCharacter& aPlayer)
{
    const auto* target = aTarget.GetParentCell();
    const auto* player = aPlayer.GetParentCell();
    return target && player && target != player &&
           (target->IsInterior() || player->IsInterior() || target->worldspace != player->worldspace);
}
} // namespace

void Time::Opening(UI& aUi, IMenu& aMenu)
{
    const auto* key = aUi.LookupMenuNameByInstance(&aMenu);
    const auto* name = key ? key->AsAscii() : nullptr;
    if (!name || aUi.closingAllMenus)
        return;
    const auto wait = m_wait.load();
    const uint32_t flags = m_calls.flags(name, aMenu.uiMenuFlags, m_enabled, wait != Wait::Idle && wait != Wait::Requested);
    if (flags == aMenu.uiMenuFlags)
        return;
    const auto instance = reinterpret_cast<uintptr_t>(&aMenu);
    const std::lock_guard lock(m_menuLock);
    if (!m_enabled)
        return;
    auto& changed = m_changed[name];
    if (changed.instance != instance)
        changed = {instance, 0};
    changed.flags |= aMenu.uiMenuFlags & kPause;
    aMenu.uiMenuFlags = flags;
}

void Time::Menus(bool aPlaying)
{
    auto* ui = UI::Get();
    if (!aPlaying)
    {
        // 82082 also runs on the UI job and loading thread. Take the saved bits before any UI lookup.
        decltype(m_changed) saved;
        {
            const std::lock_guard lock(m_menuLock);
            saved.swap(m_changed);
        }
        if (!ui)
            return;
        for (const auto& [name, changed] : saved)
        {
            auto* menu = ui->FindMenuByName(name.c_str());
            if (!menu || changed.instance != reinterpret_cast<uintptr_t>(menu))
                continue;
            if ((changed.flags & IMenu::kPausesGame) && !menu->PausesGame() && ui->GetMenuOpen(name.c_str()))
                ++ui->numPausesGame;
            menu->uiMenuFlags |= changed.flags;
        }
        return;
    }
    if (!ui)
        return;
    if (m_wait == Wait::Closing && !ui->GetMenuOpen(kRest))
        m_wait = Wait::Idle;
    // Covers already open menus on session entry, and menus which set a freeze bit again after kShow.
    if (!m_calls.menus() || ui->closingAllMenus || !ui->menuStack.data)
        return;
    for (auto* menu : ui->menuStack)
    {
        if (!menu || !(menu->uiMenuFlags & kPause))
            continue;
        const bool paused = menu->PausesGame();
        Opening(*ui, *menu);
        if (paused && !menu->PausesGame() && ui->numPausesGame)
            --ui->numPausesGame;
    }
    if (ui->GetMenuOpen("Lockpicking Menu"))
    {
        auto* lock = static_cast<LockpickingMenu*>(ui->FindMenuByName("Lockpicking Menu"));
        if (lock && !lock->PausesGame() && !lock->built3D)
            Update(*lock, "Lockpicking Menu");
    }
    if (ui->GetMenuOpen("StatsMenu"))
        if (auto* stats = ui->FindMenuByName("StatsMenu"); stats && !stats->PausesGame())
            Update(*stats, "StatsMenu");
}

bool Time::MapOpen() const
{
    auto* ui = UI::Get();
    auto* map = ui && ui->GetMenuOpen("MapMenu") ? ui->FindMenuByName("MapMenu") : nullptr;
    return map && !map->PausesGame();
}

void Time::PlayerModel(bool aHide)
{
    if (!aHide)
    {
        if (auto* model = m_hidden.object)
            model->flags = (model->flags & ~1u) | static_cast<uint32_t>(m_wasHidden);
        m_hidden = static_cast<NiNode*>(nullptr);
        return;
    }
    auto* player = PlayerCharacter::Get();
    if (auto* model = player ? player->firstPerson3D : nullptr)
    {
        m_hidden = model;
        m_wasHidden = (model->flags & 1) != 0;
        model->flags |= 1;
    }
}

std::optional<MenuTarget> Time::Target(ItemWindow aWindow)
{
    auto* ui = UI::Get();
    if (!m_calls.menus() || !ui || !ui->GetMenuOpen(Name(aWindow)))
        return {};
    const auto handle = aWindow == ItemWindow::Container ? ContainerMenu::GetTargetRefHandle()
                                                         : BarterMenu::GetTargetRefHandle();
    MenuTarget result{handle, true};
    ENGINE_FUNCTION(lookup, 17201);
    auto key = handle;
    TESObjectREFR* target{};
    lookup(key, target);
    if (!target)
        return result;
    if (auto* player = PlayerCharacter::Get())
    {
        result.gone = target->IsDisabled() || target->IsDeleted() || Separated(*target, *player);
        if (auto* actor = Cast<Actor>(target))
            result.dead = actor->IsDead();
        const auto x = target->position.x - player->position.x;
        const auto y = target->position.y - player->position.y;
        const auto z = target->position.z - player->position.z;
        result.distance = std::sqrt(x * x + y * y + z * z);
    }
    target->handleRefObject.DecRefHandle();
    return result;
}

void Time::Close(ItemWindow aWindow)
{
    if (auto* queue = UIMessageQueue::Get())
        queue->AddMessage(Name(aWindow), UIMessage::kHide, nullptr);
}
} // namespace Coop::Native
