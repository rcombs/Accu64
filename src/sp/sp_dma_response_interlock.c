#include "sp_dma_response_address.h"
#include "sp_status_interlock.h"

enum {
    ISR_MAGIC = 0x49535231, /* ISR1 */
    ISR_FIRST = 13, ISR_LAST = 23, ISR_SLOTS = ISR_LAST - ISR_FIRST + 4,
    ISR_SETTLED = 192,
    ISR_LOCAL_ROWS = ISR_SLOTS * RETIRE_WORD_KINDS, ISR_MARKER_ROWS = 2 * IL_ORDERS,
    ISR_CELLS = IL_ADMISSIONS * 2 * (ISR_LOCAL_ROWS + ISR_MARKER_ROWS),
    ISR_ROWS = VISITS * ISR_CELLS,
};
struct isr_clock {
    struct stamp release;
    struct retire_span negative;
};
extern void accu_sp_interlock_warm_release(void);
extern void accu_sp_interlock_release(uint32_t deadline, struct isr_clock *, bool cause_observer);

#define isr (*(struct il_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct isr_clock, negative) == RESPONSE_STAMP_BYTES, "SP terminal clock layout");
_Static_assert(sizeof isr + ISR_ROWS * sizeof(struct il_row) <= ACCU_probe_packet_BYTES,
               "Short DMA interlock packet fits the scope mailbox");

static IL_CODE unsigned isr_visit(struct il_row *row, unsigned *prior_slot, unsigned stop_slot)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    sp[4] = SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3;
    const struct il_arm *const arm = &row->key;
    struct retire_row *const r = &row->raw;
    const unsigned offer = isr.offer_pc / 4;
    const unsigned slot = isr.sample_pc / 4 + arm->slot;
    const bool marker = arm->kind == IL_MARKER;
    const bool pair = retire_reads_busy(arm->observer);
    if (*prior_slot)
        for (int i = -3; i <= 4; ++i)
            imem[*prior_slot + i] = 0;
    il_stage_offer(imem + offer, arm->admission, *sp_response_address_early, 0x408c2000u);
    retire_stage_taps(imem + slot, arm->observer, RESPONSE_DESTINATION, 15);
    imem[slot - 3] = arm->before_status ? 0x40922000u : 0;
    imem[slot + 4] = marker ? 0x40962000u : 0x40952000u; /* SET_SIG2 with optional SET_INTR. */
    imem[stop_slot] = RETIRE_SW | (pair ? 13 << 16 : 0) | 12;
    imem[stop_slot + 1] = RETIRE_SW | (pair ? 14 << 16 : 0) | 16;
    *prior_slot = slot;
    sync_bus();

    struct address_arm anchor = {0};
    struct isr_clock clock = {0};
    accu_sp_interlock_warm_release();
    if (!address_anchor(&anchor, false))
        return BAD_VIDEO;
    accu_sp_interlock_release(anchor.anchor_hi + RESPONSE_RELEASE_AGE, &clock, marker);
    const unsigned terminal = finish_address_arm(&anchor.transfer, 4 * (stop_slot + 3));
    r->epoch = anchor.anchor_hi;
    r->beam_line = anchor.beam;
    r->beam = (struct retire_span){anchor.anchor_lo, anchor.anchor_hi};
    r->release = (struct retire_span){clock.release.issue_lo, clock.release.issue_hi};
    r->cpu_tap = (struct retire_span){clock.release.read_lo, clock.release.read_hi};
    r->cpu_value = clock.release.value;
    row->marker_last_negative = clock.negative;
    r->sample = (struct retire_sample){dmem[3], dmem[RESULT_WORD], dmem[4]};
    r->sp_status = anchor.transfer.status;
    r->terminal_addr = anchor.transfer.dram;
    r->terminal_len = anchor.transfer.rd_len;
    r->tag_hi = anchor.transfer.payload[0];
    r->tag_lo = anchor.transfer.payload[1];
    r->dp_status = *dpc;
    r->mi = anchor.transfer.raw_sp;
    r->ack = anchor.transfer.raw_acked;

    unsigned failure = terminal;
    const unsigned age = r->release.lo - r->epoch, width = r->release.hi - r->release.lo;
    if (age < RESPONSE_RELEASE_AGE || age >= RESPONSE_RELEASE_AGE + 16 || !width || width >= 512)
        failure |= BAD_STAMP;
    if (marker && (!(r->cpu_value & 0x400) || !clock.negative.hi ||
                   (uint32_t)(r->cpu_tap.hi - r->release.hi) >= RESPONSE_FINISH_WAIT))
        failure |= BAD_IRQ;
    const uint32_t signals = SP_STATUS_SIG2 | (arm->before_status ? SP_STATUS_SIG3 : 0) |
                             (arm->admission == IL_SPACED_SIG0 ? SP_STATUS_SIG0 : 0);
    if ((r->sp_status & (SP_STATUS_SIG0 | SP_STATUS_SIG2 | SP_STATUS_SIG3)) != signals)
        failure |= BAD_STOP;
    const bool settled = arm->slot == ISR_SETTLED;
    if (retire_reads_busy(arm->observer) && !retire_busy_ok(r, settled))
        failure |= BAD_BUSY;
    if (arm->observer == RETIRE_DRAM) {
        if ((r->sample.word != SOURCE && r->sample.word != SOURCE + 8 && r->sample.word != PRIME_SOURCE + 8) ||
            (settled && r->sample.word != SOURCE + 8))
            failure |= BAD_SAMPLE_CURSOR;
    } else if (!retire_data_ok(r, GUARD, settled)) {
        failure |= BAD_SAMPLE_DATA;
    }
    return failure;
}

IL_CODE void accu_sp_dma_response_interlock(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    volatile uint32_t *const mask = (void *)0xa430000cu;
    const uint32_t saved_mask = *mask;
    *mask = 0x556; /* Enable SP, mask all other MI sources. */
    sync_bus();

    const size_t bytes = sizeof isr + ISR_ROWS * sizeof(struct il_row);
    memset(&isr, 0, bytes);
    isr.magic = ISR_MAGIC;
    isr.version = 1;
    isr.count = ISR_ROWS;
    isr.stride = sizeof(struct il_row);
    isr.offer_pc = 4 * (sp_response_address_offer - sp_response_address);
    isr.sample_pc = 4 * (sp_response_address_slots - sp_response_address);
    isr.destination = RESPONSE_DESTINATION;
    isr.line = ADDRESS_LINE;
    isr.cpu_pc = (uintptr_t)accu_sp_interlock_release;
    prepare_source();
    for (unsigned i = 0; i < sp_response_address_end - sp_response_address; ++i)
        imem[i] = sp_response_address[i];
    imem[sp_response_address_early - sp_response_address] = 0;
    /* Seed all commands outside the two address slots in every arm. */
    const unsigned offer = isr.offer_pc / 4;
    imem[offer - 6] = 0x340c0400u; /* ori r12,zero,SET_SIG0. */
    imem[offer - 5] = 0x34154000u; /* ori r21,zero,SET_SIG2. */
    imem[offer - 4] = 0x34164010u; /* ori r22,zero,SET_SIG2|SET_INTR. */
    imem[offer - 3] = 0x3c120001u; /* lui r18,1 (SET_SIG3). */
    const unsigned stop_slot = isr.sample_pc / 4 + ISR_SETTLED + 12;
    for (unsigned i = sp_response_address_end - sp_response_address - 3; i < stop_slot - 1; ++i)
        imem[i] = 0;
    imem[stop_slot - 1] = RETIRE_SW | (15 << 16) | 8;
    imem[stop_slot + 2] = 0xdu;
    imem[stop_slot + 3] = 0;

    unsigned prior_slot = 0;
    if (!address_video(false) || !address_video_guard(device_state(), false) || *mask != 1) {
        isr.flags = BAD_VIDEO;
        goto finish;
    }
    const unsigned cells = ISR_LOCAL_ROWS + ISR_MARKER_ROWS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < ISR_CELLS; ++i) {
            unsigned cell = visit ? ISR_CELLS - 1 - i : i;
            const unsigned variant = cell / cells;
            cell %= cells;
            struct il_row *const row = &isr.rows[isr.complete++];
            struct il_arm *const arm = &row->key;
            arm->admission = variant / 2;
            arm->before_status = variant % 2;
            if (cell < ISR_LOCAL_ROWS) {
                const unsigned index = cell / RETIRE_WORD_KINDS;
                arm->observer = cell % RETIRE_WORD_KINDS;
                arm->slot = index == ISR_SLOTS - 2 ? RETIRE_SETTLED :
                    il_slot(index, ISR_FIRST, ISR_LAST, ISR_SETTLED);
            } else {
                cell -= ISR_LOCAL_ROWS;
                arm->kind = IL_MARKER;
                arm->observer = cell % IL_ORDERS;
                arm->slot = cell < IL_ORDERS ? 16 : 19;
            }
            row->raw.sequence = isr.complete;
            row->raw.visit = visit;
            row->raw.observer = arm->observer;
            row->raw.slot = arm->slot;
            row->raw.source = SOURCE;
            row->raw.expected = tag(0);
            row->raw.flags = isr_visit(row, &prior_slot, stop_slot);
            isr.flags |= row->raw.flags;
            if (row->raw.flags & (BAD_SETUP | BAD_STOP | BAD_VIDEO))
                goto finish;
        }
    if (!address_video_guard(device_state(), false))
        isr.flags |= BAD_VIDEO;
finish:
    *mask = 0x555;
    for (unsigned i = 0; i < 6; ++i)
        if (saved_mask & (1u << i))
            *mask = 2u << (2 * i);
    sync_bus();
    if (isr.complete != isr.count)
        isr.flags |= BAD_SETUP;
    data_cache_hit_writeback(&isr, bytes);
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, &isr, bytes);
    accu_exact(result, isr.flags, 0);
}
