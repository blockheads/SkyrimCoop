#include <Misc/BSFixedString.h>
#include <VersionDb.h>

#include <string>
#include <Functions/Misc.h>

BSFixedString::BSFixedString()
    : data{nullptr}
{
}

BSFixedString::BSFixedString(const char* acpData)
    : data{nullptr}
{
    ENGINE_FUNCTION(s_constructor, 69161);

    s_constructor(this, acpData);
}

// The engine pools a copy, so the text needs no terminator.
BSFixedString::BSFixedString(std::string_view aText)
    : BSFixedString(std::string(aText).c_str()) // NOLINT(performance-string-view-conversions): this is that conversion
{
}

// User-provided, not defaulted: a trivial destructor would change how the engine's functions take it by value.
BSFixedString::~BSFixedString() // NOLINT(modernize-use-equals-default)
{
    // Release();
}

void BSFixedString::Set(const char* acpData)
{
    ENGINE_FUNCTION(s_set, 69165);

    s_set(this, acpData);
}

void BSFixedString::Release() noexcept
{
    ENGINE_FUNCTION(s_release, 69192);

    s_release(this);
}
