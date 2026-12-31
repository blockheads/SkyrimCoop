#include <Wire/MessageFactory.h>

#include <array>
#include <utility>

namespace
{
// None for an unknown opcode, a short read or a bad count: drop the message rather than act on zeros.
template <class TFactory, class TMessage, size_t kOpcodes>
std::unique_ptr<TMessage> Decode(Wire::Buffer::Reader& aReader)
{
    using Extractor = std::unique_ptr<TMessage> (*)(Wire::Buffer::Reader&);
    // Each opcode's decoder, filled once from the message list.
    static const auto s_extractors = []
    {
        std::array<Extractor, kOpcodes> extractors{};
        TFactory::Visit(
            [&extractors](auto aMeta)
            {
                using T = decltype(aMeta)::type;
                extractors[T::Opcode] = [](Wire::Buffer::Reader& aBytes) -> std::unique_ptr<TMessage>
                {
                    auto pMessage = std::make_unique<T>();
                    pMessage->DeserializeRaw(aBytes);
                    return pMessage;
                };
                return false;
            });
        return extractors;
    }();

    uint64_t opcode = 0;
    if (!aReader.ReadBits(opcode, sizeof(std::declval<TMessage>().GetOpcode()) * 8) || opcode >= kOpcodes) [[unlikely]]
        return nullptr;
    auto pMessage = s_extractors[opcode](aReader);
    if (aReader.Failed()) [[unlikely]]
        return nullptr;
    return pMessage;
}
} // namespace

std::unique_ptr<RequestMessage> RequestMessageFactory::Extract(Wire::Buffer::Reader& aReader) const noexcept
{
    return Decode<RequestMessageFactory, RequestMessage, kRequestOpcodeMax>(aReader);
}

std::unique_ptr<NotifyMessage> NotifyMessageFactory::Extract(Wire::Buffer::Reader& aReader) const noexcept
{
    return Decode<NotifyMessageFactory, NotifyMessage, kNotifyOpcodeMax>(aReader);
}
