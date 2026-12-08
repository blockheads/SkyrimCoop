#pragma once

#include <xbyak/xbyak.h>
#include <mem/mem.h>

#include <Hooks/SkseBranchPatch.h> // RipAllocateN: stubs within a branch's reach of the game

namespace Hooks
{
    // Wraps the generator in a core stub page.
    struct CodeGenerator : Xbyak::CodeGenerator
    {
        // Warning(Force): Ensure those are exponents of 2.
        static constexpr size_t kDefaultAllocStubsize = 64;

        explicit CodeGenerator(const size_t aAllocSize = kDefaultAllocStubsize) :
            Xbyak::CodeGenerator(aAllocSize, RipAllocateN(aAllocSize)){}

        void jmp_S(const mem::pointer acEa) {
            Xbyak::CodeGenerator::jmp(acEa.as<const void*>());
        }
    };
}
