#include "TestHarness/GaitWatch.h"

#include <Actor.h>
#include <Forms/TESObjectCELL.h>
#include <Misc/BSFixedString.h>
#include <NetImmerse/NiNode.h>
#include <RTTI.h>
#include <TestHarness/Play/LocalPlay.h>
#include <copy/CopyTypes.h>

#include <unordered_set>

namespace TestHarness
{
namespace
{
constexpr auto cKept = std::chrono::seconds(5);
} // namespace

void GaitWatch::Poll()
{
    static const BSFixedString s_feet[2] = {BSFixedString("NPC L Foot [Lft ]"), BSFixedString("NPC R Foot [Rft ]")};
    const auto cNow = std::chrono::steady_clock::now();
    std::unordered_set<uint32_t> seen;
    const auto actors = Coop::LocalPlay::ActorStatus();
    if (!actors)
    {
        m_samples.clear();
        return;
    }
    const auto played = Coop::LocalPlay::Played();
    for (const auto& [id, row] : actors->actors)
    {
        if (!row.binding || !row.ready)
            continue;
        const auto& key = *row.binding;
        const auto cFormId = key.form;
        auto* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        NiNode* p3D = pActor && !pActor->IsDeleted() ? pActor->GetNiNode() : nullptr;
        if (!p3D)
            continue;
        GaitSample sample{cNow,
                          {pActor->position.x, pActor->position.y, pActor->position.z},
                          {},
                          !(p3D->flags & NiAVObject::kNotVisible)};
        if (const auto* cell = pActor->parentCell)
            sample.CellState = cell->cellFlags[4];
        bool humanoid = true;
        for (int i = 0; i < 2 && humanoid; ++i)
        {
            const NiAVObject* pFoot = p3D->GetByName(s_feet[i]);
            humanoid = pFoot != nullptr;
            if (pFoot)
            {
                sample.Feet[i][0] = pFoot->world.translate.x - p3D->world.translate.x;
                sample.Feet[i][1] = pFoot->world.translate.y - p3D->world.translate.y;
                sample.Feet[i][2] = pFoot->world.translate.z - p3D->world.translate.z;
            }
        }
        if (!humanoid)
            continue;
        seen.insert(cFormId);
        auto& gait = m_samples[cFormId];
        if (gait.key != key)
            gait = History{key};
        for (const auto& graph : played)
            if (graph.actor == key)
            {
                if (!gait.first)
                    gait.first = graph.tick;
                gait.last = graph.tick;
            }
        auto& samples = gait.samples;
        samples.push_back(sample);
        while (!samples.empty() && cNow - samples.front().Time > cKept)
            samples.pop_front();
    }
    std::erase_if(m_samples, [&seen](const auto& acEntry) { return !seen.contains(acEntry.first); });
}

nlohmann::json GaitWatch::Read(double aSeconds) const
{
    const auto cFrom =
        std::chrono::steady_clock::now() -
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(aSeconds));
    nlohmann::json actors = nlohmann::json::object();
    for (const auto& [cFormId, gait] : m_samples)
    {
        const GaitReading cReading = MeasureGait(gait.samples, cFrom);
        actors[std::to_string(cFormId)] = {{"registration", gait.key.registration},
                                           {"model", gait.key.model},
                                           {"graph", gait.key.graph},
                                           {"first_tick", gait.first},
                                           {"played_tick", gait.last},
                                           {"travelled", cReading.Travelled},
                                           {"feet", cReading.Feet},
                                           {"seconds", cReading.Seconds},
                                           {"frames", cReading.Frames},
                                           {"hidden_frames", cReading.HiddenFrames}};
    }
    return actors;
}
} // namespace TestHarness
