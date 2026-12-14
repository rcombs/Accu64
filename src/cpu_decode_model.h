#ifndef ACCU64_CPU_DECODE_MODEL_H
#define ACCU64_CPU_DECODE_MODEL_H
#include <stdbool.h>
static inline bool semantic_cop1_defined(unsigned format, unsigned function)
{
    if (format == 16 || format == 17)
        return function <= 15 || (function >= 48 && function <= 63) || function == 36 ||
               function == 37 || (function == 32 && format != 16) ||
               (function == 33 && format != 17);
    return (format == 20 || format == 21) && (function == 32 || function == 33);
}
#endif
