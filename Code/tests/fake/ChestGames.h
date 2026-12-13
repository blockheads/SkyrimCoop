#pragma once
#include <fake/Party.h>

namespace Coop::Tests
{
struct ChestGames : Party
{
    static constexpr HolderMenu here{0x1a001, 71}, there{0x1a001, 81};

    void PutList(const StackKey& aItem)
    {
        for (auto* bag : {&home, &away})
        {
            bag->holders[aItem.alias] = SubjectId{here.form};
            bag->bound[aItem.alias] = aItem;
        }
    }

    void OpenChest()
    {
        homeHolders.objects[here.form].handle = here.handle;
        awayHolders.objects[there.form].handle = there.handle;
        host.Holders().Use({here});
        guest.Holders().Use({there});
        Settle();
    }
};
} // namespace Coop::Tests
