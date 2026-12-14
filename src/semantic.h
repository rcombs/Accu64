#ifndef ACCU64_SEMANTIC_H
#define ACCU64_SEMANTIC_H

#include "accu64.h"
#include <libdragon.h>

/* Exact, untimed instruction probes. Generated code and exception records
 * have fixed scratch addresses; recovery uses a resident assembly landing pad. */
#define SEM_CODE 0x801a0000
#define SEM_CODE_BYTES 0x400
#define SEM_TRAP 0xa01a3000
#define SEM_TRAP_BYTES 0x80
#define SEM_FR 0x04000000u
#define SEM_SENTINEL UINT64_C(0x13579bdf2468ace0)

struct semantic_log {
    uint32_t checks, failures, arm, field;
    uint64_t actual, expected;
    uint32_t cause, epc, status, fcsr;
    uint64_t badvaddr;
    uint32_t id, elapsed;
};

struct semantic_cpu {
    uint64_t gpr[4], hi, lo, fp[4];
    uint32_t fcsr, status, normal, reserved;
};
struct semantic_trap {
    uint32_t hits, cause, epc, status;
    uint64_t badvaddr, context, xcontext, entryhi;
    uint32_t fcsr, vector, recovery, kernel_status;
};

bool semantic_cpu_begin(struct accu_result *);
void semantic_cpu_end(void);
void semantic_cpu_run(struct semantic_cpu *, const uint32_t *, unsigned words);
/* Mapped execution exits through an appended SYSCALL; RE user fetches swap
 * instruction words within each doubleword. Entry must map semantic_code. */
void semantic_cpu_run_mapped(struct semantic_cpu *, const uint32_t *, unsigned words,
                             uint32_t entry);
const volatile struct semantic_trap *semantic_cpu_trap(void);
void semantic_cpu_enter(struct semantic_cpu *, void *code);
extern const uint32_t semantic_cpu_recovery[];

struct semantic_tlb_entry {
    uint64_t hi;
    uint32_t lo0, lo1, mask, index;
};
bool semantic_tlb_begin(struct accu_result *);
void semantic_tlb_end(void);
struct semantic_tlb_entry semantic_tlb_read(unsigned index);
void semantic_tlb_regs(struct semantic_tlb_entry);
void semantic_tlb_write(struct semantic_tlb_entry);
struct semantic_cpu semantic_cpu_init(void);

void semantic_check(struct semantic_log *, unsigned arm, unsigned field, uint64_t actual,
                    uint64_t expected);
void semantic_reset(struct semantic_log *, unsigned id);
void semantic_cleanup_check(unsigned field, uint64_t actual, uint64_t expected);
void semantic_finish(struct accu_result *, struct semantic_log *);
void semantic_emit(unsigned id, const struct semantic_log *, struct text_chunk *, accu_text_line);

/* Small encoder shared by the independently authored CPU and RSP guests. */
#define SEM_R(rs, rt, rd, sh, fn) (((rs) << 21) | ((rt) << 16) | ((rd) << 11) | ((sh) << 6) | (fn))
#define SEM_I(op, rs, rt, imm) (((uint32_t)(op) << 26) | ((rs) << 21) | ((rt) << 16) | ((imm) & 0xffff))
#define SEM_COP1(fmt, ft, fs, fd, fn)                                                              \
    (0x44000000u | ((fmt) << 21) | ((ft) << 16) | ((fs) << 11) | ((fd) << 6) | (fn))

#endif
