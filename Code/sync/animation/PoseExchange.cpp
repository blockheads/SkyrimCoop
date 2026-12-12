#include <algorithm>
#include <animation/PoseExchange.h>
#include <cmath>

namespace Coop
{
const PoseTimeline::Pose& PoseTimeline::Back(size_t aAge) const
{
    return m_poses[(m_next + m_poses.size() - 1 - aAge) % m_poses.size()];
}

void PoseTimeline::Clear()
{
    m_count = 0;
    m_spacing = 1000.0 / 60.0;
}

void PoseTimeline::Add(uint64_t aTick, std::span<const std::byte> aBones)
{
    if (aBones.empty() || aBones.size() % sizeof(PoseBone))
        return;
    if (m_count && aTick < Back(0).tick)
        Clear();
    if (m_count && aTick == Back(0).tick)
    {
        // A second generate in one engine frame replaces that sample.
        m_next = (m_next + m_poses.size() - 1) % m_poses.size();
        --m_count;
    }
    else if (m_count)
        m_spacing += (std::min(static_cast<double>(aTick - Back(0).tick), 100.0) - m_spacing) * 0.05;
    auto& pose = m_poses[m_next];
    pose.tick = aTick;
    pose.bones.resize(aBones.size() / sizeof(PoseBone));
    std::ranges::copy(aBones, std::as_writable_bytes(std::span(pose.bones)).begin());
    m_next = (m_next + 1) % m_poses.size();
    m_count = std::min(m_count + 1, m_poses.size());
}

std::span<const PoseBone> PoseTimeline::Shown(uint64_t aPlayback)
{
    if (m_count < 2)
        return {};
    // Between the samples around playback less 1.5 owner frames (actor-movement.md, 63581).
    const double at = static_cast<double>(aPlayback) - 1.5 * m_spacing;
    if (at >= static_cast<double>(Back(0).tick))
        return Back(0).bones;
    for (size_t age = 1; age < m_count; ++age)
    {
        const auto& from = Back(age);
        if (at < static_cast<double>(from.tick))
            continue;
        const auto& to = Back(age - 1);
        const auto weight = (at - static_cast<double>(from.tick)) / static_cast<double>(to.tick - from.tick);
        Blend(from.bones, to.bones, static_cast<float>(weight), m_shown);
        return m_shown;
    }
    return Back(m_count - 1).bones;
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
