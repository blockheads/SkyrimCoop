#include <core/PlayerOwn.h>
#include <core/CharacterRecords.h>

#include <Wire/Serialization.h>

#include <spdlog/spdlog.h>
#include <limits>

using Wire::Serialization;

void CharacterRecords::SetStorySpell(const GameId& acSpell, bool aAdded) noexcept
{
    m_storySpells[acSpell] = aAdded;
}

void CharacterRecords::ApplyStorySpells(PlayerRecord& aRecord) const noexcept
{
    for (const auto& [cSpell, cAdded] : m_storySpells)
    {
        std::erase(aRecord.Spells, cSpell);
        if (cAdded)
            aRecord.Spells.push_back(cSpell);
    }
}

void CharacterRecords::Put(PlayerRecord aRecord) noexcept
{
    const uint64_t cId = aRecord.CharacterId;
    if (!cId)
        return;
    if (const auto it = m_records.find(cId); it != m_records.end())
    {
        aRecord.WorldSpace = it->second.WorldSpace;
        aRecord.Cell = it->second.Cell;
        aRecord.Position = it->second.Position;
    }
    m_received.erase(cId);
    m_records.insert_or_assign(cId, std::move(aRecord));
}

void CharacterRecords::Put(PlayerRecord aRecord, Clock::time_point aReceived) noexcept
{
    const uint64_t cId = aRecord.CharacterId;
    Put(std::move(aRecord));
    if (cId)
        m_received.insert_or_assign(cId, aReceived);
}

namespace
{
// A record before version 5: its key, "<account>" or "<account>/<n>", is its account and, hashed (FNV-1a), its id.
void FromKey(PlayerRecord& aRecord) noexcept
{
    uint64_t id = 0xCBF29CE484222325ull;
    for (const char cByte : aRecord.Account)
        id = (id ^ static_cast<uint8_t>(cByte)) * 0x100000001B3ull;
    aRecord.CharacterId = id;
    if (const auto cSlash = aRecord.Account.find('/'); cSlash != std::string::npos)
        aRecord.Account.resize(cSlash);
}

float SecondsBetween(CharacterRecords::Clock::time_point aFrom, CharacterRecords::Clock::time_point aTo) noexcept
{
    return aTo > aFrom ? std::chrono::duration<float>(aTo - aFrom).count() : 0.f;
}
} // namespace

void CharacterRecords::Settle(uint64_t aId, Clock::time_point aNow) noexcept
{
    const auto cReceived = m_received.find(aId);
    if (cReceived == m_received.end())
        return;
    if (const auto it = m_records.find(aId); it != m_records.end())
        PlayerOwn::Age(it->second.Own, SecondsBetween(cReceived->second, aNow));
    m_received.erase(cReceived);
}

const PlayerRecord* CharacterRecords::Find(uint64_t aId) const noexcept
{
    const auto it = m_records.find(aId);
    return it == m_records.end() ? nullptr : &it->second;
}

void CharacterRecords::Remove(uint64_t aId) noexcept
{
    m_records.erase(aId);
    m_received.erase(aId);
}

void CharacterRecords::SetPlace(uint64_t aId, const GameId& acWorldSpace, const GameId& acCell,
                                const std::array<float, 3>& acPosition) noexcept
{
    const auto it = m_records.find(aId);
    if (it == m_records.end())
        return;
    it->second.WorldSpace = acWorldSpace;
    it->second.Cell = acCell;
    it->second.Position = acPosition;
}

// The count, then each record with its size first: a reader skips what it cannot read.
std::string CharacterRecords::Encode(Clock::time_point aNow) const noexcept
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Serialization::WriteVarInt(writer, m_records.size());
    for (const auto& [cKey, cRecord] : m_records)
    {
        Wire::Buffer one;
        Wire::Buffer::Writer recordWriter(&one);
        if (const auto cReceived = m_received.find(cKey); cReceived != m_received.end())
        {
            PlayerRecord aged = cRecord;
            PlayerOwn::Age(aged.Own, SecondsBetween(cReceived->second, aNow));
            Wire::Write(recordWriter, aged);
        }
        else
            Wire::Write(recordWriter, cRecord);
        Serialization::WriteVarInt(writer, recordWriter.Size());
        writer.WriteBytes(std::span(one.GetData(), recordWriter.Size()));
    }
    Serialization::WriteVarInt(writer, m_storySpells.size());
    for (const auto& [cSpell, cAdded] : m_storySpells)
    {
        Wire::Write(writer, cSpell);
        Serialization::WriteBool(writer, cAdded);
    }
    return {reinterpret_cast<const char*>(buffer.GetData()), writer.Size()};
}

bool CharacterRecords::Decode(std::string_view aData, uint32_t aVersion) noexcept
{
    Clear();
    if (aVersion < 3 || aVersion > kVersion)
    {
        spdlog::warn("CharacterRecords: version {} in the co-save, this build reads {}", aVersion, kVersion);
        return false;
    }
    Wire::Buffer::Reader reader(std::span(reinterpret_cast<const uint8_t*>(aData.data()), aData.size()));
    uint64_t count = 0;
    if (!Serialization::TryReadVarInt(reader, count) || count > aData.size())
        return false;
    for (uint64_t i = 0; i < count; ++i)
    {
        uint64_t size = 0;
        if (!Serialization::TryReadVarInt(reader, size))
        {
            Clear();
            return false;
        }
        const size_t cStart = reader.GetBytePosition();
        if (reader.GetBitPosition() % 8 != 0 || cStart > aData.size() || size > aData.size() - cStart)
        {
            spdlog::warn("CharacterRecords: record {} of {} runs past the co-save's {} bytes", i + 1, count, aData.size());
            Clear();
            return false;
        }
        Wire::Buffer::Reader recordReader(std::span(reinterpret_cast<const uint8_t*>(aData.data()) + cStart, size));
        PlayerRecord record;
        Wire::Read(recordReader, record, aVersion);
        if (recordReader.Failed())
        {
            // Cut short: its own state is not applied in part (cooldowns and timed effects would be cleared).
            spdlog::warn("CharacterRecords: record {} of {} ('{}') ends early, its own state dropped", i + 1, count, record.Name);
            record.Own = {};
        }
        if (aVersion < 5)
            FromKey(record);
        Put(std::move(record));
        std::vector<uint8_t> skipped(size);
        reader.ReadBytes(skipped);
    }
    // Older version-3 co-saves end after the character list.
    if (reader.GetBytePosition() < aData.size())
    {
        uint64_t spells = 0;
        if (!Serialization::TryReadVarInt(reader, spells) || spells > (aData.size() * 8 - reader.GetBitPosition()) / 17)
        {
            Clear();
            return false;
        }
        for (uint64_t i = 0; i < spells; ++i)
        {
            uint64_t base = 0, mod = 0, added = 0;
            if (!Serialization::TryReadVarInt(reader, base) || base > std::numeric_limits<uint32_t>::max() ||
                !Serialization::TryReadVarInt(reader, mod) || mod > std::numeric_limits<uint32_t>::max() || !reader.ReadBits(added, 1))
            {
                Clear();
                return false;
            }
            m_storySpells[GameId(static_cast<uint32_t>(mod), static_cast<uint32_t>(base))] = added != 0;
        }
    }
    return true;
}

std::string CharacterRecords::EncodeOne(const PlayerRecord& acRecord) noexcept
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Serialization::WriteVarInt(writer, kVersion);
    Wire::Write(writer, acRecord);
    return {reinterpret_cast<const char*>(buffer.GetData()), writer.Size()};
}

std::optional<PlayerRecord> CharacterRecords::DecodeOne(std::string_view aData) noexcept
{
    Wire::Buffer::Reader reader(std::span(reinterpret_cast<const uint8_t*>(aData.data()), aData.size()));
    uint64_t version = 0;
    if (!Serialization::TryReadVarInt(reader, version) || version != kVersion)
        return std::nullopt;
    PlayerRecord record;
    Wire::Read(reader, record);
    if (!record.CharacterId)
        return std::nullopt;
    return record;
}
