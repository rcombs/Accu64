/* RHE1 is a destructive single-selection diagnostic. The matching
 * control moves only the target age and holds refresh off for longer.
 * Neither mode starts a DMA. Never run the challenge during a batch. */
#include "console_output.h"
#include <inttypes.h>

enum { RHE_ID = 2873, RHE_VISITS = 65, RHE_MAGIC = 0x52484531 };
struct rhe_sample {
    uint32_t read, disable, disabled, enable, enabled, before, during, after;
};
struct rhe_row {
    uint32_t age, lower, upper, origin;
    struct rhe_sample sample;
};
struct rhe_packet {
    uint32_t magic, version, control, returned, errors;
    struct rhe_row rows[RHE_VISITS];
};
_Static_assert(sizeof(struct rhe_sample) == 32 && sizeof(struct rhe_row) == 48, "RHE1 layout");
_Static_assert(sizeof(struct rhe_packet) <= ACCU_probe_packet_BYTES, "RHE1 capacity");
extern const uint32_t rhe_sampler[RFG_CODE_BYTES / 4];

static void refresh_edge_hang(struct accu_result *r)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(r, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool control = accu_test_argument() == 1;
    volatile struct rhe_packet *const p = (void *)CAPTURE;
    accu_probe_clear_buffers((void *)ACCU_SCRATCH(probe_packet), sizeof(*p));
    p->magic = RHE_MAGIC;
    p->version = 1;
    p->control = control;
    accu_install_code(CODE, rhe_sampler, RFG_CODE_BYTES);
    for (unsigned i = 0; i < RHE_VISITS; ++i) {
        volatile struct rhe_row *const row = &p->rows[i];
        const int offset = (i & 1) ? (int)(i + 1) / 2 : -(int)i / 2;
        const unsigned age = (control ? 470 : 970) + offset;
        row->age = age;
        struct accu_refresh_edge edge;
        if (!accu_refresh_begin(r) || refresh_read(VI_H_SYNC) != H_SYNC ||
            refresh_read(VI_LEAP) != LEAP) {
            p->errors = BAD_SETUP;
            break;
        }
        if (accu_console_interactive())
            accu_console_printf("ACCU64/1 RHETRY %u %u %u %u\n", RHE_ID, control, i, age);

        /* Acquire after USB. Leave three complete lines for the call and
         * I-cache fill. At origin+17100 the restore is ~338 Count into
         * a line in both modes. Guard cleanup sweeps 512 edges before
         * another attempt, including after a recoverable exception. */
        if (!accu_refresh_rising_window(r, true, &edge) || edge.upper - edge.lower >= 96) {
            p->errors = BAD_PHASE;
            break;
        }
        uint32_t origin = edge.lower + (edge.upper - edge.lower) / 2 + 3 * PERIOD;
        int returned = ((int (*)(volatile struct rhe_sample *, void *, uint32_t, unsigned))CODE)(
            &row->sample, CODE, origin, age);
        const bool resumed = accu_refresh_resume(r);
        accu_refresh_cleanup(r);
        if (!resumed || !returned || r->kind == ACCU_DIFFERENT) {
            p->errors = BAD_SETUP;
            break;
        }
        row->lower = edge.lower;
        row->upper = edge.upper;
        row->origin = origin;
        p->returned++;
        const struct rhe_sample s = row->sample;
        if (accu_console_interactive())
            accu_console_printf("ACCU64/1 RHERET %u %08" PRIx32 " %08" PRIx32 " %08" PRIx32
                                " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %" PRIu32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n",
                                i, edge.lower, edge.upper, origin, s.read - origin, s.disable - origin,
                                s.disabled - origin, s.enable - origin, s.enabled - origin,
                                s.before, s.during, s.after);
        if (!(s.before & RFG_ENABLE) || (s.during & RFG_ENABLE) ||
            ((s.before ^ s.after) & ~RFG_BANK) ||
            ((s.before ^ s.during) & ~(RFG_ENABLE | RFG_BANK)))
            p->errors |= BAD_STATE;
        if (s.read - origin - age > 4 || s.disable - s.read > STORE_SLACK ||
            s.disabled - s.disable > STORE_SLACK || s.enable - origin - 17100 > STORE_SLACK ||
            s.enabled - s.enable > STORE_SLACK)
            p->errors |= BAD_PHASE;
        if (p->errors)
            break;
    }
    accu_refresh_cleanup(r);
    accu_probe_capture(RHE_ID, (const void *)p, sizeof(*p));
    /* A missing return cannot be graded by the CPU. The last TRY has no
     * measured disable stamp. Edge overlap is uncertain even on hardware. */
    if (p->errors || r->kind == ACCU_DIFFERENT)
        accu_exact(r, p->errors ? p->errors : BAD_SETUP, 0);
    else if (control)
        accu_exact(r, p->returned, RHE_VISITS);
    else
        accu_observe(r, p->returned);
}
