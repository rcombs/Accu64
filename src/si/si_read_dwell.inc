#include "si_read_dwell_layout.h"

#define DWELL_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.si_read_stream_dwell")))

enum {
    DWELL_MAGIC = 0x53535432, /* SST2 */
    DWELL_MARKS = 4, DWELL_PROFILES = 6, DWELL_TAPS = 3,
    DWELL_ARMS = 2 * DWELL_PROFILES * DWELL_MARKS * DWELL_TAPS, DWELL_TRIALS = 2 * DWELL_ARMS,
    DWELL_BAD_AGE = 128, DWELL_BAD_COPY = 256,
};

struct dwell_loop {
    struct stream_loop base;
    uint32_t request, copy, tap;
    uint32_t previous_idle;
    struct stream_count work;
    uint32_t copy_sum, mi_before_ack;
    uint32_t tap_negative;
    struct stream_count edge;
    uint32_t edge_upper, edge_lower;
};

struct dwell_trial {
    uint32_t visit, mask, ordinal, profile, flags, upload_done;
    struct si_bus_sample before, after;
    struct dwell_loop loop;
    uint32_t reply[WORDS];
};

struct dwell_report {
    uint32_t magic, stride, trials, completed, failed, connected, unsupported;
    uint32_t address, final_address, code, issue_pc, poll_pc, consume_pc, bytes;
    uint32_t masked_status, mi_mask, vi_control, ai_len;
    uint32_t uploads[2][WORDS];
    struct dwell_trial runs[DWELL_TRIALS];
};

#define dwell_packet (*(struct dwell_report *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct dwell_loop, request) == SI_DWELL_REQUEST &&
               offsetof(struct dwell_loop, copy) == SI_DWELL_COPY &&
               offsetof(struct dwell_loop, tap) == SI_DWELL_TAP &&
               offsetof(struct dwell_loop, previous_idle) == SI_DWELL_PREVIOUS_IDLE &&
               offsetof(struct dwell_loop, work) == SI_DWELL_WORK_LO &&
               offsetof(struct dwell_loop, work.hi) == SI_DWELL_WORK_HI &&
               offsetof(struct dwell_loop, copy_sum) == SI_DWELL_COPY_SUM &&
               offsetof(struct dwell_loop, mi_before_ack) == SI_DWELL_MI_BEFORE_ACK &&
               offsetof(struct dwell_loop, tap_negative) == SI_DWELL_TAP_NEGATIVE &&
               offsetof(struct dwell_loop, edge) == SI_DWELL_TAP_LO &&
               offsetof(struct dwell_loop, edge.hi) == SI_DWELL_TAP_HI &&
               offsetof(struct dwell_loop, edge_upper) == SI_DWELL_TAP_UPPER &&
               offsetof(struct dwell_loop, edge_lower) == SI_DWELL_TAP_LOWER &&
               offsetof(struct dwell_report, runs) == 200 && sizeof(struct dwell_trial) == 244 &&
               sizeof dwell_packet <= ACCU_probe_packet_BYTES &&
               offsetof(struct si_scratch, right) == SI_DWELL_DEST_DELTA, "SST2 packet and scratch layout");

extern const uint32_t accu_si_dwell_end[], accu_si_dwell_patches[];

DWELL_CODE static bool install_dwell(void)
{
    uint8_t *const code = ACCU_SCRATCH(si_stream_code);
    const size_t bytes = (accu_si_dwell_end - accu_si_stream) * sizeof(uint32_t);
    if (bytes > ACCU_si_stream_code_BYTES)
        return false;
    accu_install_code(code, accu_si_stream, bytes);
    for (unsigned i = 0; i < 6; i += 2)
        accu_install_code(code + accu_si_dwell_patches[i], accu_si_dwell_patches + i + 1, sizeof(uint32_t));
    return true;
}

DWELL_CODE static uint32_t dwell_trial(struct dwell_trial *r, uint32_t *upload)
{
    volatile struct si_scratch *const work = uncached_scratch();
    struct dwell_loop *const sample = &r->loop;
    for (unsigned i = 0; i < ZONE_WORDS; ++i)
        work->right[i] = guard_word(0, i);
    fence();
    if (!stage_controller_read(r->mask, JOYBUS_READ))
        return STREAM_SETUP;
    r->upload_done = count_now();
    r->before = sample_si_bus(0);

    /* Begin at RD64B ordinal one. Earlier ordinals always target left.
       The measured read uses the guarded right buffer in all three taps. */
    volatile const uint32_t *const start = r->ordinal == 1 ? work->right : work->left;
    ((stream_runner)ACCU_SCRATCH(si_stream_code))(start, &sample->base, r->ordinal,
                                                r->mask ? 0 : UINT32_MAX);
    if (sample->base.iterations != r->ordinal || !wait_idle())
        return STREAM_TIMEOUT;
    r->after = sample_si_bus(0);
    uint32_t failed = 0;
    if (r->before.status & (SI_BUSY | SI_INTERRUPT) || r->before.mi & MI_SI ||
        !(sample->base.early_status & SI_BUSY) || sample->base.idle_status & SI_BUSY ||
        !(sample->base.idle_status & SI_INTERRUPT) || !(sample->mi_before_ack & MI_SI) ||
        r->after.status & (SI_BUSY | SI_INTERRUPT) || r->after.mi & MI_SI ||
        (r->before.status ^ r->after.status) & SI_ERROR)
        failed |= STREAM_IRQ;
    if (r->after.cursor != physical(work->right) + 56)
        failed |= STREAM_CURSOR;

    uint32_t sum = 0;
    for (unsigned i = 0; i < WORDS; ++i) {
        r->reply[i] = work->right[i];
        sum += work->left[i];
        if (upload[i] != work->packet[i])
            failed |= STREAM_SETUP;
    }
    if (sample->base.mismatch || check_buttons(work->right, r->mask, ALL_PORTS, true) ||
        (r->ordinal > 1 && check_buttons(work->left, r->mask, ALL_PORTS, true)))
        failed |= STREAM_REPLY;
    if (r->ordinal > 1 && sample->base.last.lo - sample->previous_idle < sample->request)
        failed |= DWELL_BAD_AGE;
    if (r->ordinal > 1 && sample->copy_sum != (sample->copy ? sum : 0))
        failed |= DWELL_BAD_COPY;
    if (sample->tap && (!sample->edge.hi || sample->edge.hi - sample->base.last.lo >= WINDOW_COUNT ||
        (sample->tap == SI_DWELL_TAP_IRQ && !(sample->edge_lower & MI_SI)) ||
        (sample->tap == SI_DWELL_TAP_BEAT && (sample->edge_upper || sample->edge_lower))))
        failed |= STREAM_PUBLICATION;
    return failed;
}

DWELL_CODE static void si_read_dwell(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!claim_si(result))
        return;
    accu_probe_save_video();
    accu_on_cleanup(release_si_and_restore_video);

    struct dwell_report *const report = &dwell_packet;
    memset(report, 0, sizeof *report);
    report->magic = DWELL_MAGIC;
    report->stride = sizeof(struct dwell_trial);
    report->trials = DWELL_TRIALS;
    report->address = physical(uncached_scratch()->left);
    report->final_address = physical(uncached_scratch()->right);
    report->code = (uintptr_t)ACCU_SCRATCH(si_stream_code);
    report->issue_pc = report->code + sizeof(uint32_t) * (accu_si_stream_issue - accu_si_stream);
    report->poll_pc = report->code + sizeof(uint32_t) * (accu_si_stream_poll - accu_si_stream);
    report->consume_pc = report->code + sizeof(uint32_t) * (accu_si_stream_consume - accu_si_stream);
    report->bytes = (accu_si_dwell_end - accu_si_stream) * sizeof(uint32_t);

    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr & ~1u) : "memory");
    __asm__ volatile("mfc0 %0,$12" : "=r"(report->masked_status));
    report->mi_mask = *mi_mask;
    struct joybus_info info;
    struct accu_si_poll_window count;
    if (!accu_probe_quiet_ntsc_video() || detect_controllers(ALL_PORTS, &info, &count) || !install_dwell()) {
        report->failed = STREAM_SETUP;
        goto done;
    }
    report->vi_control = *(volatile const uint32_t *)0xa4400000u;
    report->ai_len = *(volatile const uint32_t *)0xa4500004u;
    report->connected = info.connected;
    report->unsupported = info.unsupported;
    if (info.connected != ALL_PORTS || info.unsupported) {
        __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
        accu_skip(result, ACCU_SKIP_CONTROLLER_FIXTURE | (ALL_PORTS & ~info.connected));
        return;
    }

    const uint32_t requests[DWELL_PROFILES] = {0, 512, 1024, 2048, 781250, 1024};
    const unsigned ordinals[DWELL_MARKS] = {1, 2, 3, 16};
    for (unsigned mask = 0; mask < 2; ++mask) {
        uint8_t *const bytes = (void *)report->uploads[mask];
        for (unsigned i = 0; i < PACKET_BYTES; ++i)
            bytes[i] = controller_packet_byte(i, mask ? ALL_PORTS : 0, JOYBUS_READ);
    }
    for (unsigned i = 0; i < DWELL_TRIALS; ++i) {
        struct dwell_trial *const r = &report->runs[i];
        r->visit = i / DWELL_ARMS;
        unsigned arm = r->visit ? DWELL_TRIALS - i - 1 : i;
        r->loop.tap = arm % DWELL_TAPS;
        arm /= DWELL_TAPS;
        r->ordinal = ordinals[arm % DWELL_MARKS];
        arm /= DWELL_MARKS;
        r->profile = arm % DWELL_PROFILES;
        r->loop.request = requests[r->profile];
        r->loop.copy = r->profile == DWELL_PROFILES - 1;
        const unsigned mask = arm / DWELL_PROFILES;
        r->mask = mask ? ALL_PORTS : 0;
        r->flags = dwell_trial(r, report->uploads[mask]);
        ++report->completed;
        report->failed |= r->flags;
        if (r->flags & (STREAM_SETUP | STREAM_TIMEOUT))
            break;
    }
done:
    __asm__ volatile("mtc0 %0,$12; nop; nop; nop" :: "r"(sr) : "memory");
    data_cache_hit_writeback(report, sizeof *report);
    accu_probe_capture(SI_RAPID_BATCH, report, sizeof *report);
    accu_exact(result, report->failed, 0);
}
