#ifndef ACCU64_SYSAD_ENDPOINT_GRADE_H
#define ACCU64_SYSAD_ENDPOINT_GRADE_H

#include <stdbool.h>
#include <stdint.h>

#define ENDPOINT_DPC_MASK 0xffffffu

enum { E_PIF, E_VI, E_SP_PC, E_DMEM, E_RAM, E_PIF_DMEM, E_DMEM_PIF, E_ROUTES };
enum { E_IDLE, E_POSTED, E_DRAINED, E_MODES };
enum { E_PREFIX, E_RETURN, E_USE, E_CUTS };
enum { E_MI, E_DPC, E_WIDTH, E_DMEM_WORD, E_RAM_WORD, E_PORTS };

static inline bool endpoint_read_valid(unsigned port, uint32_t value, uint32_t expected,
                                       uint32_t before, uint32_t after)
{
    if (port != E_DPC)
        return value == expected;
    return value <= ENDPOINT_DPC_MASK &&
           ((value - before) & ENDPOINT_DPC_MASK) <= ((after - before) & ENDPOINT_DPC_MASK);
}

static inline int endpoint_expected(unsigned route, unsigned mode, unsigned cut, unsigned port,
                                    unsigned gap, bool timer, unsigned phase)
{
    /* CPU clocks from the opening Count tap (VR4300 UM §6.3.3).
       The paired MFC0s consume one extra clock. Phase rotates with
       the realized prefix before selecting the quiet service time. */
    const bool mixed = route >= E_PIF_DMEM;
    const unsigned lead = gap + timer + mixed;
    const int prefix = 8 + lead;
    if (cut == E_PREFIX)
        return prefix;

    /* Keep short mixed trains as a holdout. The quiet end of the
       sweep is beyond the one- and two-word release curves. */
    if (mixed && gap != 64)
        return -1;

    static const uint8_t isolated[][3] = {
        [E_MI] = {13, 14, 14}, [E_DPC] = {24, 24, 25}, [E_WIDTH] = {24, 24, 25},
        [E_DMEM_WORD] = {30, 30, 31}, [E_RAM_WORD] = {34, 35, 35},
    };
    static const uint8_t floor[][3] = {
        [E_MI] = {30, 31, 30}, [E_DPC] = {38, 38, 37}, [E_WIDTH] = {38, 38, 37},
        [E_DMEM_WORD] = {44, 44, 43}, [E_RAM_WORD] = {54, 55, 54},
    };
    int clocks = prefix + isolated[port][(phase + lead) % 3];
    if (mode == E_POSTED && !mixed) {
        /* Across these open-row and device examples the occupied
           floor follows the phase of the SW. The primed RAM store
           shifts that common floor by six clocks. Same-word reads
           of DMEM and RAM carry their endpoint service separately. */
        const int busy = floor[port][phase % 3] + (route == E_RAM && port <= E_WIDTH ? 6 : 0);
        if (busy > clocks)
            clocks = busy;
    }
    return clocks - (cut == E_RETURN ? 2 : 0);
}

#endif
