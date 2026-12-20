#include <TestHarness/Play/SettingsWatch.h>

#include <Messages/BodyMessages.h>
#include <Opcodes.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <chrono>
#include <deque>
#include <game/NetworkGame.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>

namespace TestHarness
{
namespace
{
using Json = nlohmann::json;

// The frame thread owns the window, as the exchange window.
struct SettingsWindow
{
    std::set<uint64_t> objects;
    std::chrono::steady_clock::time_point start;
    std::deque<Json> rows;
    bool truncated{};
};
std::optional<SettingsWindow> s_window;
} // namespace

void ObserveSettings(const Coop::PacketView& aPacket)
{
    if (!s_window || aPacket.request)
        return;
    Wire::Buffer::Reader reader(aPacket.bytes);
    Coop::WorldId world{};
    Wire::Read(reader, world);
    uint64_t opcode{};
    if (reader.Failed() || !reader.ReadBits(opcode, 8) || opcode != NotifyBodySetting::Opcode)
        return;
    NotifyBodySetting message;
    message.DeserializeRaw(reader);
    const auto object = static_cast<uint64_t>(message.object);
    if (reader.Failed() || (!s_window->objects.empty() && !s_window->objects.contains(object)))
        return;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                          s_window->start)
                        .count();
    Json row{{"ms", ms}, {"incoming", aPacket.incoming}, {"object", object}, {"motion", message.motion},
             {"activate", message.activate}};
    if (message.place)
        row["place"] = {{"cell", message.place->cell}, {"position", message.place->position},
                        {"rotation", message.place->rotation}};
    for (const auto& part : message.parts)
        row["parts"].push_back({part.position.x, part.position.y, part.position.z});
    if (s_window->rows.size() == 256)
    {
        s_window->rows.pop_front();
        s_window->truncated = true;
    }
    s_window->rows.push_back(std::move(row));
}

Json BodySettings(const Json& aRequest)
{
    const auto op = aRequest.value("op", "");
    if (op == "begin")
    {
        SettingsWindow window{.start = std::chrono::steady_clock::now()};
        if (const auto objects = aRequest.find("objects"); objects != aRequest.end() && objects->is_array())
            for (const auto& object : *objects)
                if (object.is_number_unsigned())
                    window.objects.insert(object.get<uint64_t>());
        s_window = std::move(window);
    }
    else if (op != "read" && op != "end")
        return {{"ok", false}, {"error", "body_settings expects op begin, read or end"}};
    if (!s_window)
        return {{"ok", false}, {"error", "no body_settings window"}};
    Json reply{{"ok", true}, {"truncated", s_window->truncated}, {"rows", s_window->rows}};
    if (op == "end")
        s_window.reset();
    return reply;
}
} // namespace TestHarness
