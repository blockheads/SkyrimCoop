#pragma once

template <class T> struct NiPointer
{
    // A struct's field as the game lays it out: only assignment counts references.
    NiPointer() = default;
    ~NiPointer() = default;
    NiPointer(const NiPointer&) = default;
    NiPointer(NiPointer&&) = default;

    NiPointer<T>& operator=(const NiPointer& acRhs)
    {
        if (this != &acRhs && object != acRhs.object)
        {
            if (acRhs.object)
                acRhs.object->IncRef();
            if (object)
                object->DecRef();

            object = acRhs.object;
        }

        return *this;
    }

    // As the copy: the source keeps its reference.
    NiPointer<T>& operator=(NiPointer&& aRhs) noexcept
    {
        const NiPointer& cRhs = aRhs;
        return *this = cRhs;
    }

    NiPointer<T>& operator=(T* aRhs)
    {
        if (object != aRhs)
        {
            if (aRhs)
                aRhs->IncRef();
            if (object)
                object->DecRef();

            object = aRhs;
        }

        return *this;
    }

    T* object;
};
