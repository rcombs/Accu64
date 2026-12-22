#define LX_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.19.rdram_dpc_launch")))
#define LX_DATA __attribute__((section(".rodata.accu64.after_scopes.final.19.rdram_dpc_launch")))

enum {
    LX_MAGIC = 0x444c5831, /* DLX1 */
    LX_INC = 0, LX_DIP, LX_FAMILIES,
};
enum {
    LX_ANCHOR = 48, LX_OBSERVERS = 4, LX_GATES = 3, LX_MODES = 4,
    LX_ROWS = LX_FAMILIES * VISITS * 2 * 2 * LX_GATES * LX_MODES * LX_OBSERVERS,
};
static const uint16_t lx_gates[LX_FAMILIES][LX_GATES] LX_DATA = {{188, 190, 192}, {190, 192, 194}};
struct lx_plan { struct incumbent_plan base; uint32_t address, wait; };
struct lx_clock {
    struct incumbent_clock base;
    uint32_t entry;
    struct stamp read;
    uint32_t read_value, release_hi;
    struct stamp start;
};
struct lx_row {
    uint32_t family, visit, swap, background, gate, mode, observer, probe, flags;
    uint32_t source, follower, owner, target, ri_before, ri_after;
    uint32_t entry, epoch;
    struct stamp beam, read, owner_offer, release, start, end, sp_done, dp_done, demand, fullsync, irq;
    uint32_t read_value, settled_value, local_slot, local_status, local_current, local_end, local_before_end,
             local_sp, local_value, queue, sp_status, sp_dram, sp_len, dp_status, dp_current, dp_end, mi, ack,
             tag_hi, tag_lo, source_word, sham_word, errors;
};
struct lx_report {
    uint32_t magic, version, count, completed, flags, stride, code, read_pc,
             rsp_offer_pc, demand_pc, line, h, v, control, owner, owner_end, anchor, delay;
    struct lx_row rows[LX_ROWS];
};
enum { LX_STAGE = (sizeof(struct lx_clock) + 31) & ~31u };
#define LX_RECORD (*(struct lx_clock *)ACCU_SCRATCH(probe_packet))
#define lx (*(struct lx_report *)((uint8_t *)ACCU_SCRATCH(probe_packet) + LX_STAGE))

_Static_assert(offsetof(struct lx_plan, address) == LX_PLAN_ADDR && offsetof(struct lx_plan, wait) == LX_PLAN_WAIT &&
               offsetof(struct lx_clock, entry) == LX_CLOCK_ENTRY && offsetof(struct lx_clock, read) == LX_CLOCK_READ_LO &&
               offsetof(struct lx_clock, start) == LX_CLOCK_START_LO && sizeof(struct lx_row) == 248 &&
               LX_STAGE + sizeof lx <= ACCU_probe_packet_BYTES, "DPC launch cross-check packet and worker ABI");

extern const uint32_t accu_lx_cpu[], accu_lx_cpu_end[], accu_lx_access[], accu_lx_enter_owner[];
extern const uint32_t accu_lx_gate[], accu_lx_enter_poll[];

static LX_CODE bool lx_install(void)
{
    const size_t base = 4 * (accu_row_inc_end - accu_row_cpu);
    const size_t size = 4 * (accu_lx_cpu_end - accu_lx_cpu);
    if (base + size > ACCU_grant_inc_code_BYTES || base % 32)
        return false;
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const extra = code + base / 4;
    accu_install_code(code, accu_row_cpu, base);
    accu_install_code(extra, accu_lx_cpu, size);
    volatile uint32_t *const worker = UncachedAddr(code), *const tail = UncachedAddr(extra);
    worker[accu_row_inc_dispatch - accu_row_cpu] = inc_branch(code + (accu_row_inc_dispatch - accu_row_cpu), extra);
    worker[accu_row_inc_save_site - accu_row_cpu] = inc_branch(accu_row_inc_save_site, accu_row_inc_save);
    worker[accu_row_inc_gate - accu_row_cpu] =
        inc_branch(code + (accu_row_inc_gate - accu_row_cpu), extra + (accu_lx_gate - accu_lx_cpu));
    tail[accu_lx_enter_owner - accu_lx_cpu] =
        inc_branch(extra + (accu_lx_enter_owner - accu_lx_cpu), code + (accu_row_inc_worker - accu_row_cpu));
    tail[accu_lx_enter_poll - accu_lx_cpu] =
        inc_branch(extra + (accu_lx_enter_poll - accu_lx_cpu), code + (accu_row_inc_poll_hook - accu_row_cpu));
    fence();
    inst_cache_hit_invalidate(code, base + size);
    return true;
}

static LX_CODE void lx_read_slot(bool read)
{
    uint32_t *const code = (void *)ACCU_SCRATCH(grant_inc_code);
    uint32_t *const body = code + (accu_row_inc_end - accu_row_cpu) + (accu_lx_access - accu_lx_cpu);
    *(volatile uint32_t *)UncachedAddr(body) = read ? *accu_lx_access : 0x0140b025u; /* or r22,r10,zero */
    fence();
    inst_cache_hit_invalidate(body, sizeof *body);
}

static LX_CODE void lx_record(struct lx_row *out, const struct dip_row *beam)
{
    const struct incumbent_clock *const record = &LX_RECORD.base;
    const struct row_history_clock *const c = &record->base;
    out->entry = LX_RECORD.entry;
    out->epoch = c->epoch;
    out->beam = beam->beam;
    out->ri_before = beam->ri_before;
    out->read = LX_RECORD.read;
    out->owner_offer = (struct stamp){c->aux_offer, c->retouch_value};
    out->release = (struct stamp){c->sp_offer, LX_RECORD.release_hi};
    out->start = LX_RECORD.start;
    out->end = (struct stamp){c->dp_offer, record->dp_offer_hi};
    out->sp_done = (struct stamp){record->sp_negative, c->sp_done};
    out->dp_done = (struct stamp){record->dp_negative, c->dp_done};
    out->demand = c->demand;
    out->read_value = LX_RECORD.read_value ^ LX_CONSUME;
    out->settled_value = c->result ^ PGO_CONSUME;
    if (c->timeout || c->prime != (PRIME ^ PGO_CONSUME) || out->settled_value != DEMAND ||
        (int32_t)(out->read.lo - out->entry) < 0 ||
        (int32_t)(out->read.hi - out->read.lo) < 0 ||
        (int32_t)(out->epoch - out->read.hi) < 0 ||
        (out->mode & 2 && (int32_t)(out->epoch - out->entry) < LX_ANCHOR) ||
        (int32_t)(out->owner_offer.lo - out->epoch) < 0 ||
        (int32_t)(out->release.lo - out->owner_offer.hi) < 0 ||
        (int32_t)(out->release.hi - out->release.lo) < 0 ||
        (int32_t)(out->start.lo - out->epoch) < (int32_t)out->gate ||
        (int32_t)(out->start.hi - out->start.lo) < 0 ||
        (int32_t)(out->end.lo - out->start.hi) < 0 ||
        (int32_t)(out->end.hi - out->end.lo) < 0 ||
        (int32_t)(c->demand.lo - c->epoch) < INC_AGE ||
        (int32_t)(c->demand.lo - c->sp_done) < 0 ||
        (int32_t)(c->demand.lo - c->dp_done) < 0)
        out->flags |= BAD_CLOCK;
}

static LX_CODE void lx_visit(unsigned family, unsigned visit, unsigned swap, unsigned background,
                             unsigned gate, unsigned mode, unsigned observer)
{
#include "rdram_dpc_launch_visit.inc"
}

static LX_CODE void lx_matrix(void)
{
    for (unsigned v = 0; v < VISITS && !lx.flags; ++v)
        for (unsigned f = 0; f < LX_FAMILIES && !lx.flags; ++f) {
            const unsigned family = ordered(f, LX_FAMILIES, v);
            for (unsigned s = 0; s < 2 && !lx.flags; ++s)
                for (unsigned b = 0; b < 2 && !lx.flags; ++b)
                    for (unsigned g = 0; g < LX_GATES && !lx.flags; ++g)
                        for (unsigned o = 0; o < LX_OBSERVERS && !lx.flags; ++o)
                            for (unsigned m = 0; m < LX_MODES && !lx.flags; ++m)
                                lx_visit(family, v, ordered(s, 2, v), ordered(b, 2, v),
                                         lx_gates[family][ordered(g, LX_GATES, v)], ordered(m, LX_MODES, v),
                                         ordered(o, LX_OBSERVERS, v));
        }
}

LX_CODE void accu_rdram_dpc_launch_crosscheck(struct accu_result *result)
{
#define LX_SCOPE_MAGIC LX_MAGIC
#define LX_SCOPE_ROWS LX_ROWS
#define LX_SCOPE_MATRIX lx_matrix
#include "rdram_dpc_launch_scope.inc"
#undef LX_SCOPE_MATRIX
#undef LX_SCOPE_ROWS
#undef LX_SCOPE_MAGIC
}
