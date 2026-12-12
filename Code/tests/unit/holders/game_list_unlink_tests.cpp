// UnlinkIf: nodes taken out of an engine list as the engine does (GameListUnlink.h).
#include <catch2/catch.hpp>

#include <engine/GameListUnlink.h>

#include <vector>

namespace
{
// GameList's shape (Primitives.h).
struct List
{
    struct Entry
    {
        int* data;
        Entry* next;
    };
    Entry entry;
    [[nodiscard]] bool Empty() const noexcept
    {
        return entry.data == nullptr;
    }
};

std::vector<int> Values(const List& acList)
{
    std::vector<int> values;
    for (const auto* pNode = &acList.entry; pNode && pNode->data; pNode = pNode->next)
        values.push_back(*pNode->data);
    return values;
}
} // namespace

TEST_CASE("UnlinkIf takes the matching nodes, the head's place taken by the next", "[GameListUnlink]")
{
    int a = 1, b = 2, c = 3, d = 4;
    auto* pNode3 = new List::Entry{&d, nullptr};
    auto* pNode2 = new List::Entry{&c, pNode3};
    auto* pNode1 = new List::Entry{&b, pNode2};
    List list{{&a, pNode1}};
    std::vector<List::Entry*> freed;
    const auto cFree = [&](List::Entry* apNode) {
        freed.push_back(apNode);
        delete apNode;
    };

    CHECK(UnlinkIf(list, [&](int* apValue) { return apValue == &a || apValue == &c; }, cFree) == 2);
    CHECK(Values(list) == std::vector<int>{2, 4});
    CHECK(freed.size() == 2);
    CHECK(UnlinkIf(list, [](int*) { return false; }, cFree) == 0);
    CHECK(UnlinkIf(list, [](int*) { return true; }, cFree) == 2);
    CHECK(list.Empty());
    CHECK(freed.size() == 3); // the last one leaves the head empty, nothing to free
}
