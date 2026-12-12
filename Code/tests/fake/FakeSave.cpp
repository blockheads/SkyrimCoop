#include <fake/FakeSave.h>
#include <join/rules/CoSaveFiles.h>
#include <random>

namespace Coop::Tests
{
bool FakeSave::Save(SaveKey aKey, const std::string& aRecords)
{
    ++saves;
    key = aKey;
    if (refuse)
        return false;
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    Wire::WriteArchive{writer}(Wire::List(inventory.bag, 65536), Wire::List(inventory.objects, 65536),
                               Wire::List(inventory.stacks, 65536));
    // SKSE 2.3.1 header and a second plugin's record. A bare WRLD cannot be loaded as a co-save.
    static constexpr char base[] = "SKSE\x01\0\0\0\x10\0\x03\x02\x80\x06\x07\x01\x01\0\0\0"
                                   "TEST\x01\0\0\0\x18\0\0\0"
                                   "DATA\x01\0\0\0\x0c\0\0\0"
                                   "other plugin";
    auto container = ProjectCoSave(std::string_view(base, sizeof(base) - 1), aRecords);
    if (!container)
        return false;
    saved = {bytes.ToString(writer.Size()), std::move(*container)};
    // Opaque game data large enough to need several real compressed pieces.
    std::mt19937 random(static_cast<std::mt19937::result_type>(aKey.action));
    for (int i = 0; i < 110000; ++i)
        saved.game.push_back(static_cast<char>(random() & 255U));
    if (onSave)
        onSave();
    return true;
}

LoadResult FakeSave::Load(SaveKey aKey, const NativeSave& aFiles)
{
    ++loads;
    key = aKey;
    loaded = aFiles;
    if (result == LoadResult::Loaded)
        FinishLoad();
    return result;
}

bool FakeSave::ApplyCharacter(const CharacterSheet& aSelected)
{
    ++characters;
    sheet = aSelected;
    return true;
}

EquipmentRead FakeSave::Equipment()
{
    if (inventory.reader)
        return {EquipmentAccess::Busy};
    return {EquipmentAccess::Observed, inventory.bag};
}

EquipmentAccess FakeSave::Unequip(const Quantity& aWorn)
{
    ++equipmentCalls;
    if (refuseEquipment)
        return EquipmentAccess::Issued;
    auto carried = aWorn.item;
    carried.worn = carried.wornLeft = carried.cannotWear = false;
    inventory.bag.erase(aWorn.item);
    inventory.bag[carried] += aWorn.count;
    return EquipmentAccess::Issued;
}

EquipmentAccess FakeSave::Supply(const Quantity& aCarried, const Quantity& aWorn)
{
    ++equipmentCalls;
    if (!refuseEquipment)
        inventory.Adjust(aCarried.item, aCarried.count, aWorn.count - aCarried.count);
    return EquipmentAccess::Issued;
}

EquipmentAccess FakeSave::Equip(const Quantity& aCarried, const Quantity& aWorn)
{
    ++equipmentCalls;
    if (refuseEquipment)
        return EquipmentAccess::Issued;
    auto& count = inventory.bag.at(aCarried.item);
    count -= aWorn.count;
    if (!count)
        inventory.bag.erase(aCarried.item);
    inventory.bag[aWorn.item] += aWorn.count;
    return EquipmentAccess::Issued;
}

bool FakeSave::ApplyPersonal(const PersonalState& aState)
{
    ++personal;
    whenPersonal = inventory.bag;
    sheet->personal = aState;
    return !refusePersonal;
}

void FakeSave::FinishLoad()
{
    Wire::Buffer::Reader reader(loaded.game);
    inventory.bag.clear();
    inventory.objects.clear();
    inventory.held.reset();
    actors.actors.clear();
    Wire::ReadArchive{reader}(Wire::List(inventory.bag, 65536), Wire::List(inventory.objects, 65536),
                              Wire::List(inventory.stacks, 65536));
    inherited = inventory.bag;
}
} // namespace Coop::Tests
