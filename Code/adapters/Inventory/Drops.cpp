#include <Forms/FormTable.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Functions/References.h>
#include <NoCopyMove.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Drops.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/World/Loaded.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <Values/Holdings.h>
#include <mutex>
#include <set>
#include <spdlog/spdlog.h>
#include <vector>

namespace Coop::Native
{
namespace
{
// Pickup can run on a worker. No engine call under this lock, and no pointer survives a call.
std::mutex s_lock;
std::map<NativeDrop, SubjectId> s_drops;
std::set<NativeDrop> s_imageNames; // Named by NameImage: a drop's own binding replaces these.
thread_local bool s_droppingAlias{};

class PinnedDrop
{
  public:
    explicit PinnedDrop(uint32_t aHandle)
    {
        ENGINE_FUNCTION(resolve, 17201);
        if (aHandle)
            resolve(aHandle, m_ref);
    }
    NO_COPY_MOVE(PinnedDrop);
    ~PinnedDrop()
    {
        if (m_ref)
            m_ref->handleRefObject.DecRefHandle();
    }
    [[nodiscard]] TESObjectREFR* Get(uint32_t aForm = 0) const
    {
        if (!m_ref || !m_ref->IsTemporary() || (aForm && m_ref->formID != aForm) ||
            m_ref->formType != FormType::Reference || m_ref->IsDeleted() || m_ref->IsDisabled() ||
            !ItemBase(m_ref->baseForm))
            return nullptr;
        return m_ref;
    }

  private:
    TESObjectREFR* m_ref{};
};

bool Attached(const DropSite& aSite)
{
    const auto* tes = TES::Get();
    if (!tes)
        return false;
    const auto x = static_cast<int32_t>(std::floor(aSite.position[0] / 4096.f));
    const auto y = static_cast<int32_t>(std::floor(aSite.position[1] / 4096.f));
    for (const auto* cell : tes->AttachedCells())
    {
        if (!cell || !cell->IsFullyLoaded())
            continue;
        if (aSite.cell && cell->IsInterior() && cell->formID == aSite.cell)
            return true;
        int32_t gridX{}, gridY{};
        if (aSite.world && cell->worldspace && cell->worldspace->formID == aSite.world && cell->GetGrid(gridX, gridY) &&
            gridX == x && gridY == y)
            return true;
    }
    return false;
}

uint32_t Create(TESBoundObject& aBase, const DropSite& aSite)
{
    auto* manager = ModManager::Get();
    auto* cell = aSite.cell ? Cast<TESObjectCELL>(TESForm::GetById(aSite.cell)) : nullptr;
    auto* world = aSite.world ? Cast<TESWorldSpace>(TESForm::GetById(aSite.world)) : nullptr;
    if (!manager || (!cell && !world))
        return 0;
    ENGINE_FUNCTION(create, 13723);
    NiPoint3 position(glm::vec3(aSite.position[0], aSite.position[1], aSite.position[2]));
    NiPoint3 rotation(glm::vec3(aSite.rotation[0], aSite.rotation[1], aSite.rotation[2]));
    uint32_t handle{}, noRoom{};
    create(manager, handle, &aBase, &position, &rotation, cell, world, nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom),
           static_cast<char>(0), static_cast<char>(1));
    return handle;
}

bool Matches(TESObjectREFR& aRef, const Quantity& aStack)
{
    return aRef.baseForm && Stack(*aRef.baseForm, aRef.GetExtraDataList()) == aStack;
}

void Discard(TESObjectREFR& aRef)
{
    aRef.DisableImpl();
    if (!aRef.IsDeleted())
        aRef.SetDelete(true);
}

DropRead Bind(NativeDrop aRef, SubjectId aObject, bool aPending)
{
    const std::lock_guard lock(s_lock);
    const auto it = s_drops.find(aRef);
    if (aPending)
    {
        if (it == s_drops.end() || it->second != SubjectId{})
            return {};
        it->second = aObject;
    }
    else if (it != s_drops.end() && !s_imageNames.erase(aRef))
        return {};
    else
        s_drops.insert_or_assign(aRef, aObject);
    return {DropState::Bound, aRef.form};
}

DropRead Spawn(const LooseItem& aItem, const DropSite& aSite)
{
    if (!Attached(aSite))
        return {DropState::Unloaded};
    const StackBase base(aItem.item);
    if (!ItemBase(base.Get()))
        return {};
    const auto handle = Create(*base.Get(), aSite);
    const PinnedDrop made(handle);
    auto* ref = made.Get();
    if (!ref || ref->baseForm != base.Get())
        return {};
    auto* list = ref->GetExtraDataList();
    if (!list || !MakeStackList(aItem.item, aItem.count, list) || !Matches(*ref, {aItem.item, aItem.count}))
    {
        Discard(*ref);
        return {};
    }
    const auto result = Bind({ref->formID, handle}, aItem.object, false);
    if (result.state != DropState::Bound)
        Discard(*ref);
    return result;
}
} // namespace

std::optional<NativeDrop> CaptureDrop(uint32_t aHandle)
{
    if (!aHandle || s_droppingAlias)
        return {};
    const NativeDrop key{TESObjectREFR::FormIdByHandle(aHandle), aHandle};
    if (key.form < 0xff000000)
        return {};
    const std::lock_guard lock(s_lock);
    // A single drop can return through both 19689 and 40454.
    if (!s_drops.emplace(key, SubjectId{}).second)
        return {};
    return key;
}

std::optional<SubjectId> DropSubject(const TESObjectREFR& aRef)
{
    const NativeDrop key{aRef.formID, aRef.GetHandle().handle.iBits};
    const std::lock_guard lock(s_lock);
    const auto it = s_drops.find(key);
    if (it == s_drops.end())
        return {};
    return it->second;
}

TESObjectREFR* ResolveDrop(SubjectId aObject)
{
    NativeDrop key;
    {
        const std::lock_guard lock(s_lock);
        const auto it = std::ranges::find_if(s_drops, [&](const auto& aPair) { return aPair.second == aObject; });
        if (it == s_drops.end())
            return nullptr;
        key = it->first;
    }
    if (TESObjectREFR::FormIdByHandle(key.handle) != key.form)
        return nullptr;
    auto* ref = Cast<TESObjectREFR>(TESForm::GetById(key.form));
    return ref && ref->GetHandle().handle.iBits == key.handle && ref->formType == FormType::Reference &&
                   ItemBase(ref->baseForm)
               ? ref
               : nullptr;
}

size_t NameImageReferences(SubjectId (*aName)(uint32_t aForm))
{
    const auto start = std::chrono::steady_clock::now();
    std::vector<uint32_t> created;
    {
        auto& lock = FormTable::Lock();
        const BSReadLockGuard guard(lock);
        if (const auto* table = FormTable::Get())
            for (const auto& entry : *table)
                if (entry.key >= 0xff000000 && entry.value && entry.value->formType == FormType::Reference)
                    created.push_back(entry.key);
    }
    // Handles are made outside the table's lock: each id is looked up again, as any later reader would.
    size_t bound{};
    for (const auto id : created)
    {
        auto* ref = Cast<TESObjectREFR>(TESForm::GetById(id));
        if (!ref || ref->IsDeleted() || !ItemBase(ref->baseForm))
            continue;
        // A quest-created reference keeps its quest and alias name (PlacedId).
        if (const auto alias = ReadAlias(ref->extraData); alias && *alias != SubjectId{})
            continue;
        const NativeDrop key{id, ref->GetHandle().handle.iBits};
        const std::lock_guard lock(s_lock);
        if (s_drops.emplace(key, aName(id)).second && s_imageNames.insert(key).second)
            ++bound;
    }
    const auto spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    spdlog::info("Named {} of the image's {} created references in {:.2f} ms", bound, created.size(), spent);
    return bound;
}

void ForgetDrops()
{
    const std::lock_guard lock(s_lock);
    s_drops.clear();
    s_imageNames.clear();
}

std::optional<GroundStack> PlacedItems::InspectDrop(NativeDrop aRef)
{
    const PinnedDrop pin(aRef.handle);
    auto* object = pin.Get(aRef.form);
    if (!object)
        return {};
    const auto* cell = object->GetParentCellEx();
    const auto stack = Stack(*object->baseForm, object->GetExtraDataList());
    if (!cell || !stack)
        return {};
    DropSite site;
    if (cell->worldspace)
        site.world = cell->worldspace->formID;
    else
        site.cell = cell->formID;
    site.position = {object->position.x, object->position.y, object->position.z};
    site.rotation = {object->rotation.x, object->rotation.y, object->rotation.z};
    return GroundStack{*stack, site};
}

DropRead PlacedItems::PlaceDrop(const LooseItem& aItem, std::optional<NativeDrop> aOriginal)
{
    const Quantity stack{aItem.item, aItem.count};
    if (!aItem.drop || !aItem.drop->site.WellFormed() || !stack.ValidDrop())
        return {};
    const auto image = aItem.drop->image;
    if (!image && !aOriginal)
    {
        if (!InWorld())
            return {DropState::Unloaded};
        if (!stack.item.HasBinding())
            return Spawn(aItem, aItem.drop->site);
        if (ReadingItems())
            return {DropState::Unloaded};
        const ScopedSet dropping(s_droppingAlias, true);
        const auto handle = DropAlias(stack, aItem.drop->site);
        const PinnedDrop pin(handle);
        auto* ref = pin.Get();
        if (!ref || !Matches(*ref, stack))
            return {};
        return Bind({ref->formID, handle}, aItem.object, false);
    }

    NativeDrop local{};
    if (aOriginal)
        local = *aOriginal;
    else
    {
        auto* object = image >= 0xff000000 ? Cast<TESObjectREFR>(TESForm::GetById(image)) : nullptr;
        if (!object || object->IsStillLoading())
            return {DropState::Unloaded};
        local = {image, object->GetHandle().handle.iBits};
    }
    const PinnedDrop pin(local.handle);
    auto* ref = pin.Get(local.form);
    if (!ref || !Matches(*ref, {aItem.item, aItem.count}))
        return {};
    return Bind(local, aItem.object, aOriginal.has_value());
}

size_t PlacedItems::NameImage(SubjectId (*aName)(uint32_t aForm))
{
    return NameImageReferences(aName);
}

bool PlacedItems::ReleaseDrop(NativeDrop aRef, const Quantity* apWithdraw)
{
    if (apWithdraw)
    {
        const PinnedDrop pin(aRef.handle);
        auto* object = pin.Get(aRef.form);
        if (object && Matches(*object, *apWithdraw))
        {
            auto* player = PlayerCharacter::Get();
            if (player && player->grabMode && player->grabbedObject == aRef.handle)
                return false;
            if (apWithdraw->item.HasBinding())
            {
                if (!player || !InWorld() || ReadingItems() || !AliasGone(apWithdraw->item))
                    return false;
                // 40533 moves the rejected list back. Never delete or recreate a binding.
                m_original(*player, *object, apWithdraw->count);
            }
            else
                Discard(*object);
        }
    }
    const std::lock_guard lock(s_lock);
    if (const auto it = s_drops.find(aRef); it != s_drops.end() && it->second == SubjectId{})
        s_drops.erase(it);
    return true;
}
} // namespace Coop::Native
