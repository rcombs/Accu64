#ifndef ACCU64_CPU_IDENTITY_H
#define ACCU64_CPU_IDENTITY_H

#include <stdint.h>

static inline uint32_t accu_cpu_prid(void)
{
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    return prid;
}

static inline uint32_t accu_cpu_fcr0(void)
{
    uint32_t fcr0;
    __asm__ volatile("cfc1 %0,$0" : "=r"(fcr0));
    return fcr0;
}

#endif
