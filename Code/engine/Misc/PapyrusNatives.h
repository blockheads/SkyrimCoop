#pragma once

#include <Misc/GameVM.h>

#include <string>

struct TESForm;
struct TESObjectREFR;

// The engine's Papyrus natives by name, from any thread: the VM registers them off the main thread too (104788).
// Filled by our hook on that registration (Papyrus/VirtualMachine.cpp); PAPYRUS_FUNCTION reads it.
namespace PapyrusNatives
{
void Add(const std::string& acNamespace, const std::string& acFunction, void* apFunction) noexcept;
[[nodiscard]] const void* Get(const std::string& acNamespace, const std::string& acFunction) noexcept;
// Every native as "<namespace>::<name> <address>" lines, and those lines read back (a cog swap's hand-off).
[[nodiscard]] std::string Lines() noexcept;
size_t AddLines(const std::string& acLines) noexcept;
} // namespace PapyrusNatives

template <class Return, class Type, class... Args> struct PapyrusFunction
{
    using TFunction = Return(*)(BSScript::IVirtualMachine*, uint32_t, const Type*, Args...);

    explicit PapyrusFunction(const void* apAddress)
        : m_pFunction(reinterpret_cast<TFunction>(const_cast<void*>(apAddress)))
    {
    }

    Return operator()(const Type* apThis, Args... args) const noexcept { return m_pFunction(GameVM::Get()->virtualMachine, 0, apThis, std::forward<Args>(args)...); }

private:
    TFunction m_pFunction;
};

template <class Return, class... Args> struct GlobalPapyrusFunction
{
    using TFunction = Return(*)(BSScript::IVirtualMachine*, Args...);

    explicit GlobalPapyrusFunction(const void* apAddress)
        : m_pFunction(reinterpret_cast<TFunction>(const_cast<void*>(apAddress)))
    {
    }

    Return operator()(Args... args) const noexcept { return m_pFunction(GameVM::Get()->virtualMachine, std::forward<Args>(args)...); }

private:
    TFunction m_pFunction;
};

struct RefrOrInventoryObj
{
    const TESObjectREFR* pRefr;
    TESForm* pInventoryForm;
    uint16_t itemCount;
};

template <class Return, class Type, class... Args> struct LatentPapyrusFunction
{
    using TFunction = Return(*)(BSScript::IVirtualMachine*, uint32_t, const RefrOrInventoryObj&, Args...);

    explicit LatentPapyrusFunction(const void* apAddress)
        : m_pFunction(reinterpret_cast<TFunction>(const_cast<void*>(apAddress)))
    {
    }

    Return operator()(const Type* apThis, Args... args) const noexcept
    {
        RefrOrInventoryObj self{apThis, nullptr, 0};

        return m_pFunction(GameVM::Get()->virtualMachine, 0, self, std::forward<Args>(args)...);
    }

private:
    TFunction m_pFunction;
};

#define PAPYRUS_FUNCTION(returnType, scope, name, ...) static const PapyrusFunction<returnType, scope, ##__VA_ARGS__> s_p##name(PapyrusNatives::Get(#scope, #name));
#define GLOBAL_PAPYRUS_FUNCTION(returnType, scope, name, ...) static const GlobalPapyrusFunction<returnType, ##__VA_ARGS__> s_p##name(PapyrusNatives::Get(#scope, #name));
#define LATENT_PAPYRUS_FUNCTION(returnType, scope, name, ...) static LatentPapyrusFunction<returnType, scope, ##__VA_ARGS__> s_p##name(PapyrusNatives::Get(#scope, #name));
