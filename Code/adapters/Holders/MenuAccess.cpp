#include <CallSites.h>
#include <Forms/TESBoundObject.h>
#include <Interface/Menus/ItemMenus.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <RuntimeVersion.h>
#include <Utils.h>
#include <VersionDb.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Stacks.h>
#include <atomic>
#include <functional>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
std::atomic<unsigned> s_readers;
std::atomic<bool> s_waiting;
std::atomic<uint32_t> s_watched;
std::atomic<uint64_t> s_lootMismatches;
} // namespace

std::optional<LootOwner> LootSource(const TESObjectREFR* apOwner, const ActorCopies& aActors)
{
    if (!apOwner)
        return {};
    if (apOwner->formType == FormType::Reference)
        return LootOwner::Container;
    if (apOwner->formType != FormType::Character)
        return {};
    // The spawn job can run before a new copy has a handle. The published registry already has its identity.
    if (aActors.Owns(static_cast<const Actor*>(apOwner)))
        return LootOwner::Copy;
    return apOwner->formID == 0x14 ? LootOwner::Player : LootOwner::Npc;
}

uint64_t ReadLootMismatches()
{
    return s_lootMismatches.load();
}

void Containers::UnmatchedLoot(const HolderTarget& aTarget, const LootMismatch& aMismatch)
{
    ++s_lootMismatches;
    const auto& key = aMismatch.item;
    spdlog::warn(
        "Guest loot mismatch for holder {:X} (form {:X}, handle {:X}, {}), host minus local {:+}, "
        "base {:X} owner {:X} enchantment {:X} health {} charge {} poison {:X} doses {} soul {} name hash {:X}",
        static_cast<uint64_t>(aTarget.id.object), aTarget.form, aTarget.handle,
        aMismatch.canSubmit ? "chest open, host checks each move" : "actor transfers blocked", aMismatch.missing,
        static_cast<uint64_t>(key.base), static_cast<uint64_t>(key.owner), static_cast<uint64_t>(key.enchantment),
        key.health, key.charge.value_or(-1.f), static_cast<uint64_t>(key.poison), key.poisonCount, key.soul,
        std::hash<std::string>{}(key.name));
}

void Containers::CloseGift()
{
    auto* ui = UI::Get();
    auto* queue = UIMessageQueue::Get();
    // Only case 3 in 92ED20 completes the latent gift callback.
    if (ui && queue && ui->GetMenuOpen("GiftMenu"))
        queue->AddMessage("GiftMenu", UIMessage::kHide, nullptr);
}

std::string Containers::ItemName(ItemId aItem)
{
    if (auto* base = TESForm::GetById(static_cast<uint32_t>(aItem)))
        if (const auto* name = base->GetName())
            return name;
    return {};
}

void Containers::Notify(std::string_view aMessage)
{
    Utils::ShowHudMessage(std::string(aMessage));
}

void MenuReader(bool aBegin)
{
    if (aBegin)
        ++s_readers;
    else
        --s_readers;
}

void ForgetHolderMenu()
{
    // An in-flight UI pass still owes its matching end, even across a native load.
    s_watched = 0;
    s_waiting = false;
}

bool ReadingMenu()
{
    return s_readers.load() != 0;
}

bool CanEditPlayerBag()
{
    if (ReadingMenu())
    {
        s_waiting = true;
        return false;
    }
    if (!ReadingItems())
        return true;
    const auto* ui = UI::Get();
    const auto handle = s_watched.load();
    if (!handle || !ui || ui->numItemMenus != 1)
        return false;
    return (ui->GetMenuOpen("ContainerMenu") && handle == ContainerMenu::GetTargetRefHandle()) ||
           (ui->GetMenuOpen("BarterMenu") && handle == BarterMenu::GetTargetRefHandle());
}

bool PlayerBagAvailable()
{
    return s_waiting && !ReadingMenu() && CanEditPlayerBag() && s_waiting.exchange(false);
}

HolderInput OpenHolderMenu(uint32_t aHandle)
{
    const auto form = aHandle ? TESObjectREFR::FormIdByHandle(aHandle) : 0;
    s_watched = form ? aHandle : 0;
    if (!form)
        return {}; // A failed resolution closes the previous target too.
    return {{form, aHandle, TESObjectREFR::ActorIdByHandle(aHandle) == form}};
}

std::optional<TrainingBill> TrainingCharge(const TESObjectREFR* apPayer, const TESObjectREFR* apTarget,
                                           const void* apCaller)
{
    static const auto* payment = Engine::CallReturn(52667, SkyrimRuntime::TrainingPaymentReturn, 37511);
    if (!payment || apCaller != payment)
        return {};
    const auto* player = PlayerCharacter::Get();
    if (!player || apPayer != player || !apTarget || apTarget == player || apTarget->formType != FormType::Character)
        return {};
    return TrainingBill{{apTarget->formID, apTarget->GetHandle().handle.iBits, true}, player->GetGoldAmount()};
}

int32_t PaidGold(const TrainingBill& aBill, uint32_t aCost)
{
    const auto* player = PlayerCharacter::Get();
    if (!player || aCost > INT32_MAX || aBill.before < 0)
        return 0;
    const auto after = player->GetGoldAmount();
    return after < 0 ? 0 : std::clamp(aBill.before - after, 0, static_cast<int32_t>(aCost));
}

HolderSelection SelectHolderItem(const TESObjectREFR* apFrom, const TESObjectREFR* apTo, const TESBoundObject* apBase,
                                 ExtraDataList* apList, int32_t aCount, ITEM_REMOVE_REASON aReason)
{
    const auto* player = PlayerCharacter::Get();
    const auto* ui = UI::Get();
    if (!player || !apFrom || !apTo || !apBase || (apFrom == player) == (apTo == player) ||
        aReason == ITEM_REMOVE_REASON::kDropping || aReason == ITEM_REMOVE_REASON::kSelling)
        return {};
    if (MovingPlayerStack(apFrom->formID, apTo->formID, apBase->formID) ||
        MovingAlias(apFrom->formID, apTo->formID, apBase->formID) || !ui)
        return {};
    const bool store = apFrom == player;
    const auto* holder = store ? apTo : apFrom;
    const bool gift = aReason == ITEM_REMOVE_REASON::kStoreInContainer && holder->formType == FormType::Character &&
                      ui->GetMenuOpen("GiftMenu");
    if (!gift && !ui->GetMenuOpen("ContainerMenu"))
        return {};
    const auto handle = gift ? holder->GetHandle().handle.iBits : ContainerMenu::GetTargetRefHandle();
    if (!handle || holder->GetHandle().handle.iBits != handle)
        return {};

    const HolderMenu menu{holder->formID, handle, holder->formType == FormType::Character};
    auto stack = aCount > 0 ? Stack(*apBase, apList) : std::nullopt;
    if (!stack)
        return {true, HolderInput{.menu = menu, .unreadable = true}};
    stack->count = aCount;
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kRemove) == HolderReason::Remove);
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kSteal) == HolderReason::Steal);
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kStoreInContainer) == HolderReason::Container);
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kStoreInTeammate) == HolderReason::Teammate);
    const HolderAction action{store, static_cast<HolderReason>(aReason), gift};
    return {true, HolderInput{menu, HolderMove{action, std::move(*stack)}}};
}
} // namespace Coop::Native
