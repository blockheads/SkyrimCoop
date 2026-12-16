#pragma once
#include <Messages/AdmissionMessages.h>
#include <Wire/Archive.h>

namespace Coop::Admission
{
[[nodiscard]] inline bool Read(std::span<const uint8_t> aData, auto& aMessage)
{
    if (aData.size() > size_t{8} * 1024 * 1024)
        return false;
    Wire::Buffer::Reader reader(aData);
    Wire::Read(reader, aMessage);
    return !reader.Failed() && reader.BitsLeft() < 8 && aMessage.version == kProtocol;
}
} // namespace Coop::Admission
