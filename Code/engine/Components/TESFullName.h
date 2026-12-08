#pragma once

#include <Components/BaseFormComponent.h>
#include <Misc/BSFixedString.h>

struct TESFullName : BaseFormComponent
{
    ~TESFullName() override;

    BSFixedString value;
};
