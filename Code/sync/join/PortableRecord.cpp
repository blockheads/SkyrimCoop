#include <Wire/Archive.h>
#include <join/PortableRecord.h>
#include <join/SaveTransfer.h>
#include <join/rules/Arrival.h>
#include <join/rules/Travelers.h>

namespace Coop
{
namespace
{
constexpr size_t kDigestSize = 32;
constexpr size_t kMaxPayload = kMaxPortableBytes - kDigestSize;

bool Decode(std::string_view aPayload, Character& aCharacter)
{
    Wire::Buffer::Reader reader(aPayload);
    uint64_t version{};
    Wire::Read(reader, version);
    if (reader.Failed() || version != kPortableVersion)
        return false;
    Wire::Read(reader, aCharacter);
    return !reader.Failed() && reader.BitsLeft() < 8 && ValidCharacter(aCharacter);
}

std::optional<std::string> Encode(const Character& aCharacter, size_t aCapacity)
{
    // Wire bounds lists on read and can shorten strings on write. Never replace a snapshot
    // unless the bounded encoding reproduces every field.
    Wire::Buffer buffer(aCapacity);
    Wire::Buffer::Writer writer(buffer.First(buffer.GetSize()));
    Wire::Write(writer, kPortableVersion);
    Wire::Write(writer, aCharacter);
    auto bytes = buffer.ToString(writer.Size());
    Character decoded;
    if (!Decode(bytes, decoded))
        return {};
    // Only the world save owns a position. A portable profile never changes where a new visit starts.
    decoded.position = aCharacter.position;
    if (decoded != aCharacter)
        return {};
    bytes += SaveTransfer::Digest(bytes);
    return bytes;
}
} // namespace

std::optional<Character> DecodePortable(std::string_view aRecord)
{
    if (aRecord.size() <= kDigestSize || aRecord.size() > kMaxPortableBytes)
        return {};
    const auto payload = aRecord.substr(0, aRecord.size() - kDigestSize);
    Character result;
    if (aRecord.substr(payload.size()) != SaveTransfer::Digest(payload) || !Decode(payload, result) || !result.account)
        return {};
    return result;
}

std::optional<std::string> EncodePortable(const Character& aCharacter)
{
    if (!aCharacter.sheet || !CanWritePortable(aCharacter))
        return {};
    // Allow room for ordinary fields alongside the native blobs. Retry larger inventories at the hard limit.
    size_t estimate = size_t{64} * 1024 + aCharacter.sheet->base.size();
    for (const auto& [type, bytes] : aCharacter.sheet->personal.globals)
        estimate += bytes.size();
    if (estimate < kMaxPayload)
    {
        if (auto record = Encode(aCharacter, estimate))
            return record;
    }
    return Encode(aCharacter, kMaxPayload);
}
} // namespace Coop
