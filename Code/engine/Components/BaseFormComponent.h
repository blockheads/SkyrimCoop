#pragma once

struct BaseFormComponent
{
    virtual ~BaseFormComponent()= default;

    virtual void Init(){}
    virtual void ReleaseRefs(){}
    virtual void CopyFromBase(BaseFormComponent* /*apBase*/){}
};
