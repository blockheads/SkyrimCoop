#include <TestHarness/Play/Exchanges.h>

#include <Messages/PairMessages.h>
#include <Messages/RideMessages.h>
#include <Messages/TravelMessages.h>
#include <Opcodes.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <array>
#include <copy/CopyTypes.h>
#include <deque>
#include <format>
#include <game/Game.h>
#include <game/NetworkGame.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <utility>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

Json Failure(std::string_view aReason)
{
    return {{"ok", false}, {"error", aReason}};
}

// The frame thread owns the window. Keep only the six messages' comparison fields.
struct ExchangeWindow
{
    Coop::WorldId world{};
    Coop::ActorLife local{};
    std::deque<Json> rows;
    bool truncated{};
    std::string error;
};
std::optional<ExchangeWindow> s_exchanges;

Json Identity(Coop::ActorLife aBody)
{
    return {{"actor", static_cast<uint64_t>(aBody.actor)}, {"life", static_cast<uint32_t>(aBody.life)}};
}

Json Ride(const Coop::RidePress& aPress)
{
    return {{"rider", Identity(aPress.rider)}, {"horse", Identity(aPress.horse)},
            {"press", aPress.number}, {"ride_seen", static_cast<uint64_t>(aPress.rideSeen)}};
}

Json Swing(const Coop::Attack& aAttack)
{
    return {{"attacker", Identity(aAttack.attacker)}, {"victim", Identity(aAttack.victim)}, {"swing", aAttack.swing}};
}

Json Trip(const auto& aMove)
{
    const auto& p = aMove.target.place;
    return {{"trip", static_cast<uint64_t>(aMove.trip)}, {"number", aMove.number},
            {"target", {{"space", aMove.target.space}, {"cell", static_cast<uint64_t>(p.cell)},
                        {"position", {p.x, p.y, p.z}}}}};
}

template <class T> T Decode(Wire::Buffer::Reader& aReader)
{
    T message;
    message.DeserializeRaw(aReader);
    return message;
}
} // namespace

Json Exchanges(const Coop::NetworkGame* apSession, std::string_view aOp)
{
    if (aOp != "begin" && aOp != "read" && aOp != "end")
        return Failure("exchanges expects op begin, read or end");
    auto* game = apSession && apSession->InParty() && !apSession->Hosting() ? apSession->Playing() : nullptr;
    const auto view = game ? game->Actors().Status() : nullptr;
    if (!game || !view || view->world != game->World() || view->local.actor == Coop::SubjectId{} ||
        view->local.life == Coop::LifeId{})
    {
        StopExchanges();
        return Failure("exchanges requires a guest in a live party");
    }
    if (aOp == "begin")
        s_exchanges.emplace(ExchangeWindow{view->world, view->local});
    if (!s_exchanges)
        return Failure("no active guest exchange window");
    const auto& window = *s_exchanges;
    if (window.world != view->world || window.local != view->local)
    {
        StopExchanges();
        return Failure("guest world or life changed during exchanges");
    }
    Json reply;
    if (window.error.empty())
        reply = {{"ok", true}, {"world", static_cast<uint64_t>(window.world)},
                 {"player_id", static_cast<uint32_t>(view->here)}, {"host_id", static_cast<uint32_t>(view->host)},
                 {"local", Identity(window.local)}, {"truncated", window.truncated}, {"rows", window.rows}};
    else
        reply = Failure(window.error);
    if (aOp == "end")
        StopExchanges();
    return reply;
}

void StopExchanges()
{
    s_exchanges.reset();
}

void ObserveExchange(const Coop::PacketView& aPacket)
{
    if (!s_exchanges || aPacket.incoming == aPacket.request || !s_exchanges->error.empty())
        return;
    auto& window = *s_exchanges;
    Wire::Buffer::Reader reader(aPacket.bytes);
    Coop::WorldId world{};
    Wire::Read(reader, world);
    if (!reader.Failed() && world != window.world)
        return;
    uint64_t opcode{};
    if (reader.Failed() || !reader.ReadBits(opcode, 8))
    {
        window.error = "unreadable guest packet header";
        return;
    }
    // Labels follow the wire enums. An unknown disposition invalidates the window.
    const auto label = [&](auto aValue, const auto& aNames) {
        const auto i = static_cast<unsigned>(aValue);
        if (i < aNames.size())
            return aNames[i];
        reader.Fail();
        return "";
    };
    Json row;
    if (aPacket.request && opcode == RequestRide::Opcode)
        row = Ride(Decode<RequestRide>(reader));
    else if (aPacket.request && opcode == RequestPair::Opcode)
        row = Swing(Decode<RequestPair>(reader));
    else if (aPacket.request && opcode == PartyTravelRequest::Opcode)
    {
        const auto move = Decode<PartyTravelRequest>(reader);
        row = Trip(move);
        row["body"] = Identity(move.body);
        row["event"] = label(move.event, std::array{"Here", "Depart", "Door", "Fast", "Gather", "Forced", "Checked",
                                                    "Denied", "Arrived", "LeashOn", "LeashOff", "ToggleLeash",
                                                    "Story", "Unreachable"});
    }
    else if (aPacket.incoming && opcode == NotifyRideRefused::Opcode)
    {
        const auto refusal = Decode<NotifyRideRefused>(reader);
        row = Ride(refusal.press);
        row["reason"] = label(refusal.reason, std::array{"Unavailable", "Changed", "Cancelled"});
    }
    else if (aPacket.incoming && opcode == NotifyPair::Opcode)
    {
        const auto pair = Decode<NotifyPair>(reader);
        row = Swing(pair.attack);
        row["starter"] = static_cast<uint32_t>(pair.starter);
        row["id"] = static_cast<uint64_t>(pair.id);
        row["phase"] = label(pair.phase, std::array{"Starting", "Playing", "Finishing", "Retired"});
    }
    else if (aPacket.incoming && opcode == NotifyPartyTravel::Opcode)
    {
        const auto move = Decode<NotifyPartyTravel>(reader);
        row = Trip(move);
        row["leader"] = static_cast<uint32_t>(move.leader);
        row["order"] = label(move.order, std::array{"Check", "Refuse", "Personal", "Start", "Settle", "Recall",
                                                    "CancelRecall", "Story", "Deed"});
    }
    else
        return;
    const auto index = static_cast<unsigned>(opcode);
    const auto* type = aPacket.request ? RequestName(index) : NotifyName(index);
    if (reader.Failed() || reader.BitsLeft() >= 8)
    {
        window.error = std::format("could not decode guest {}", type);
        return;
    }
    row["type"] = type;
    if (window.rows.size() == 64)
    {
        window.rows.pop_front();
        window.truncated = true;
    }
    window.rows.push_back(std::move(row));
}
} // namespace TestHarness
