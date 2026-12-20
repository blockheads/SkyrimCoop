// A loopback stand-in for the join panel. The host prints its actual bound port for the harness.
// coop_peer host --refuse full|wrong_version|wrong_game
// coop_peer join --port P
#include <game/AdmissionWire.h>
#include <network/Link.h>
#include <network/LoopbackPort.h>

#include <charconv>
#include <chrono>
#include <cstdio>
#include <spdlog/spdlog.h>
#include <string_view>
#include <thread>

namespace
{
using namespace std::chrono_literals;
using Kind = Net::LinkEvent::Kind;
using Payloads::Refusal;

struct Rejection
{
    std::string_view name;
    Refusal reason;
};
constexpr Rejection kReasons[] = {{"full", Refusal::Busy}, {"wrong_version", Refusal::WrongBuild}, {"wrong_game", Refusal::WrongGame}};

bool Send(Net::Link& aLink, const Net::LinkEvent& aPeer, const auto& aMessage)
{
    const auto data = Wire::ToBytes(aMessage);
    if (!aLink.Send(aPeer.Connection, data.data(), static_cast<uint32_t>(data.size()), true))
        return false;
    aLink.Flush();
    return true;
}

int Host(Net::Link& aLink, Refusal aReason)
{
    const auto port = aLink.ListenLocal(4);
    if (!port)
        return 1;
    std::printf("listening %u\n", static_cast<unsigned>(port));
    std::fflush(stdout);
    const Payloads::Answer refusal{.reason = aReason, .mismatch = "Stand-in host"};
    for (;;)
    {
        Net::LinkEvent event;
        while (aLink.Poll(event))
        {
            if (event.Type != Kind::kReceive)
                continue;
            Payloads::Hello hello;
            if (!Coop::Admission::Read(event.Data, hello) || !Send(aLink, event, refusal))
                return 1;
            aLink.Disconnect(event.Connection, 1, true);
        }
        std::this_thread::sleep_for(1ms);
    }
}

int Join(Net::Link& aLink, uint16_t aPort)
{
    if (!aLink.OpenLocal(1) || !aLink.Connect(Net::LoopbackAddress(aPort)))
        return 1;
    const auto deadline = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        Net::LinkEvent event;
        if (!aLink.Poll(event))
        {
            std::this_thread::sleep_for(1ms);
            continue;
        }
        if (event.Type == Kind::kConnect && Send(aLink, event, Payloads::Hello{}))
            continue;
        Payloads::Answer answer;
        if (event.Type != Kind::kReceive || !Coop::Admission::Read(event.Data, answer))
            return 1;
        if (answer.reason == Refusal::None)
            std::puts("accepted");
        else
        {
            std::string_view reason = "other";
            for (const auto& option : kReasons)
                if (answer.reason == option.reason)
                    reason = option.name;
            std::printf("refused %.*s\n", static_cast<int>(reason.size()), reason.data());
        }
        return 0;
    }
    return 1;
}
} // namespace

int main(int argc, char* const* argv)
{
    // Stdout carries just the harness response.
    spdlog::set_level(spdlog::level::off);
    if (argc == 4)
    {
        const std::string_view mode = argv[1], option = argv[2], value = argv[3];
        if (mode == "host" && option == "--refuse")
            for (const auto& rejection : kReasons)
                if (value == rejection.name)
                    return Host(*Net::MakeLink(), rejection.reason);
        if (mode == "join" && option == "--port")
        {
            uint16_t port{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), port);
            if (error == std::errc{} && end == value.data() + value.size() && port)
                return Join(*Net::MakeLink(), port);
        }
    }
    std::fputs("usage: coop_peer host --refuse full|wrong_version|wrong_game  or  coop_peer join --port P\n", stderr);
    return 2;
}
