#include <Wire/NotifyMessageFactory.h>

#include <array>

namespace
{
using Extractor = std::function<std::unique_ptr<NotifyMessage>(Wire::Buffer::Reader& aReader)>;

// Each opcode's decoder, filled once from the message list.
const std::array<Extractor, kNotifyOpcodeMax> s_serverMessageExtractor = []
{
    std::array<Extractor, kNotifyOpcodeMax> extractors;
    NotifyMessageFactory::Visit(
        [&extractors](auto& aMeta)
        {
            using T = std::remove_reference_t<decltype(aMeta)>::Type;
            extractors[T::Opcode] = [](Wire::Buffer::Reader& aReader)
            {
                auto pMessage = std::make_unique<T>();
                pMessage->DeserializeRaw(aReader);
                return CastUnique<NotifyMessage>(std::move(pMessage));
            };
            return false;
        });
    return extractors;
}();
} // namespace

std::unique_ptr<NotifyMessage> NotifyMessageFactory::Extract(Wire::Buffer::Reader& aReader) const noexcept
{
    uint64_t data = 0;
    if (!aReader.ReadBits(data, sizeof(NotifyOpcode) * 8) || data >= kNotifyOpcodeMax) [[unlikely]]
        return {nullptr};

    const auto opcode = static_cast<NotifyOpcode>(data);
    auto pMessage = s_serverMessageExtractor[opcode](aReader);
    // A short read or a bad count: drop the message rather than act on zeros.
    if (aReader.Failed()) [[unlikely]]
        return {nullptr};
    return pMessage;
}
