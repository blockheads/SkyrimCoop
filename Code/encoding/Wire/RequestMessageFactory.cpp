#include <Wire/RequestMessageFactory.h>

#include <array>

namespace
{
using Extractor = std::function<std::unique_ptr<RequestMessage>(Wire::Buffer::Reader& aReader)>;

// Each opcode's decoder, filled once from the message list.
const std::array<Extractor, kRequestOpcodeMax> s_clientMessageExtractor = []
{
    std::array<Extractor, kRequestOpcodeMax> extractors;
    RequestMessageFactory::Visit(
        [&extractors](auto& aMeta)
        {
            using T = std::remove_reference_t<decltype(aMeta)>::Type;
            extractors[T::Opcode] = [](Wire::Buffer::Reader& aReader)
            {
                auto pMessage = std::make_unique<T>();
                pMessage->DeserializeRaw(aReader);
                return CastUnique<RequestMessage>(std::move(pMessage));
            };
            return false;
        });
    return extractors;
}();
} // namespace

std::unique_ptr<RequestMessage> RequestMessageFactory::Extract(Wire::Buffer::Reader& aReader) const noexcept
{
    uint64_t data = 0;
    if (!aReader.ReadBits(data, sizeof(RequestOpcode) * 8) || data >= kRequestOpcodeMax) [[unlikely]]
        return {nullptr};

    const auto opcode = static_cast<RequestOpcode>(data);
    auto pMessage = s_clientMessageExtractor[opcode](aReader);
    // A short read or a bad count: drop the message rather than act on zeros.
    if (aReader.Failed()) [[unlikely]]
        return {nullptr};
    return pMessage;
}
