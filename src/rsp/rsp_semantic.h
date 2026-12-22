#ifndef ACCU64_RSP_SEMANTIC_H
#define ACCU64_RSP_SEMANTIC_H
#include "cpu/semantic.h"
#include "rdram_fixtures.h"

#define RSP_VEC(fn, vd, vs, vt, e)                                                                 \
    (0x4a000000u | ((e) << 21) | ((vt) << 16) | ((vs) << 11) | ((vd) << 6) | (fn))
#define RSP_MEM(store, kind, vt, base, e, offset)                                                  \
    ((store ? 0xe8000000u : 0xc8000000u) | ((base) << 21) | ((vt) << 16) | ((kind) << 11) |        \
     ((e) << 7) | ((offset) & 127))
#define rsp_code ACCU_SCRATCH_ARRAY(semantic_rsp_code, uint32_t)

bool rsp_semantic_begin(struct accu_result *);
void rsp_semantic_end(void);
bool rsp_semantic_run(unsigned words);
void rsp_semantic_write(unsigned address, const void *, unsigned bytes);
void rsp_semantic_read(unsigned address, void *, unsigned bytes);
void rsp_semantic_acc(unsigned *words, const int64_t acc[8]);
unsigned rsp_semantic_element(unsigned e, unsigned lane);
extern volatile uint32_t *const semantic_dmem;

#endif
