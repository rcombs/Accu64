#include "refresh_pause.h"
#include "rdp/rdp_test.h"
#include "scope_mailbox.h"
#include "sp_sustained_mixed_layout.h"

/* The CPU fetches instructions from the halted SP's IMEM.
   The same fixed slots are used in the paused and enabled visits. */
enum {
    SMX_FORWARD = 0x18, SMX_REVERSE, SMX_MAGIC = 0x534d5831,
    SMX_BASE = 0, SMX_MIXED, SMX_PRODUCT, SMX_FORMS,
    SMX_QUIET = 0, SMX_EDGE, SMX_WINDOWS,
    SMX_GATE_AGE = 2480, SMX_BANK_EARLY = 2720, SMX_BANK_LATE = 3050,
    SMX_BRACKET_MAX = 160, SMX_BAD_WINDOW = 64,
    SMX_IMAGE_WORDS = SMX_IMAGE_BYTES / 4, SMX_DATA_WORDS = 6,
};

static const struct { unsigned n; bool linear; } smx_designs[] = {
    {1, false}, {4, false}, {16, false}, {64, false}, {128, false},
    {1, true}, {4, true}, {16, true},
};
enum {
    SMX_DESIGNS = sizeof smx_designs / sizeof *smx_designs,
    SMX_CASES = SMX_DESIGNS * SMX_FORMS * 2,
    SMX_ROWS = SMX_CASES * PHASES * SMX_WINDOWS,
};

struct smx_timing {
    uint32_t stamp[6], land, terminal, drain, trips, mismatch, lo, hi, done;
};
struct smx_live {
    uint64_t save[9];
    uint32_t origin, phase, gate, groups;
    struct smx_timing timing;
};
struct smx_row {
    uint32_t groups, linear, form, occupied, phase, arm, flags;
    struct refresh_pause guard;
    uint32_t ri_before, ri_end, ri_stamp, resume_lo, resume_hi;
    struct smx_timing timing;
    uint32_t clocks, expected, data[SMX_DATA_WORDS];
};
struct smx_idle {
    struct refresh_pause guard;
    uint32_t lo, ri, hi;
};
struct smx_packet {
    uint32_t magic, version, profile, stride, expected, count, flags, origin, elapsed,
             runner, launch, ret, imem, data, h_sync, leap, ri_final, restored;
    struct snl_state before, after;
    struct smx_idle witness[2];
    uint32_t original_image[SMX_IMAGE_WORDS + 2], original_data[SMX_DATA_WORDS];
    struct smx_row rows[SMX_ROWS];
};

#define SMX_PACKET (*(struct smx_packet *)ACCU_SCRATCH(probe_packet))
#define SMX_STATE (*(struct smx_live *)(accu_scratch + SMX_LIVE_OFFSET))

extern const uint32_t smx_runner[], smx_launch[], smx_return[];
extern const uint32_t smx_prefix[], smx_group[], smx_tail[], smx_tail_end[], smx_alternate[];
extern const uint32_t smx_load[], smx_product[], smx_lo[], smx_hi[], smx_count[], smx_store[], smx_branch[], smx_delay[];

_Static_assert(SMX_LIVE_OFFSET + SMX_LIVE_BYTES <= CACHED_TARGET_OFFSET &&
    SMX_TARGET + SMX_IMAGE_BYTES < SMX_DATA - 4 && SMX_DATA + 20 < IMEM + 4096 &&
    sizeof SMX_STATE == SMX_LIVE_BYTES && offsetof(struct smx_live, timing) == SMX_OPEN &&
    offsetof(struct smx_live, timing.done) == SMX_DONE &&
    sizeof(struct smx_row) == 152 && offsetof(struct smx_packet, rows) == 1880 &&
    sizeof SMX_PACKET <= ACCU_probe_packet_BYTES, "SMX1 fixed live, code and packet placement");

static volatile uint32_t *const smx_code = (void *)SMX_TARGET;
static volatile uint32_t *const smx_data = (void *)SMX_DATA;
static volatile uint32_t smx_armed;
static exception_handler_t smx_previous;
static bool smx_saved;

static const uint32_t smx_seed[SMX_DATA_WORDS] = {
    GUARD, SMX_A, SMX_B, 0x51729cae, 0xcf615283, GUARD,
};

static void smx_resume(void)
{
    if (smx_armed) {
        const uint32_t now = *ri;
        if ((now ^ smx_armed) & ~RI_BANK)
            refresh_write(0xa4700010u, (smx_armed & ~RI_BANK) | (now & RI_BANK));
        smx_armed = 0;
    }
}

static void smx_fault(exception_t *exception)
{
    smx_resume();
    smx_previous(exception);
}

static void smx_restore(void)
{
    smx_resume();
    register_exception_handler(smx_previous);
    if (smx_saved) {
        for (unsigned i = 0; i < SMX_IMAGE_WORDS + 2; ++i)
            smx_code[(int)i - 1] = SMX_PACKET.original_image[i];
        for (unsigned i = 0; i < SMX_DATA_WORDS; ++i)
            smx_data[(int)i - 1] = SMX_PACKET.original_data[i];
        dma_barrier();
    }
    accu_probe_restore_sp_video();
}

static void smx_capture(struct accu_result *result)
{
    SMX_PACKET.ri_final = *ri;
    SMX_PACKET.elapsed = TICKS_READ() - SMX_PACKET.elapsed;
    SMX_PACKET.restored = smx_saved && !((SMX_PACKET.ri_final ^ SMX_PACKET.before.ri) & ~RI_BANK);
    for (unsigned i = 0; smx_saved && i < SMX_IMAGE_WORDS + 2; ++i)
        SMX_PACKET.restored &= smx_code[(int)i - 1] == SMX_PACKET.original_image[i];
    for (unsigned i = 0; smx_saved && i < SMX_DATA_WORDS; ++i)
        SMX_PACKET.restored &= smx_data[(int)i - 1] == SMX_PACKET.original_data[i];
    if (!SMX_PACKET.restored)
        SMX_PACKET.flags |= BAD_DATA;
    if (SMX_PACKET.count != SMX_ROWS)
        SMX_PACKET.flags |= BAD_PHASE;
    accu_probe_capture(ID, &SMX_PACKET, offsetof(struct smx_packet, rows) +
                       SMX_PACKET.count * sizeof(struct smx_row));
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, SMX_PACKET.flags, BAD_TIMING);
}

static bool smx_pilot(unsigned i, unsigned age)
{
    struct smx_idle *const p = &SMX_PACKET.witness[i];
    if (!refresh_pause_guard(&smx_armed, &p->guard, true, true))
        return false;
    /* Independent reference only. The timed paths take no RI samples
       between their opening and closing hot Count triplets. */
    const uint32_t target = p->guard.upper + age;
    while ((int32_t)(TICKS_READ() - target) < 0) {}
    p->lo = TICKS_READ();
    p->ri = *ri;
    p->hi = TICKS_READ();
    return p->hi - target <= 64 && p->guard.upper - p->guard.lower <= SMX_BRACKET_MAX &&
        (p->ri & ~RI_BANK) == (SMX_PACKET.before.ri & ~RI_BANK) && !!(p->ri & RI_BANK) == !i;
}

static void smx_image(uint32_t *image, unsigned groups, bool linear, unsigned form, bool occupied)
{
    const unsigned blocks = linear ? groups : 1;
    memset(image, 0, SMX_IMAGE_BYTES);
    memcpy(image, smx_prefix, SMX_PREFIX);
    uint32_t *group = image + SMX_PREFIX / 4;
    for (unsigned i = 0; i < blocks; ++i, group += SMX_GROUP / 4) {
        memcpy(group, smx_group, SMX_GROUP);
        if (form != SMX_BASE) {
            unsigned index = smx_load - smx_group;
            group[index] = smx_alternate[0];
            group[index + 1] = smx_alternate[1];
            index = smx_store - smx_group;
            group[index] = smx_alternate[5];
            group[index + 1] = smx_alternate[6];
        }
        if (form == SMX_PRODUCT) {
            group[smx_product - smx_group] = smx_alternate[2];
            group[smx_lo - smx_group] = smx_alternate[3];
            group[smx_hi - smx_group] = smx_alternate[4];
        }
        if (linear)
            group[smx_branch - smx_group] = smx_alternate[7];
        if (occupied) {
            group[smx_delay - smx_group] = group[smx_count - smx_group];
            group[smx_count - smx_group] = 0;
        }
    }
    memcpy(group, smx_tail, SMX_TAIL);
    smx_code[-1] = smx_code[SMX_IMAGE_WORDS] = GUARD;
    for (unsigned i = 0; i < SMX_IMAGE_WORDS; ++i)
        smx_code[i] = image[i];
    dma_barrier();
}

static unsigned smx_phase_grade(struct smx_row *r)
{
    const uint32_t *const stamp = r->timing.stamp;
    const unsigned half = stamp[1] - stamp[0] - 1u;
    const uint32_t age = stamp[2] - r->guard.upper;
    const struct smx_idle *const before = &SMX_PACKET.witness[0], *const after = &SMX_PACKET.witness[1];
    const unsigned width = r->guard.upper - r->guard.lower;
    const unsigned early = before->lo - before->guard.upper;
    const unsigned late = after->hi - after->guard.lower;
    /* Use both pilots with the full uncertainty of this visit's
       rising edge. A shorter enabled observation can also check
       BANK low before an entire second line has elapsed. */
    if (!r->timing.done || !accu_count_phase_cycles(stamp, &r->clocks) ||
        2 * ((stamp[2] - SMX_PACKET.origin) % 3) + half != r->phase ||
        age < SMX_GATE_AGE || age + width >= early ||
        stamp[3] - r->guard.upper <= late ||
        (r->timing.land - stamp[2]) > 128 ||
        (r->timing.terminal - r->timing.land) >= TICKS_FROM_MS(2) ||
        (r->timing.drain - r->timing.terminal) > 256 || (stamp[3] - r->timing.drain) > 128)
        return BAD_PHASE;
    if (r->arm == SMX_EDGE && r->ri_stamp - r->guard.upper < 2 * early - width &&
        (r->ri_end & RI_BANK))
        return SMX_BAD_WINDOW;
    return 0;
}

static bool smx_visit(struct smx_row *r)
{
    for (unsigned i = 0; i < SMX_DATA_WORDS; ++i)
        smx_data[(int)i - 1] = smx_seed[i];
    dma_barrier();
    SMX_STATE.origin = SMX_PACKET.origin;
    SMX_STATE.phase = r->phase;
    SMX_STATE.groups = r->groups;
    SMX_STATE.timing.done = 0;
    const bool automatic = r->arm == SMX_EDGE;
    if (!refresh_pause_guard(&smx_armed, &r->guard, true, automatic)) {
        r->flags = SMX_BAD_WINDOW;
        return false;
    }
    r->ri_before = *ri;
    SMX_STATE.gate = r->guard.upper + SMX_GATE_AGE;
    const uint32_t expected_ri = SMX_PACKET.before.ri & ~(RI_BANK | (automatic ? 0 : RI_ENABLE));
    if (r->guard.upper - r->guard.lower > SMX_BRACKET_MAX || r->guard.written - r->guard.lower > 600 ||
        (r->ri_before & ~RI_BANK) != expected_ri || !(r->ri_before & RI_BANK) ||
        SMX_STATE.gate - TICKS_READ() > SMX_GATE_AGE) {
        smx_resume();
        r->flags = SMX_BAD_WINDOW;
        return false;
    }

    typedef void (*smx_worker)(struct smx_live *);
    ((smx_worker)(uintptr_t)SMX_RUNNER)(&SMX_STATE);
    r->ri_end = *ri;
    r->ri_stamp = TICKS_READ();
    r->resume_lo = TICKS_READ();
    smx_resume();
    r->resume_hi = TICKS_READ();
    if ((r->ri_end & ~RI_BANK) != expected_ri ||
        ((*ri ^ SMX_PACKET.before.ri) & ~RI_BANK) ||
        (!automatic && r->resume_hi - r->guard.opened > TICKS_FROM_MS(3)))
        r->flags |= SMX_BAD_WINDOW;

    r->timing = SMX_STATE.timing;
    r->flags |= smx_phase_grade(r);
    /* The original-console scout and the shared sampler's phase
       convention give 92 minus the residue clocks to the first IMEM
       Count read. Its single Count stamp retains the opening half.
       The longer nominal costs use SRI1's two LW and two SW excesses
       and SRM1's overlapped product. Keep that model diagnostic. */
    const unsigned residue = r->phase % 3;
    const unsigned entry = (92 - residue + (r->phase & 1)) / 2;
    if (r->timing.land - r->timing.stamp[2] != entry)
        r->flags |= BAD_TIMING;
    const unsigned extra = r->form == SMX_BASE ? 0 : 2 * 27 + 2 * 9;
    r->expected = 5 + 30 * (SMX_PREFIX / 4 + 12) + r->groups * (30 * (SMX_GROUP / 4) + extra) - residue;
    const bool product = r->form == SMX_PRODUCT;
    if (r->timing.trips != r->groups || r->timing.mismatch ||
        r->timing.lo != (product ? SMX_LO : 0) || r->timing.hi != (product ? SMX_HI : 0))
        r->flags |= BAD_RESULT;
    for (unsigned i = 0; i < SMX_DATA_WORDS; ++i) {
        r->data[i] = smx_data[(int)i - 1];
        uint32_t expected = smx_seed[i];
        if (r->form != SMX_BASE && i == 3)
            expected = SMX_LO;
        if (r->form != SMX_BASE && i == 4)
            expected = SMX_HI;
        if (r->data[i] != expected)
            r->flags |= BAD_DATA;
    }
    if (!automatic) {
        /* Give stock refresh a complete recovery interval between
           pauses, including the longer held-out bodies. */
        const uint32_t resumed = r->resume_hi;
        while (TICKS_READ() - resumed < TICKS_FROM_MS(45)) {}
    }
    return !(r->flags & SMX_BAD_WINDOW);
}

static unsigned smx_order(unsigned i, unsigned count, bool reverse)
{
    return reverse ? count - 1 - i : i;
}

static void smx_measure(bool reverse)
{
    uint32_t image[SMX_IMAGE_WORDS];
    for (unsigned c = 0; c < SMX_CASES; ++c) {
        const unsigned cell = smx_order(c, SMX_CASES, reverse);
        const unsigned design = cell / (SMX_FORMS * 2), form = cell / 2 % SMX_FORMS;
        const bool occupied = cell & 1;
        const unsigned groups = smx_designs[design].n;
        const bool linear = smx_designs[design].linear;
        smx_image(image, groups, linear, form, occupied);
        for (unsigned v = 0; v < PHASES * SMX_WINDOWS; ++v) {
            const unsigned arm = smx_order(v, PHASES * SMX_WINDOWS, reverse);
            struct smx_row *const r = &SMX_PACKET.rows[SMX_PACKET.count++];
            *r = (struct smx_row){.groups = groups, .linear = linear, .form = form,
                                  .occupied = occupied, .phase = arm / SMX_WINDOWS,
                                  .arm = arm % SMX_WINDOWS};
            const bool safe = smx_visit(r);
            SMX_PACKET.flags |= r->flags;
            if (!safe)
                return;
        }
        if (smx_code[-1] != GUARD || smx_code[SMX_IMAGE_WORDS] != GUARD)
            SMX_PACKET.flags |= BAD_DATA;
        for (unsigned i = 0; i < SMX_IMAGE_WORDS; ++i)
            if (smx_code[i] != image[i]) {
                SMX_PACKET.flags |= BAD_IMAGE;
                return;
            }
    }
}

static void smx_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (sys_reset_type() != RESET_COLD || !accu_scope_read_selection(&selection) ||
        selection.version != ACCU_SCOPE_CONFIG_VERSION || selection.id != ID ||
        selection.parameter != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    memset(&SMX_PACKET, 0, offsetof(struct smx_packet, rows));
    SMX_PACKET.magic = SMX_MAGIC;
    SMX_PACKET.version = 1;
    SMX_PACKET.profile = profile;
    SMX_PACKET.stride = sizeof(struct smx_row);
    SMX_PACKET.expected = SMX_ROWS;
    SMX_PACKET.elapsed = TICKS_READ();
    SMX_PACKET.runner = SMX_RUNNER;
    SMX_PACKET.launch = SMX_RUNNER + 4 * (smx_launch - smx_runner);
    SMX_PACKET.ret = SMX_RUNNER + 4 * (smx_return - smx_runner);
    SMX_PACKET.imem = SMX_TARGET;
    SMX_PACKET.data = SMX_DATA;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    smx_armed = 0;
    smx_saved = false;
    smx_previous = register_exception_handler(smx_fault);
    accu_on_cleanup(smx_restore);
    accu_after_cleanup(smx_capture);
    if (!accu_guard_rcp_origin(&SMX_PACKET.origin) || !accu_probe_quiet_ntsc_video()) {
        SMX_PACKET.flags |= BAD_DEVICE;
        return;
    }
    SMX_PACKET.before = snl_state();
    SMX_PACKET.h_sync = vi[7];
    SMX_PACKET.leap = vi[8];
    if (!quiet(SMX_PACKET.before) || SMX_PACKET.before.video ||
        SMX_PACKET.h_sync != REFRESH_NTSC_TOTAL || SMX_PACKET.leap != 0x0c150c15 ||
        vi[9] || vi[10] != 0x03ff0000) {
        SMX_PACKET.flags |= BAD_DEVICE;
        return;
    }
    for (unsigned i = 0; i < SMX_IMAGE_WORDS + 2; ++i)
        SMX_PACKET.original_image[i] = smx_code[(int)i - 1];
    for (unsigned i = 0; i < SMX_DATA_WORDS; ++i)
        SMX_PACKET.original_data[i] = smx_data[(int)i - 1];
    smx_saved = true;
    accu_install_code((void *)SMX_RUNNER, smx_runner, SCT_RUNNER_BYTES);
    if (!smx_pilot(0, SMX_BANK_EARLY) || !smx_pilot(1, SMX_BANK_LATE)) {
        SMX_PACKET.flags |= SMX_BAD_WINDOW;
        return;
    }

    smx_measure(profile == SMX_REVERSE);
    SMX_PACKET.after = snl_state();
    if (!quiet(SMX_PACKET.after) || SMX_PACKET.before.status != SMX_PACKET.after.status ||
        SMX_PACKET.before.pc != SMX_PACKET.after.pc ||
        ((SMX_PACKET.before.ri ^ SMX_PACKET.after.ri) & ~RI_BANK) ||
        vi[7] != SMX_PACKET.h_sync || vi[8] != SMX_PACKET.leap)
        SMX_PACKET.flags |= BAD_DEVICE;
}
