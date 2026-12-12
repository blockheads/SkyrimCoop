#include <catch2/catch.hpp>
#include <hooks/Hooks/HookName.h>
#include <plugin/Breadcrumbs.h>

namespace
{
struct LockForRead
{
};
struct UpdateAI
{
};
template <unsigned Id> struct CompleteModel
{
};
} // namespace

TEST_CASE("Hook installation excludes the engine lock from crash recording and keeps separate diagnostic histories",
          "[infrastructure][diagnostics]")
{
    using Hooks::SidesDetail::NameOf;
    CHECK_FALSE(Breadcrumbs::ObservesHook(NameOf<LockForRead>()));
    CHECK(Breadcrumbs::ObservesHook(NameOf<UpdateAI>()));
    CHECK(std::string_view(NameOf<UpdateAI>()) == "UpdateAI");
    CHECK(std::string_view(NameOf<CompleteModel<123>>()) == "CompleteModel<123>");
    CHECK(std::string_view(NameOf<CompleteModel<123>>()) != NameOf<CompleteModel<456>>());
}
