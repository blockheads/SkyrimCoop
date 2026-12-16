#include <algorithm>
#include <join/rules/Arrival.h>
#include <join/rules/Picker.h>
#include <join/rules/Talents.h>
#include <utility>

namespace Coop
{
namespace
{
const Character* FindRecord(std::span<const Character> aRecords, CharacterId aId)
{
    const auto it = std::ranges::find(aRecords, aId, &Character::id);
    return it == aRecords.end() ? nullptr : &*it;
}

std::optional<PickRow> Preview(const Catalogue& aOffer, const Character& aRecord, CharacterSourceRow aSource)
{
    auto label = DescribeCharacter(aRecord);
    if (!label)
        return {};
    // Resolve against the original catalogue even if another import already replaced the host's row.
    if (aRecord.lastWorld == aOffer.story)
    {
        const auto saved = std::ranges::find(aOffer.records, aRecord.id, &CharacterLabel::id);
        if (saved != aOffer.records.end())
            return PickRow{*saved, CharacterSourceRow::Host};
    }
    return PickRow{std::move(*label), aSource};
}

void Offer(std::vector<PickRow>& aRows, PickRow aRow, bool aKeepBoth = false)
{
    const auto existing =
        std::ranges::find_if(aRows, [&](const PickRow& row) { return row.shown.id == aRow.shown.id; });
    if (existing == aRows.end())
        return aRows.push_back(std::move(aRow));
    if (!aKeepBoth || *existing == aRow)
    {
        *existing = std::move(aRow);
        return;
    }

    // Order the two playable versions by level. The portable one stays first on a tie.
    if (aRow.shown.level > existing->shown.level)
        std::swap(*existing, aRow);
    aRows.insert(existing + 1, std::move(aRow));
}
} // namespace

CatalogueEntry ListCharacter(size_t aCount, std::optional<CharacterLabel> aLabel)
{
    if (aCount >= Catalogue::kMaxRecords)
        return {{}, true};
    const bool full = aLabel && aCount + 1 == Catalogue::kMaxRecords;
    return {std::move(aLabel), full};
}

std::optional<CharacterLabel> DescribeCharacter(const Character& aRecord)
{
    if (!aRecord.sheet || !ValidCharacter(aRecord) || !CanApplyTalents(*aRecord.sheet))
        return {};
    return CharacterLabel{aRecord.id, aRecord.sheet->name, aRecord.sheet->level};
}

std::vector<PickRow> Choices(const Catalogue& aOffer, std::span<const Character> aLocal, const Character* apCurrent,
                             const Character* apCreated)
{
    std::vector<PickRow> rows;
    rows.reserve(aOffer.records.size() + aLocal.size() + 2);
    for (const auto& label : aOffer.records)
        rows.push_back({label, CharacterSourceRow::Host});
    const Character* portable{};
    for (const auto& record : aLocal)
    {
        auto row = Preview(aOffer, record, CharacterSourceRow::Local);
        if (!row)
            continue;
        Offer(rows, std::move(*row));
        if (apCurrent && record.id == apCurrent->id)
            portable = &record;
    }
    if (apCurrent)
    {
        if (auto row = Preview(aOffer, *apCurrent, CharacterSourceRow::Current))
        {
            const bool different = portable && (portable->lastWorld != apCurrent->lastWorld ||
                                                portable->sheet != apCurrent->sheet || portable->bag != apCurrent->bag);
            Offer(rows, std::move(*row), different);
        }
    }
    if (apCreated)
    {
        if (auto row = Preview(aOffer, *apCreated, CharacterSourceRow::Created))
            Offer(rows, std::move(*row));
    }
    return rows;
}

std::optional<Selection> Pick(const PickRow& aRow, const Catalogue& aOffer, std::span<const Character> aLocal,
                              const Character* apCurrent, const Character* apCreated)
{
    Selection pick{aOffer.world, aRow.shown};
    const Character* record{};
    switch (aRow.source)
    {
    case CharacterSourceRow::Host:
        if (std::ranges::find(aOffer.records, aRow.shown) == aOffer.records.end())
            return {};
        return pick;
    case CharacterSourceRow::Current:
        record = apCurrent;
        break;
    case CharacterSourceRow::Created:
        record = apCreated;
        break;
    case CharacterSourceRow::Local:
        record = FindRecord(aLocal, aRow.shown.id);
        break;
    }
    if (!record || Preview(aOffer, *record, aRow.source) != aRow)
        return {};
    const auto& sheet = record->sheet;
    if (!sheet)
        return {};
    pick.carried = Import{record->lastWorld, record->bag, *sheet};
    return pick;
}

std::optional<Character> Identify(const Selection& aPick, uint64_t aAccount, ActorLife aBody,
                                  std::span<const Character> aSaved)
{
    if (!aAccount || aPick.shown.id == CharacterId{})
        return {};
    const auto* stored = FindRecord(aSaved, aPick.shown.id);
    if (stored && stored->account != aAccount)
        return {};
    if (aPick.carried)
    {
        const auto& carried = *aPick.carried;
        Character record{aPick.shown.id, aBody, carried.bag, carried.from, 0, true, aAccount, carried.sheet};
        return DescribeCharacter(record) == aPick.shown ? std::optional(std::move(record)) : std::nullopt;
    }
    if (!stored || DescribeCharacter(*stored) != aPick.shown)
        return {};
    Character selected = *stored;
    selected.body = aBody;
    return selected;
}

PickStep DecidePick(const Catalogue& aOffered, const Selection& aPick, const std::optional<Character>& aRecord,
                    const std::optional<Character>& aPreview)
{
    // A saved row the player really saw can become unavailable while the picker is open.
    const bool listed = std::ranges::find(aOffered.records, aPick.shown) != aOffered.records.end();
    if (!aPick.carried && !listed)
        return PickStep::Unavailable;
    if (!aRecord)
        return !aPick.carried ? PickStep::Refresh : PickStep::Unavailable;
    if (!aPreview)
        return listed ? PickStep::Refresh : PickStep::Occupied;
    return DescribeCharacter(*aPreview) == aPick.shown ? PickStep::Enter : PickStep::Refresh;
}
} // namespace Coop
