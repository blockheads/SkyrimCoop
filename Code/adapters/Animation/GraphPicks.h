#pragma once

#include <Havok/BSSynchronizedClipGenerator.h>
#include <Values/GraphPlayback.h>

namespace Coop::Native
{
// One behaviour update on this thread. Only two node types ask questions outside their graph.
struct GraphPicks
{
    const hkbCharacter* character{};
    std::vector<NodePick>* record{};
    const std::vector<NodePick>* replay{};
    [[nodiscard]] int32_t Read(uint16_t aNode, int32_t aDefault) const;
};

extern thread_local GraphPicks g_picks;
} // namespace Coop::Native
