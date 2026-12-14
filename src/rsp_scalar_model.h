#ifndef ACCU64_RSP_SCALAR_MODEL_H
#define ACCU64_RSP_SCALAR_MODEL_H
#include <stdint.h>
static inline uint32_t rsp_scalar_result(unsigned op, uint32_t a, uint32_t b)
{
    switch (op) {
    case 0x20:
    case 0x21:
        return a + b;
    case 0x22:
    case 0x23:
        return a - b;
    case 0x24:
        return a & b;
    case 0x25:
        return a | b;
    case 0x26:
        return a ^ b;
    case 0x27:
        return ~(a | b);
    case 0x2a:
        return (int32_t)a < (int32_t)b;
    case 0x2b:
        return a < b;
    case 0:
    case 4:
        return a << (b & 31);
    case 2:
    case 6:
        return a >> (b & 31);
    case 3:
    case 7:
        return (uint32_t)((int32_t)a >> (b & 31));
    default:
        return 0;
    }
}
#endif
