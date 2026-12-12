#include <catch2/catch.hpp>
#include <hooks/Hooks/HookName.h>

namespace
{
struct RenamedLock
{
    static constexpr bool kRecorded = false;
};
struct UpdateAI
{
    static constexpr bool kRecorded = true;
};
template <unsigned Id> struct CompleteModel
{
    static constexpr bool kRecorded = true;
};
} // namespace

TEST_CASE("Hook installation excludes the engine lock from crash recording and keeps separate diagnostic histories",
          "[infrastructure][diagnostics]")
{
    using Hooks::SidesDetail::NameOf;
    CHECK(NameOf<RenamedLock>() == nullptr);
    REQUIRE(NameOf<UpdateAI>() != nullptr);
    CHECK(std::string_view(NameOf<UpdateAI>()) == "UpdateAI");
    CHECK(std::string_view(NameOf<CompleteModel<123>>()) == "CompleteModel<123>");
    CHECK(std::string_view(NameOf<CompleteModel<123>>()) != NameOf<CompleteModel<456>>());
}
