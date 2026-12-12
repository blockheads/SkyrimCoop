#include <join/Images.h>
#include <join/rules/Arrival.h>

namespace Coop
{
std::string WriteRecords(const WorldSave& aWorld)
{
    Wire::Buffer bytes;
    Wire::Buffer::Writer writer(&bytes);
    Wire::Write(writer, aWorld);
    return bytes.ToString(writer.Size());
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

std::optional<SaveTransfer::Stream> PrepareImage(const std::string& aGame, const WorldSave& aGuest)
{
    if (!ValidSave(aGuest) || aGame.empty())
        return {};
    const auto image = SaveTransfer::MakeImage({aGame, WriteRecords(aGuest)});
    if (!image)
        return {};
    auto bytes = SaveTransfer::Encode(image->Data);
    if (bytes.empty() || bytes.size() > SaveTransfer::kMaxSave)
        return {};
    return SaveTransfer::Stream{image->Id, {}, static_cast<uint32_t>(image->Data.size()), std::move(bytes)};
}

std::optional<NativeSave> OpenImage(const SaveTransfer::Stream& aStream, const EntryStatus& aExpected)
{
    if (aStream.Save != aExpected.digest || !aStream.Base.empty())
        return {};
    const auto decoded = SaveTransfer::Decode(aStream.Data, {}, aStream.Size);
    if (!decoded || SaveTransfer::Digest(*decoded) != aExpected.digest)
        return {};
    auto pair = SaveTransfer::Unpack(*decoded);
    if (!pair || pair->Game.empty())
        return {};
    return NativeSave{std::move(pair->Game), std::move(pair->CoSave)};
}
} // namespace Coop
