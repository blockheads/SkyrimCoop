#include <Wire/Archive.h>
#include <join/PortableRecord.h>
#include <join/SaveTransfer.h>
#include <join/rules/Arrival.h>

namespace Coop
{
namespace
{
constexpr size_t kDigestSize = 32;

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
    if (!aCharacter.account || !ValidCharacter(aCharacter))
        return {};
    // Wire bounds lists on read and can shorten strings on write. Never replace a snapshot
    // unless the bounded encoding reproduces every field.
    Wire::Buffer buffer(kMaxPortableBytes - kDigestSize);
    Wire::Buffer::Writer writer(buffer.First(buffer.GetSize()));
    Wire::Write(writer, kPortableVersion);
    Wire::Write(writer, aCharacter);
    auto bytes = buffer.ToString(writer.Size());
    Character decoded;
    if (!Decode(bytes, decoded) || decoded != aCharacter)
        return {};
    bytes += SaveTransfer::Digest(bytes);
    return bytes;
}
} // namespace Coop
