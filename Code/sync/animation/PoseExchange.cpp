#include <algorithm>
#include <animation/PoseExchange.h>
#include <animation/rules/PoseTime.h>
#include <cmath>

namespace Coop
{
PoseTimeline::PoseTimeline() : m_spacing(kFrameSpacing)
{
}

const PoseTimeline::Pose& PoseTimeline::Back(size_t aAge) const
{
    return m_poses[(m_next + m_poses.size() - 1 - aAge) % m_poses.size()];
}

void PoseTimeline::Clear()
{
    m_count = 0;
    m_spacing = kFrameSpacing;
}

void PoseTimeline::Add(uint64_t aTick, std::span<const std::byte> aBones)
{
    if (aBones.empty() || aBones.size() % sizeof(PoseBone))
        return;
    const auto last = m_count ? std::optional{Back(0).tick} : std::nullopt;
    switch (JoinPose(last, aTick))
    {
    case PoseJoin::Restart:
        Clear();
        break;
    case PoseJoin::Replace:
        m_next = (m_next + m_poses.size() - 1) % m_poses.size();
        --m_count;
        break;
    case PoseJoin::Append:
        if (last)
            m_spacing = NextSpacing(m_spacing, *last, aTick);
        break;
    }
    auto& pose = m_poses[m_next];
    pose.tick = aTick;
    pose.bones.resize(aBones.size() / sizeof(PoseBone));
    std::ranges::copy(aBones, std::as_writable_bytes(std::span(pose.bones)).begin());
    m_next = (m_next + 1) % m_poses.size();
    m_count = std::min(m_count + 1, m_poses.size());
}

std::span<const PoseBone> PoseTimeline::Shown(uint64_t aPlayback)
{
    std::array<uint64_t, 6> ticks{};
    static_assert(std::tuple_size_v<decltype(m_poses)> == ticks.size());
    for (size_t age = 0; age < m_count; ++age)
        ticks[age] = Back(age).tick;
    const auto pick = PickPose(std::span(ticks).first(m_count), m_spacing, aPlayback);
    if (!pick)
        return {};
    if (!pick->blend)
        return Back(pick->age).bones;
    Blend(Back(pick->age).bones, Back(pick->age - 1).bones, *pick->blend, m_shown);
    return m_shown;
}

bool PoseTimeline::Show(uint64_t aPlayback, std::span<std::byte> aBones)
{
    if (aBones.empty() || aBones.size() % sizeof(PoseBone))
        return false;
    const auto shown = std::as_bytes(Shown(aPlayback));
    if (!shown.empty())
        std::ranges::copy(shown.first(std::min(aBones.size(), shown.size())), aBones.begin());
    return true;
}

void PoseTimeline::Blend(std::span<const PoseBone> aFrom, std::span<const PoseBone> aTo, float aWeight,
                         std::vector<PoseBone>& aOut)
{
    aOut.assign(aTo.begin(), aTo.end());
    for (size_t i = 0; i < std::min(aFrom.size(), aTo.size()); ++i)
    {
        const auto& from = aFrom[i];
        auto& out = aOut[i];
        float dot{};
        for (size_t k = 0; k < 4; ++k)
            dot += from.rotation[k] * out.rotation[k];
        const float sign = dot < 0.f ? -1.f : 1.f;
        float square{};
        for (size_t k = 0; k < 4; ++k)
        {
            out.translation[k] = std::lerp(from.translation[k], out.translation[k], aWeight);
            out.scale[k] = std::lerp(from.scale[k], out.scale[k], aWeight);
            out.rotation[k] = std::lerp(from.rotation[k], out.rotation[k] * sign, aWeight);
            square += out.rotation[k] * out.rotation[k];
        }
        if (square > 0.f)
        {
            const float inverse = 1.f / std::sqrt(square);
            for (float& component : out.rotation)
                component *= inverse;
        }
    }
}
} // namespace Coop
