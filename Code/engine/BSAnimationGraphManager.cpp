#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/BShkbHkxDB.h>
#include <Havok/hkbBehaviorGraph.h>


std::map<uint32_t, std::string> BSAnimationGraphManager::DumpAnimationVariables(bool aPrintVariables)
{
    std::map<uint32_t, std::string> variables;

    if (animationGraphIndex < animationGraphs.size)
    {
        const auto pGraph = animationGraphs.Get(animationGraphIndex);
        if (pGraph && pGraph->hkxDB && pGraph->behaviorGraph)
        {
            const auto pDb = pGraph->hkxDB;
            const auto pBuckets = pDb->animationVariables.buckets;
            const auto pVariableSet = pGraph->behaviorGraph->animationVariables;

            if (pBuckets && pVariableSet)
            {
                for (decltype(pDb->animationVariables.bucketCount) i = 0; i < pDb->animationVariables.bucketCount; ++i)
                {
                    auto pBucket = &pBuckets[i];
                    if (!pBucket->next)
                        continue;

                    while (pBucket != pDb->animationVariables.end)
                    {
                        const auto variableIndex = pBucket->value;
                        if (pVariableSet->size > static_cast<uint32_t>(variableIndex))
                        {
                            variables[static_cast<uint32_t>(variableIndex)] = pBucket->key.AsAscii();
                        }

                        pBucket = pBucket->next;
                    }
                }

                if (aPrintVariables)
                {
                    for (auto& [id, name] : variables)
                    {
                        std::cout << "k" << name << " = " << id << "," << '\n';
                    }
                }
            }
        }
    }

    return variables;
}

BShkbAnimationGraph* BSAnimationGraphManager::GetGraph(int aForceIndex) noexcept
{
    const auto cIndex = aForceIndex == -1 ? animationGraphIndex : static_cast<uint32_t>(aForceIndex);
    return cIndex < animationGraphs.size ? animationGraphs.Get(cIndex) : nullptr;
}

