#ifndef ACCU64_PI_DOMAIN_RELEASE_LAYOUT_H
#define ACCU64_PI_DOMAIN_RELEASE_LAYOUT_H

#include "pi_slow_tuple_layout.h"

#define PDR_BODY_BYTES 0xa0
#define PDR_PREFIX_WORDS 9
#define PDR_OFFER_WORDS 13
#define PDR_LOAD_SLOT (4 * (PDR_PREFIX_WORDS + PDR_OFFER_WORDS))
#define PDR_SHORT_OFFER (4 * PDR_PREFIX_WORDS)
#define PDR_BANK_LIMIT 2048

/* All five horizon arms share the offer runway and the JR PC. The
   redirect lands one aligned block beyond the fall-through block. */
#define PDH_JUMP 0x58
#define PDH_STRAIGHT 0x60
#define PDH_TARGET 0x80

#define PQC_LOAD (PDH_STRAIGHT + 12)
#define PQC_EARLY (PQC_LOAD - 16)
#define PQC_NEAR (PQC_LOAD - 4)

#define PDR_INNER 44
#define PDR_WORD 68
#define PDR_USED 72
#define PDR_WRITE_VALUE 76

#endif
