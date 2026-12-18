#pragma once

#include <cstdint>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace ekaterina
{
class DenormalGuard
{
public:
    DenormalGuard() noexcept
    {
#if defined(__aarch64__)
        uint64_t fpcr;
        asm volatile ("mrs %0, fpcr" : "=r"(fpcr));
        saved = fpcr;
        fpcr |= uint64_t (1) << 24;
        asm volatile ("msr fpcr, %0" : : "r"(fpcr) : "memory");
#elif defined(__x86_64__) || defined(_M_X64)
        saved = _mm_getcsr();
        _mm_setcsr (unsigned (saved) | 0x8040u);
#endif
    }

    ~DenormalGuard()
    {
#if defined(__aarch64__)
        asm volatile ("msr fpcr, %0" : : "r"(saved) : "memory");
#elif defined(__x86_64__) || defined(_M_X64)
        _mm_setcsr (unsigned (saved));
#endif
    }

    DenormalGuard (const DenormalGuard&) = delete;
    DenormalGuard& operator= (const DenormalGuard&) = delete;

private:
    uint64_t saved = 0;
};
}
