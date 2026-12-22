/* Hold the VGC1 layout and field history while changing the mapped DPC range. */
#include "rdp/rdp_test.h"

#define DPC_IDLE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.9.vi_h_start_dpc")))

enum {
    DPC_IDLE_MAGIC = 0x56474431, /* VGD1 */
    DPC_DRAINED = 0, DPC_EMPTY, DPC_FROZEN, DPC_TREATMENTS,
};
enum {
    DPC_OBSERVERS = 2, DPC_ARMS = DPC_TREATMENTS * DPC_OBSERVERS,
    DPC_ROWS = DPC_ARMS * EDGE_VISITS,
    DPC_PREFIX_BYTES = 32, DPC_LIST_BYTES = 512,
    DPC_BAD_STATE = 0x80, DPC_BAD_OBSERVER = 0x100, DPC_BAD_MATCH = 0x200, DPC_BAD_TIMING = 0x400,
    DPC_FREEZE = 0x2, DPC_CBUF_READY = 0x80, DPC_PIPE_BUSY = 0x20,
};

struct dpc_tap {
    uint32_t lo, status, start, current, end, cmd_busy, mi, hi;
};
struct dpc_trial {
    struct field_trial field;
    uint32_t treatment, observer;
    struct dpc_tap pre;
    struct devices before, after;
    uint32_t post_irq, post_current, post_status, post_ack;
};

#define dpc_live (*(struct dpc_tap *)ACCU_SCRATCH(h_start_clear_plan))
#define dpc_commands ACCU_SCRATCH_ARRAY(h_start_dpc_commands, uint32_t)
extern const uint32_t accu_h_dpc_code[], accu_h_dpc_code_end[], accu_h_dpc_reads[], accu_h_dpc_resume[];

_Static_assert(sizeof(struct dpc_tap) == 32 && sizeof(struct dpc_trial) == 552 &&
               DPC_PREFIX_BYTES + DPC_LIST_BYTES == ACCU_h_start_dpc_commands_BYTES &&
               sizeof(struct header) + DPC_ROWS * sizeof(struct dpc_trial) <= ACCU_probe_packet_BYTES,
               "VGD1 packet and command layout");

DPC_IDLE_CODE static bool install_dpc_tap(bool read)
{
    const size_t bytes = 4 * (accu_h_dpc_code_end - accu_h_dpc_code);
    uint32_t image[ACCU_h_start_dpc_code_BYTES / 4];
    if (bytes > sizeof image)
        return false;
    memcpy(image, accu_h_dpc_code, bytes);
    image[accu_h_dpc_resume - accu_h_dpc_code] =
        jump((uintptr_t)ACCU_SCRATCH(h_start_edge_code) +
             4 * (accu_h_start_edge_tap - accu_h_start_edge_code));
    if (!read) {
        uint32_t *const slots = image + (accu_h_dpc_reads - accu_h_dpc_code);
        for (unsigned i = 0; i < H_DPC_READS; ++i)
            slots[i] = ((slots[i] & 0x001f0000) >> 5) | 0x25; /* OR rt,zero,zero */
    }
    accu_install_code(ACCU_SCRATCH(h_start_dpc_code), image, bytes);
    return true;
}

DPC_IDLE_CODE static bool command_guards(void)
{
    const volatile uint32_t *const words = UncachedAddr(dpc_commands);
    for (unsigned i = 0; i < ACCU_h_start_dpc_commands_BYTES / 4; ++i) {
        const bool sync = i == DPC_PREFIX_BYTES / 4 - 2 || i == ACCU_h_start_dpc_commands_BYTES / 4 - 2;
        if (words[i] != (sync ? 0xe9000000u : 0))
            return false;
    }
    return true;
}

DPC_IDLE_CODE static uint32_t prepare_dpc(unsigned treatment, uint32_t address)
{
    /* Each treatment runs the same FullSync and ACK before the test-owned
       doorbell. Allow the optional frozen fetch to settle before VGC1's
       two-field preparation of the timed load. */
    dpc[DPC_START] = address - 8;
    dpc[DPC_END] = address;
    fence();
    if (!accu_rdp_wait_dp() || dpc[DPC_CURRENT] != address)
        return EDGE_BAD_SETUP;
    *mi_mode = 0x800;
    fence();
    if (treatment != DPC_DRAINED) {
        const bool frozen = treatment == DPC_FROZEN;
        if (frozen)
            dpc[DPC_STATUS] = 0x8; /* SET_FREEZE */
        dpc[DPC_START] = address;
        dpc[DPC_END] = address + (frozen ? DPC_LIST_BYTES : 0);
        fence();
    }
    return wait_line(0) ? 0 : EDGE_BAD_SETUP;
}

DPC_IDLE_CODE static bool dpc_endpoint(unsigned treatment, uint32_t address,
                                       uint32_t status, uint32_t start, uint32_t current,
                                       uint32_t end, uint32_t irq)
{
    if (irq & MI_DP)
        return false;
    if (treatment == DPC_FROZEN)
        return (status & DPC_FREEZE) && start == address && end == address + DPC_LIST_BYTES &&
               current >= start && current < end && !((current - start) & 7);

    const bool empty = treatment == DPC_EMPTY;
    const uint32_t mode = DPC_BUSY | DPC_FREEZE | DPC_CBUF_READY | DPC_PIPE_BUSY | 1;
    return (status & mode) == (DPC_CBUF_READY | (empty ? DPC_PIPE_BUSY : 0)) &&
           start == address - (empty ? 0 : 8) && current == address && end == address;
}

DPC_IDLE_CODE static uint32_t dpc_trial_flags(const struct dpc_trial *r, uint32_t address)
{
    const struct sample *const s = &r->field.trial.s;
    const struct dpc_tap *const tap = &r->pre;
    const struct devices *const a = &r->before, *const b = &r->after;
    /* The frozen command-busy timer runs even while CURRENT is held. */
    const bool idle = r->treatment != DPC_FROZEN;
    if (!dpc_endpoint(r->treatment, address, a->dpc, a->start, a->current, a->end, a->mi) ||
        !dpc_endpoint(r->treatment, address, b->dpc, b->start, b->current, b->end, b->mi) ||
        a->current != b->current || (idle && a->cmd_busy != b->cmd_busy))
        return DPC_BAD_STATE;
    const uint32_t planned = s->next.hi + s->probe_age - H_DPC_LEAD;
    if (tap->lo - planned > 16 || tap->hi - tap->lo > H_DPC_LEAD ||
        s->start - tap->hi > H_DPC_LEAD)
        return DPC_BAD_OBSERVER;
    if (r->observer) {
        if (!dpc_endpoint(r->treatment, address, tap->status, tap->start, tap->current, tap->end, tap->mi) ||
            tap->current != a->current || (idle && tap->cmd_busy != a->cmd_busy))
            return DPC_BAD_STATE;
    } else if (tap->status | tap->start | tap->current | tap->end | tap->cmd_busy | tap->mi) {
        return DPC_BAD_OBSERVER;
    }
    return 0;
}

DPC_IDLE_CODE static bool dpc_match(const struct sample *a, const struct sample *b)
{
    return cadence_intersects(a->start, &a->next, b->start, &b->next) &&
           a->write_lo - a->launch.hi <= b->write_hi - b->launch.lo &&
           b->write_lo - b->launch.hi <= a->write_hi - a->launch.lo;
}

DPC_IDLE_CODE void accu_vi_h_start_dpc(struct accu_result *result)
{
    if (!accu_probe_claim_rdp_ai_video(result))
        return;
    struct header *const h = (void *)ACCU_SCRATCH(probe_packet);
    struct dpc_trial *const rows = (void *)(h + 1);
    const size_t bytes = sizeof *h + DPC_ROWS * sizeof *rows;
    const uint32_t address = PhysicalAddr(dpc_commands) + DPC_PREFIX_BYTES;
    memset(h, 0, bytes);
    h->magic = DPC_IDLE_MAGIC;
    h->stride = sizeof *rows;
    h->total = DPC_ROWS;
    h->ring = PhysicalAddr(target);
    h->origin = PhysicalAddr(framebuffer);
    h->code = (uintptr_t)ACCU_SCRATCH(h_start_edge_code);
    h->write_pc = h->code + 4 * (accu_h_start_edge_write - accu_h_start_edge_code);
    h->load_pc = h->code + 4 * (accu_h_start_edge_load - accu_h_start_edge_code) + 4;
    if (!install_observer(true, false, (uintptr_t)ACCU_SCRATCH(h_start_dpc_code), 0)) {
        h->failed = EDGE_BAD_SETUP;
        goto done;
    }

    seed();
    memset(dpc_commands, 0, ACCU_h_start_dpc_commands_BYTES);
    dpc_commands[DPC_PREFIX_BYTES / 4 - 2] = 0xe9000000u;
    dpc_commands[ACCU_h_start_dpc_commands_BYTES / 4 - 2] = 0xe9000000u;
    data_cache_hit_writeback(dpc_commands, ACCU_h_start_dpc_commands_BYTES);
    disable_interrupts();
    if (!drain_empty_ai() || !configure_vi(h->vi) || !wait_line(522)) {
        h->failed = EDGE_BAD_SETUP;
    } else {
        vi[12] = X_ADVANCE;
        fence();
        h->vi[12] = vi[12];
        for (unsigned i = 0; i < DPC_ROWS; ++i) {
            struct dpc_trial *const r = &rows[i];
            struct trial *const t = &r->field.trial;
            t->visit = i / DPC_ARMS;
            const unsigned key = t->visit ? DPC_ROWS - 1 - i : i;
            r->treatment = key / DPC_OBSERVERS;
            r->observer = key % DPC_OBSERVERS;
            t->mode = 2; /* Held closed. */
            t->phase = EDGE_WRITES - 1;
            r->field.history.fields = 1;
            const bool frozen = r->treatment == DPC_FROZEN;
            const struct tap_plan tap = {taps[EDGE_TAPS - 1].age, H_EDGE_FIELD | H_EDGE_LONG, frozen};
            if (!install_dpc_tap(r->observer)) {
                h->failed |= EDGE_BAD_SETUP;
                break;
            }
            t->flags = prepare_dpc(r->treatment, address);
            dpc_live = (struct dpc_tap){0};
            if (!t->flags) {
                sample_devices(&r->before);
                measure(t, lines[0], &r->field.history, NULL, &tap);
                r->pre = dpc_live;
                sample_devices(&r->after);
                if (!t->flags)
                    t->flags |= dpc_trial_flags(r, address);
            }

            if (frozen) {
                dpc[DPC_STATUS] = 0x4; /* CLR_FREEZE */
                fence();
                if (!accu_rdp_wait_dp())
                    t->flags |= DPC_BAD_STATE;
            }
            r->post_irq = *mi;
            r->post_current = dp[DPC_CURRENT];
            r->post_status = dp[DPC_STATUS];
            *mi_mode = 0x800;
            fence();
            r->post_ack = *mi;
            if (!!(r->post_irq & MI_DP) != frozen || (r->post_ack & MI_DP) ||
                r->post_current != address + (frozen ? DPC_LIST_BYTES : 0) ||
                !command_guards())
                t->flags |= DPC_BAD_STATE;
            h->failed |= t->flags;
            ++h->complete;
            if ((r->post_ack & MI_DP) || r->post_current != address + (frozen ? DPC_LIST_BYTES : 0))
                break;
        }
    }
    if (!h->failed) {
        for (unsigned visit = 0; visit < EDGE_VISITS; ++visit) {
            const struct dpc_trial *const cohort = rows + visit * DPC_ARMS;
            for (unsigned i = 0; i < DPC_ARMS; ++i) {
                const struct sample *const a = &cohort[i].field.trial.s;
                for (unsigned j = 0; j < i; ++j)
                    if (!dpc_match(a, &cohort[j].field.trial.s))
                        h->failed |= DPC_BAD_MATCH;
                if (cohort[i].treatment != DPC_FROZEN) {
                    /* Original VGC1 and VGD1 held-closed 64-load service. */
                    const uint32_t elapsed = a->end - a->start;
                    if (!accu_timing_in_range(elapsed, 1058, 1074))
                        h->failed |= DPC_BAD_TIMING;
                }
            }
        }
    }
    enable_interrupts();
done:
    data_cache_hit_writeback(h, bytes);
    accu_probe_capture(ACCU_DCACHE_ZERO_FIRST_STORE, h, bytes);
    accu_exact_scored(result, h->failed, DPC_BAD_TIMING);
}
