#include <core/CopyRecords.h>
#include <core/ItemsParts.h>

#include <algorithm>
#include <utility>

const RecordPart* FindPart(const RecordParts& acParts, RecordKind aKind) noexcept
{
    const auto it = std::ranges::find(acParts.Parts, aKind, &RecordPart::Kind);
    return it != acParts.Parts.end() ? &*it : nullptr;
}

std::optional<std::string> MergedPart(const RecordPart* apHeld, const RecordPart& acChange) noexcept
{
    if (acChange.Kind != RecordKind::kItems)
        return acChange.Bytes;
    ItemsPart change;
    if (!Wire::FromBytes(acChange.Bytes, change))
        return std::nullopt;
    if (change.Full)
        return acChange.Bytes;
    ItemsPart held;
    if (!apHeld || apHeld->Version + 1 != acChange.Version || !Wire::FromBytes(apHeld->Bytes, held))
        return std::nullopt;
    return Wire::ToBytes(ItemsParts::Merged(held, change));
}

std::vector<Row>& CopyRows() noexcept
{
    static std::vector<Row> s_rows;
    return s_rows;
}

void CopyRecords::Register(RecordKind aKind, Apply_t aApply, Read_t aRead)
{
    m_kinds[aKind] = {std::move(aApply), std::move(aRead)};
}

void CopyRecords::Follow(const Row& acRow)
{
    m_rows.push_back(acRow);
    auto apply = [this, cKind = acRow.Kind, cApply = acRow.Apply](uint32_t aId, const std::string& acBytes) {
        const Waiter cWaiter{aId, cKind};
        // Not here: OnSessionId applies it when its copy is made.
        const uint32_t cFormId = m_find ? m_find(aId) : 0;
        if (cFormId && cApply(cFormId, acBytes) == Applied::Later)
            m_later.insert(cWaiter);
        else
            m_later.erase(cWaiter);
        return std::vector<uint32_t>{};
    };
    m_kinds[acRow.Kind] = {std::move(apply), acRow.Read, acRow.Of};
}

RecordPart& CopyRecords::Next(uint32_t aId, RecordKind aKind, std::string aBytes)
{
    RecordPart& part = m_records[aId][aKind];
    const RecordPart cChange{aKind, part.Version + 1, std::move(aBytes)};
    // The owner's own change always follows the version it holds.
    part.Bytes = MergedPart(part.Version ? &part : nullptr, cChange).value_or(cChange.Bytes);
    part.Kind = aKind;
    part.Version = cChange.Version;
    return part;
}

void CopyRecords::Declare(uint32_t aId, RecordKind aKind, std::string aBytes)
{
    RecordPart sent{aKind, 0, aBytes};
    sent.Version = Next(aId, aKind, std::move(aBytes)).Version;
    if (m_send)
        m_send(aId, sent);
}

RecordParts CopyRecords::ReadAll(uint32_t aId, uint32_t aFormId, bool aPlayer)
{
    for (const auto& [cKind, cHow] : m_kinds)
        if (cHow.Read && (aPlayer || cHow.Of == Who::Actors))
            if (auto bytes = cHow.Read(aFormId))
                Next(aId, cKind, std::move(*bytes));
    return PartsOf(aId);
}

bool CopyRecords::Read(uint32_t aId, uint32_t aFormId, bool aPlayer, RecordKind aKind)
{
    const auto cKind = m_kinds.find(aKind);
    if (cKind == m_kinds.end() || !cKind->second.Read || (!aPlayer && cKind->second.Of == Who::Players))
        return false;
    auto bytes = cKind->second.Read(aFormId);
    // Its last declared: the record holds it.
    if (const RecordPart* cpHeld = Find(aId, aKind); !bytes || (cpHeld && cpHeld->Bytes == *bytes))
        return false;
    Declare(aId, aKind, std::move(*bytes));
    return true;
}

std::vector<RecordKind> CopyRecords::ReadEveryFrame(uint32_t aId, uint32_t aFormId, bool aPlayer)
{
    std::vector<RecordKind> declared;
    for (const Row& cRow : m_rows)
        if (!cRow.Listen && Read(aId, aFormId, aPlayer, cRow.Kind))
            declared.push_back(cRow.Kind);
    return declared;
}

void CopyRecords::Retry()
{
    // Copied: an apply that is Later again goes back in.
    for (const auto& [cId, cKind] : std::exchange(m_later, {}))
        TryApply(cId, cKind);
}

bool CopyRecords::DeclareAgain(uint32_t aId, RecordKind aKind)
{
    const RecordPart* cpHeld = Find(aId, aKind);
    if (!cpHeld)
        return false;
    Declare(aId, aKind, cpHeld->Bytes);
    return true;
}

bool CopyRecords::Take(uint32_t aId, const RecordPart& acPart)
{
    RecordPart& part = m_records[aId][acPart.Kind];
    part.Kind = acPart.Kind;
    if (acPart.Version <= part.Version)
        return false;
    auto merged = MergedPart(part.Version ? &part : nullptr, acPart);
    if (!merged)
    {
        if (m_ask)
            m_ask(aId, acPart.Kind);
        return false;
    }
    part.Version = acPart.Version;
    part.Bytes = std::move(*merged);
    TryApply(aId, acPart.Kind);
    return true;
}

void CopyRecords::OnSessionId(uint32_t aId)
{
    // Copied: applying a part changes who waits for whom.
    std::vector<Waiter> parts;
    if (const auto it = m_records.find(aId); it != m_records.end())
        for (const auto& [cKind, cPart] : it->second)
            parts.emplace_back(aId, cKind);
    if (const auto it = m_waitsFor.find(aId); it != m_waitsFor.end())
        parts.insert(parts.end(), it->second.begin(), it->second.end());
    for (const auto& [cId, cKind] : parts)
        TryApply(cId, cKind);
}

void CopyRecords::WaitFor(uint32_t aId, RecordKind aKind, uint32_t aNamed)
{
    if (aNamed && aNamed != aId)
        m_waitsFor[aNamed].insert({aId, aKind});
}

void CopyRecords::TryApply(uint32_t aId, RecordKind aKind)
{
    const Waiter cWaiter{aId, aKind};
    std::erase_if(m_waitsFor, [&](auto& aEntry) {
        aEntry.second.erase(cWaiter);
        return aEntry.second.empty();
    });
    const RecordPart* cpPart = Find(aId, aKind);
    const auto cKind = m_kinds.find(aKind);
    if (!cpPart || !cpPart->Version || cKind == m_kinds.end() || !cKind->second.Apply)
        return;
    // Its bytes copied: Apply may reach a service that declares or takes another part.
    const std::string cBytes = cpPart->Bytes;
    for (const uint32_t cNamed : cKind->second.Apply(aId, cBytes))
        if (cNamed && cNamed != aId)
            m_waitsFor[cNamed].insert(cWaiter);
}

void CopyRecords::Forget(uint32_t aId)
{
    if (const auto it = m_records.find(aId); it != m_records.end())
    {
        for (const auto& [cKind, cPart] : it->second)
        {
            std::erase_if(m_waitsFor, [&](auto& aEntry) {
                aEntry.second.erase(Waiter{aId, cKind});
                return aEntry.second.empty();
            });
            m_later.erase(Waiter{aId, cKind});
        }
        m_records.erase(it);
    }
}

void CopyRecords::Clear()
{
    m_records.clear();
    m_waitsFor.clear();
    m_later.clear();
}

const RecordPart* CopyRecords::Find(uint32_t aId, RecordKind aKind) const noexcept
{
    const auto cRecord = m_records.find(aId);
    if (cRecord == m_records.end())
        return nullptr;
    const auto cPart = cRecord->second.find(aKind);
    return cPart != cRecord->second.end() && cPart->second.Version ? &cPart->second : nullptr;
}

RecordParts CopyRecords::PartsOf(uint32_t aId) const
{
    RecordParts parts;
    if (const auto it = m_records.find(aId); it != m_records.end())
        for (const auto& [cKind, cPart] : it->second)
            if (cPart.Version)
                parts.Parts.push_back(cPart);
    return parts;
}
