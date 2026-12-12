#include <Opcodes.h>
#include <Values/GameVersions.h>
#include <Wire/Archive.h>
#include <harness/TestHarness/Play/LocalSession.h>

namespace Coop
{
namespace
{
struct Loaded
{
    uint32_t version{};
    std::string order;
    Bag bag;
    template <class T> void Fields(T& a) noexcept
    {
        a(version, order, Wire::List(bag, 65536));
    }
};

std::optional<Bag> Match(std::span<const uint8_t> aData, const std::string& aOrder)
{
    if (aData.size() > size_t{8} * 1024 * 1024)
        return {};
    Loaded greeting;
    Wire::Buffer::Reader reader(aData);
    Wire::Read(reader, greeting);
    if (reader.Failed() || reader.BitsLeft() >= 8 || greeting.version != kProtocol || greeting.order != aOrder)
        return {};
    return std::move(greeting.bag);
}
} // namespace

LocalSession::LocalSession(GamePorts aPorts, LocalInstall aInstall, uint64_t aPeer)
    : NetworkGame(aPorts, std::move(aInstall), [aPeer](uint16_t) { return aPeer; })
{
}

LocalSession::LocalSession(GamePorts aPorts, const std::string& aOrder, const Bag& aBag)
    : NetworkGame(aPorts,
                  LoadedWorld{Wire::ToBytes(Loaded{kProtocol, aOrder, aBag}),
                              [aOrder](auto aData) { return Match(aData, aOrder); }},
                  aBag)
{
}

void LocalSession::Sent(bool aRequest, std::string_view aBytes)
{
    Wire::Buffer::Reader reader(aBytes);
    WorldId world{};
    Wire::Read(reader, world);
    uint64_t opcode{};
    if (reader.ReadBits(opcode, 8))
        m_bytes[aRequest ? RequestName(static_cast<unsigned>(opcode)) : NotifyName(static_cast<unsigned>(opcode))] +=
            aBytes.size();
}
} // namespace Coop
