#include <cstddef>
#include <join/rules/CoSaveFiles.h>
#include <set>

namespace Coop
{
namespace
{
// SKSE 2.3.1 Serialization.cpp Header contains "SKSE", format, packed SKSE, packed runtime and plugin count.
constexpr uint32_t kFormatVersion = 1;
constexpr size_t kPluginCountOffset = 16;
constexpr size_t kFileHeader = 20;
constexpr size_t kBlockHeader = 12;

// All fields are little-endian UInt32. A record can start at any byte after the preceding payload.
uint32_t Word(std::string_view aHeader, size_t aOffset)
{
    uint32_t value{};
    for (unsigned shift = 0; shift < 32; shift += 8)
        value |= uint32_t{static_cast<unsigned char>(aHeader[aOffset++])} << shift;
    return value;
}

void WriteWord(std::string& aFile, uint32_t aValue)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        aFile.push_back(static_cast<char>((aValue >> shift) & 0xff));
}

// PluginHeader holds UID, record count and bytes including record headers.
// ChunkHeader holds type, version and payload bytes only.
struct Block
{
    uint32_t tag;
    uint32_t countOrVersion;
    std::string_view data;
};

std::optional<Block> TakeBlock(std::string_view& aRemaining)
{
    if (aRemaining.size() < kBlockHeader)
        return {};
    const auto length = Word(aRemaining, 8);
    if (length > aRemaining.size() - kBlockHeader)
        return {};
    const Block block{Word(aRemaining, 0), Word(aRemaining, 4), aRemaining.substr(kBlockHeader, length)};
    aRemaining.remove_prefix(kBlockHeader + length);
    return block;
}

struct Sections
{
    std::string_view before;
    std::string_view after;
    uint32_t otherPlugins{};
    std::optional<std::string_view> world;
};

std::optional<Sections> Inspect(std::string_view aFile)
{
    if (aFile.size() < kFileHeader || !aFile.starts_with("SKSE") || Word(aFile, 4) != kFormatVersion)
        return {};
    const auto count = Word(aFile, kPluginCountOffset);
    auto remaining = aFile.substr(kFileHeader);
    // HandleSaveGlobalData writes a plugin header only if it has at least one record.
    if (count > remaining.size() / (2 * kBlockHeader))
        return {};
    Sections sections{remaining};
    std::set<uint32_t> plugins;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto bytesFromPlugin = remaining.size();
        const auto plugin = TakeBlock(remaining);
        if (!plugin || !plugins.insert(plugin->tag).second)
            return {};
        auto [id, records, data] = *plugin;
        if (!records || records > data.size() / kBlockHeader)
            return {};
        if (id == kCoSavePluginId)
        {
            sections.before.remove_suffix(bytesFromPlugin);
            sections.after = remaining;
        }
        else
            ++sections.otherPlugins;

        for (uint32_t j = 0; j < records; ++j)
        {
            const auto record = TakeBlock(data);
            if (!record || record->data.size() > kMaxCoSaveRecordSize)
                return {};
            // SKSE itself repeats record types, including empty REGE records. Only our WRLD is singular.
            if (id != kCoSavePluginId || record->tag != kWorldRecordType)
                continue;
            if (sections.world || record->countOrVersion != kWorldRecordVersion || record->data.empty())
                return {};
            sections.world = record->data;
        }
        if (!data.empty())
            return {};
    }
    if (!remaining.empty())
        return {};
    return sections;
}
} // namespace

std::optional<std::string_view> ReadCoSave(std::string_view aContainer)
{
    const auto sections = Inspect(aContainer);
    return sections ? sections->world : std::nullopt;
}

std::optional<std::string> WithoutParty(std::string_view aContainer)
{
    const auto sections = Inspect(aContainer);
    if (!sections)
        return {};
    std::string result(aContainer.substr(0, kPluginCountOffset));
    WriteWord(result, sections->otherPlugins);
    result += sections->before;
    result += sections->after;
    return result;
}

std::optional<std::string> ProjectCoSave(std::string_view aContainer, std::string_view aRecords)
{
    if (aRecords.empty() || aRecords.size() > kMaxCoSaveRecordSize)
        return {};
    const auto sections = Inspect(aContainer);
    if (!sections || sections->otherPlugins == UINT32_MAX)
        return {};

    std::string result;
    const auto kept = sections->before.size() + sections->after.size();
    const auto added = kFileHeader + 2 * kBlockHeader + aRecords.size();
    if (added > result.max_size() || kept > result.max_size() - added)
        return {};
    result.reserve(kept + added);
    result += aContainer.substr(0, kPluginCountOffset);
    WriteWord(result, sections->otherPlugins + 1);
    result += sections->before;
    WriteWord(result, kCoSavePluginId);
    WriteWord(result, 1);
    WriteWord(result, static_cast<uint32_t>(kBlockHeader + aRecords.size()));
    WriteWord(result, kWorldRecordType);
    WriteWord(result, kWorldRecordVersion);
    WriteWord(result, static_cast<uint32_t>(aRecords.size()));
    result += aRecords;
    result += sections->after;
    return result;
}
} // namespace Coop
