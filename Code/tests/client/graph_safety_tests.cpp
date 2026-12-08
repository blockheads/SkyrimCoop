#include <catch2/catch.hpp>

#include <animation/GraphReference.h>
#include <NoCopyMove.h>

TEST_CASE("An acquired graph reference is released on every exit after its lock", "[graph-safety]")
{
    const bool cFound = GENERATE(false, true);
    const bool cWorkSucceeds = GENERATE(false, true);
    const bool cHasGraph = GENERATE(false, true);
    bool locked = false;
    int releases = 0;
    struct Graph
    {
        bool& Locked;
        int& Releases;
        void Release()
        {
            CHECK_FALSE(Locked);
            ++Releases;
        }
    } graph{locked, releases};
    const bool cResult = WithGraphReference<Graph>([&](Graph** appGraph) {
        *appGraph = cHasGraph ? &graph : nullptr;
        return cFound;
    }, [&](Graph*) {
        struct Lock
        {
            bool& Held;
            explicit Lock(bool& aHeld) : Held(aHeld) { Held = true; }
            ~Lock() { Held = false; }
            NO_COPY_MOVE(Lock);
        };
        const Lock lock(locked);
        return cWorkSucceeds;
    });
    CHECK(cResult == (cFound && cHasGraph && cWorkSucceeds));
    CHECK(releases == static_cast<int>(cHasGraph));
}
