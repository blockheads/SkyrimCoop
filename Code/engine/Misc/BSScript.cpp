#include <Misc/BSScript.h>
#include <Misc/GameVM.h>
#include <Actor.h>
#include <VersionDb.h>
#include <Functions/Core.h>
#include <Functions/Misc.h>
#include <mutex>

uint64_t BSScript::Object::GetHandle()
{
    ENGINE_FUNCTION(s_getHandle, 104247);
    return s_getHandle(this);
}

uint32_t BSScript::ObjectTypeInfo::DecRef() noexcept
{
    return static_cast<uint32_t>(_InterlockedDecrement(reinterpret_cast<volatile long*>(&refCount)));
}

uint32_t BSScript::Object::DecRef() noexcept
{
    ENGINE_FUNCTION(s_decRef, 104253);
    return s_decRef(this);
}

BSScript::Variable* BSScript::Object::GetVariable(const char* acpName) noexcept
{
    // The variables follow the object, the base script's first: a type's index is past its parents' counts.
    auto* pVariables = reinterpret_cast<Variable*>(this + 1);
    for (const ObjectTypeInfo* pScript = pType; pScript; pScript = pScript->pParent)
    {
        const ObjectTypeInfo::VariableInfo* pInfo = pScript->data ? pScript->GetVariables() : nullptr;
        for (uint32_t i = 0; pInfo && i < pScript->variableCount; ++i)
        {
            if (!pInfo[i].name.Is(acpName))
                continue;
            uint32_t offset = 0;
            for (const ObjectTypeInfo* pParent = pType->pParent; pParent; pParent = pParent->pParent)
                offset += pParent->variableCount;
            return &pVariables[offset + i];
        }
    }
    return nullptr;
}

BSScript::Variable::Variable() = default;

bool BSScript::IVirtualMachine::ReturnToStack(uint32_t aStackId, uintptr_t aInstance, const Variable& acValue)
{
    if (!aInstance)
        return false;

    ENGINE_FUNCTION(crc, 68220);
    uint32_t hash{};
    crc(hash, aStackId);
    auto& vm = *reinterpret_cast<VirtualMachine*>(this);
    using Entry = decltype(vm.allRunningStacks)::Entry;
    static_assert(sizeof(Entry) == 0x18 && offsetof(Entry, value) == 8 && offsetof(Entry, next) == 0x10);

    // 104807 takes this recursive lock through ProcessReturn and pins both entries itself.
    // A pin alone cannot reserve the id that ReturnFromLatent looks up again.
    const std::lock_guard lock(vm.runningStacksLock);
    const auto* running = vm.allRunningStacks.Find(aStackId, hash);
    if (!running || reinterpret_cast<uintptr_t>(running->value) != aInstance)
        return false;
    const auto* waiting = vm.latentStacks.Find(aStackId, hash);
    if (!waiting || waiting->value != running->value)
        return false;
    ReturnFromLatent(aStackId, acValue);
    return true;
}

void BSScript::VirtualMachine::WaitOnLatent(uint32_t aStackId) noexcept
{
    ENGINE_FUNCTION(s_waitOnLatent, 104851);
    s_waitOnLatent(this, aStackId);
}

BSScript::Variable::~Variable() noexcept
{
    Reset();
}

void BSScript::Variable::Reset() noexcept
{
    ENGINE_FUNCTION(s_reset, 104296);

    s_reset(this);
}

void BSScript::Variable::Clear() noexcept
{
    Reset();

    type = kEmpty;
}

void BSScript::Variable::SetActor(Actor* apActor, IVirtualMachine* apVm) noexcept
{
    // Game.GetPlayer's packer (55510) into a fresh value, then Variable's assignment (104297).
    ENGINE_FUNCTION(s_pack, 55510);
    ENGINE_FUNCTION(s_assign, 104297);
    Variable packed;
    packed.type = kEmpty;
    packed.data.pObj = nullptr;
    s_pack(&packed, apActor, apVm);
    s_assign(this, &packed);
}

std::span<BSScript::IFunction* const> BSScript::ObjectTypeInfo::GetGlobalFunctions() const noexcept
{
    if (linkedValid < 2 || !data)
        return {};
    const size_t cOffset = userFlagCount * 0x8 + variableCount * 0x10 + initialValueCount * 0x18 + propertyCount * 0x48;
    return {reinterpret_cast<IFunction* const*>(static_cast<const uint8_t*>(data) + cOffset), staticFunctionCount};
}

std::span<BSScript::IFunction* const> BSScript::ObjectTypeInfo::GetMemberFunctions() const noexcept
{
    const auto cGlobals = GetGlobalFunctions();
    if (!cGlobals.data())
        return {};
    return {cGlobals.data() + cGlobals.size(), memberFunctionCount};
}

BSScript::IFunction* BSScript::ObjectTypeInfo::GetFunction(const char* acpName) const noexcept
{
    for (const auto cFunctions : {GetGlobalFunctions(), GetMemberFunctions()})
        for (IFunction* pFunction : cFunctions)
            if (const char* cpName = pFunction ? pFunction->GetName().AsAscii() : nullptr; cpName && _stricmp(cpName, acpName) == 0)
                return pFunction;
    return nullptr;
}

bool BSScript::ObjectTypeInfo::IsA(const ObjectTypeInfo* apType) const noexcept
{
    for (const ObjectTypeInfo* pType = this; pType; pType = pType->pParent)
        if (pType == apType)
            return true;
    return false;
}

void BSScript::Variable::SetForm(TESForm* apForm, IVirtualMachine* apVm) noexcept
{
    if (Actor* pActor = Cast<Actor>(apForm))
        return SetActor(pActor, apVm);
    // ObjectBindPolicy::BindObject (104184): its BSTSmartPointer<Object>&.
    ENGINE_FUNCTION(s_bindObject, 104184);

    Clear();
    const uint32_t cType = apForm ? static_cast<uint32_t>(apForm->formType) : 0;
    ObjectTypeInfo* pClass = nullptr;
    if (!apForm || !apVm || !apVm->GetScriptObjectType2(cType, &pClass) || !pClass)
        return;
    IObjectHandlePolicy* pPolicy = apVm->GetObjectHandlePolicy();
    const uint64_t cHandle = pPolicy->GetHandleForObject(cType, apForm);
    Object* pObject = nullptr;
    if (!apVm->FindBoundObject(cHandle, pClass->name.AsAscii(), &pObject) && apVm->CreateObject2(pClass->name, &pObject) && pObject &&
        pPolicy->HandleIsType(cType, cHandle) && pPolicy->IsHandleObjectAvailable(cHandle))
        s_bindObject(apVm->GetObjectBindPolicy(), &pObject, cHandle);
    if (pObject)
    {
        // An object value's type is its class (Variable::SetObject); the reference found or made moves into it.
        type = static_cast<Type>(reinterpret_cast<uintptr_t>(pClass));
        data.pObj = pObject;
    }
    _InterlockedDecrement(reinterpret_cast<volatile long*>(pClass)); // the lookup's; the VM keeps its types
}

template <> void BSScript::Variable::Set(int32_t aValue) noexcept
{
    Reset();

    type = kInteger;
    data.i = aValue;
}

template <> void BSScript::Variable::Set(float aValue) noexcept
{
    Reset();

    type = kFloat;
    data.f = aValue;
}

template <> void BSScript::Variable::Set(bool aValue) noexcept
{
    Reset();

    type = kBoolean;
    data.b = aValue;
}

template <> void BSScript::Variable::Set(const char* acpValue) noexcept
{
    Reset();

    type = kString;
    auto* pStr = reinterpret_cast<BSFixedString*>(&data.s);
    pStr->Set(acpValue);
}

BSScript::Object* BSScript::Variable::GetObject() const noexcept
{
    if (type > Type::kMax)
    {
        const bool isArray = type & 1;
        if (isArray)
            return nullptr;
    }
    else if (type != Type::kObject)
        return nullptr;

    return data.pObj;
}

bool BSScript::IFunctionArguments::Statement::SetSize(uint32_t aCount) noexcept
{
    ENGINE_FUNCTION(s_setSize, 53915);
    return s_setSize(this, aCount);
}

bool BSScript::IVirtualMachine::Call(uint64_t aHandle, const BSFixedString& acClass, const BSFixedString& acFunction,
                                     IFunctionArguments& aArguments, IStackCallbackFunctor* apCallback)
{
    apCallback->refCount = 1;
    void* pLeft = apCallback;
    const bool cQueued = aHandle ? DispatchMethodCall(aHandle, acClass, acFunction, &aArguments, &pLeft)
                                 : DispatchStaticCall(acClass, acFunction, &aArguments, &pLeft);
    // A dispatch takes a BSTSmartPointer by reference. Drop only the reference it left us.
    auto* pCallback = static_cast<IStackCallbackFunctor*>(pLeft);
    if (pCallback && _InterlockedDecrement(reinterpret_cast<volatile long*>(&pCallback->refCount)) == 0)
        delete pCallback;
    return cQueued;
}

uint32_t BSScript::Stack::GetPageForFrame(StackFrame* apFrame)
{
    ENGINE_FUNCTION(getPageForFrame, 104483);
    return getPageForFrame(this, apFrame);
}

BSScript::Variable* BSScript::Stack::GetStackFrameVariable(StackFrame* apFrame, uint32_t aIndex, uint32_t aPageHint)
{
    ENGINE_FUNCTION(getStackFrameVariable, 104484);
    return getStackFrameVariable(this, apFrame, aIndex, aPageHint);
}
