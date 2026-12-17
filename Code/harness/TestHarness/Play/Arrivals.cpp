#include <Forms/TESObjectCELL.h>
#include <NetImmerse/NiAVObject.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <TestHarness/Play/Arrivals.h>
#include <TestHarness/Play/Console.h>
#include <TestHarness/Play/LocalPlay.h>
#include <chrono>
#include <copy/CopyTypes.h>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>

namespace TestHarness
{
namespace
{
constexpr size_t kKept = 32;

uint32_t s_cell{};
std::map<uint32_t, bool> s_shown;
std::mutex s_lock;
std::deque<nlohmann::json> s_journal;
uint64_t s_next{};

void Note(nlohmann::json aEntry)
{
    const std::lock_guard lock(s_lock);
    aEntry["seq"] = s_next++;
    s_journal.push_back(std::move(aEntry));
    if (s_journal.size() > kKept)
        s_journal.pop_front();
}

int64_t NowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

nlohmann::json Where(const TESObjectREFR& aRef)
{
    return {aRef.position.x, aRef.position.y, aRef.position.z};
}
} // namespace

void ObserveArrivals()
{
    // Arrived: in a new cell, with its 3D, and its loading screen gone.
    if (auto* player = PlayerCharacter::Get();
        player && player->parentCell && player->GetNiNode() && !EngineCalls::IsMenuOpen("Loading Menu"))
        if (const auto cell = player->parentCell->formID; cell != s_cell)
        {
            s_cell = cell;
            Note({{"kind", "arrived"}, {"cell", cell}, {"position", Where(*player)}, {"ms", NowMs()}});
        }
    const auto view = Coop::LocalPlay::ActorStatus();
    if (!view)
        return;
    std::map<uint32_t, bool> shown;
    for (const auto& [id, row] : view->actors)
    {
        if (!row.record.player || !row.binding)
            continue;
        const auto form = row.binding->form;
        auto* actor = static_cast<Actor*>(TESForm::GetById(form));
        const auto* root = actor && actor->formType == FormType::Character ? actor->GetNiNode() : nullptr;
        const bool visible = root && (root->flags & NiAVObject::kHidden) == 0;
        shown[form] = visible;
        if (visible && !s_shown[form])
            Note({{"kind", "copy_shown"},
                  {"actor", form},
                  {"cell", actor->parentCell ? actor->parentCell->formID : 0},
                  {"position", Where(*actor)},
                  {"ms", NowMs()}});
    }
    s_shown = std::move(shown);
}

nlohmann::json ArrivalJournal()
{
    const std::lock_guard lock(s_lock);
    return nlohmann::json(s_journal);
}
} // namespace TestHarness
