#include <algorithm>
#include <join/Images.h>
#include <join/rules/Arrival.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Restore.h>
#include <join/rules/SaveRequests.h>
#include <utility>
#include <vector>

namespace Coop
{
namespace
{
std::string EncodeRecords(const WorldSave& aWorld, size_t aLimit)
{
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    Wire::Write(writer, aWorld);
    // Avoid making a second large copy of an encoding we will discard.
    return writer.Size() <= aLimit ? bytes.ToString(writer.Size()) : std::string{};
}
} // namespace

std::string WriteRecords(const WorldSave& aWorld)
{
    return EncodeRecords(aWorld, std::string::npos);
}

// Only at a host save or departure. Never reach into the game from the native save callback.
PartyWrite WriteParty(const SaveAccess& aAccess, size_t aLimit)
{
    if (!aAccess.records || aAccess.records->empty())
        return {};
    const auto limit = std::min<size_t>(aLimit, kMaxCoSaveRecordSize);
    const bool fits = aAccess.records->size() <= limit;
    if (fits && aAccess.samples.empty())
        return {aAccess.records};
    auto party = ReadRecords(*aAccess.records);
    if (!party || party->key.world != WorldId{aAccess.world})
        return {};
    const auto encode = [&](bool aOmitted) -> PartyWrite {
        auto bytes = EncodeRecords(*party, limit);
        if (bytes.empty())
            return {};
        return {std::make_shared<const std::string>(std::move(bytes)), aOmitted};
    };

    // Age the report exactly once. If the new places do not fit, undo only the movement.
    std::vector<std::optional<Location>> prior;
    prior.reserve(party->characters.size());
    for (const auto& character : party->characters)
        prior.push_back(character.position);
    if (ApplyGuestSamples(*party, aAccess.samples))
    {
        if (auto current = encode(false); current.bytes)
            return current;

        bool changed = false;
        for (size_t i = 0; i < prior.size(); ++i)
        {
            auto& position = party->characters[i].position;
            changed = changed || position != prior[i];
            position = prior[i];
        }
        if (changed)
        {
            if (auto previous = encode(true); previous.bytes)
                return previous;
        }
    }
    else if (fits)
        return {aAccess.records};

    // Keep or drop the entire prior set. Never fall back to unaged records on failure.
    if (std::ranges::none_of(prior, [](const auto& place) { return place.has_value(); }))
        return {};
    for (auto& character : party->characters)
        character.position.reset();
    return encode(true);
}

std::optional<WorldSave> ReadRecords(std::string_view aBytes)
{
    Wire::Buffer::Reader reader(aBytes);
    WorldSave result;
    Wire::Read(reader, result);
    if (reader.Failed() || reader.BitsLeft() >= 8 || !ValidSave(result))
        return {};
    return result;
}

std::optional<WorldSave> ReadRecords(const NativeSave& aFiles)
{
    const auto section = ReadCoSave(aFiles.coSave);
    return section ? ReadRecords(*section) : std::nullopt;
}

namespace
{
// The digest always binds the game, the co-save and the private records, whichever encoding was used.
std::optional<SaveTransfer::SaveFiles> Project(const SaveTransfer::Image& aWorld, std::string_view aRecord)
{
    auto pair = SaveTransfer::Unpack(aWorld.Data);
    if (!pair || pair->Game.empty())
        return {};
    auto container = ProjectCoSave(pair->CoSave, aRecord);
    if (!container)
        return {};
    pair->CoSave = std::move(*container);
    return pair;
}

std::string_view Prefix(const SharedImage& aBase)
{
    return aBase ? std::string_view(aBase->Data) : std::string_view{};
}
} // namespace

std::optional<SaveTransfer::Stream> PrepareImage(const PrivateImage& aTarget, const SharedImage& aBase)
{
    if (!aTarget.world)
        return {};
    const auto files = Project(*aTarget.world, aTarget.records);
    if (!files)
        return {};
    auto data = SaveTransfer::Pack(*files);
    if (data.empty())
        return {};
    const auto digest = SaveTransfer::Digest(data);
    // An empty game in a difference stream means the guest already has the complete shared pair.
    if (aBase && aBase->Id == aTarget.world->Id)
        data = SaveTransfer::Pack({{}, aTarget.records});
    auto encoded = SaveTransfer::Encode(data, Prefix(aBase));
    if (encoded.empty() || encoded.size() > SaveTransfer::kMaxSave)
        return {};
    return SaveTransfer::Stream{digest, aBase ? aBase->Id : std::string{}, static_cast<uint32_t>(data.size()),
                                std::move(encoded)};
}

std::optional<OpenedImage> OpenImage(const SaveTransfer::Stream& aStream, const SharedImage& aBase)
{
    if (aStream.Base != (aBase ? aBase->Id : std::string{}))
        return {};
    const auto data = SaveTransfer::Decode(aStream.Data, Prefix(aBase), aStream.Size);
    if (!data)
        return {};
    auto pair = SaveTransfer::Unpack(*data);
    if (!pair)
        return {};
    const bool reused = pair->Game.empty();
    if (reused)
    {
        if (!aBase)
            return {};
        pair = Project(*aBase, pair->CoSave);
        if (!pair)
            return {};
        const auto full = SaveTransfer::Pack(*pair);
        if (full.empty() || SaveTransfer::Digest(full) != aStream.Save)
            return {};
    }
    else if (SaveTransfer::Digest(*data) != aStream.Save)
        return {};
    NativeSave files{std::move(pair->Game), std::move(pair->CoSave)};
    auto shared = reused ? aBase : ShareWorld(files);
    if (!shared)
        return {};
    return OpenedImage{std::move(files), std::move(shared), reused};
}

DecodedWorld OpenWorld(const SaveTransfer::Stream& aStream, const SharedImage& aBase)
{
    if (aStream.Base != (aBase ? aBase->Id : std::string{}))
        return {};
    if (aBase && SaveTransfer::Digest(aBase->Data) != aBase->Id)
        return {.invalidBase = true};
    auto bytes = SaveTransfer::Decode(aStream.Data, Prefix(aBase), aStream.Size);
    if (!bytes || SaveTransfer::Digest(*bytes) != aStream.Save)
        return {};
    const auto pair = SaveTransfer::Unpack(*bytes);
    if (!pair || pair->Game.empty() || WithoutParty(pair->CoSave) != pair->CoSave)
        return {};
    return {std::make_shared<const SaveTransfer::Image>(aStream.Save, std::move(*bytes))};
}
} // namespace Coop
