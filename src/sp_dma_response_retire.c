#include "sp_dma_response_address.h"
#include "sp_retire_observer.h"

enum {
    RESPONSE_RETIRE_MAGIC = 0x53425231, /* SBR1 */
    RESPONSE_RETIRE_SETTLED = 192, RESPONSE_RETIRE_SLOTS = RETIRE_SLOTS + 1,
    RESPONSE_RETIRE_ROWS = VISITS * VIDEO_MODES * RETIRE_WORD_KINDS * RESPONSE_RETIRE_SLOTS,
};
#define response_retire (*(struct retire_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof response_retire + RESPONSE_RETIRE_ROWS * sizeof(struct retire_row) <= ACCU_probe_packet_BYTES,
               "Short DMA retirement packet fits the scope mailbox");

static RETIRE_CODE unsigned response_retire_visit(struct retire_row *r, unsigned *prior_slot,
                                                  unsigned stop_slot, bool blank)
{
    if (!prepare(ADDRESS_LENGTH))
        return BAD_SETUP;
    if (*prior_slot)
        for (int i = -2; i <= 3; ++i)
            imem[*prior_slot + i] = 0;
    const unsigned slot = response_retire.sample_pc / 4 + r->slot;
    retire_stage_taps(imem + slot, r->observer, RESPONSE_DESTINATION, 15);
    *prior_slot = slot;

    /* Keep all three values in RSP registers until the common quiet epilogue. */
    const bool pair = retire_reads_busy(r->observer);
    imem[stop_slot] = RETIRE_SW | (pair ? 13 << 16 : 0) | 12;
    imem[stop_slot + 1] = RETIRE_SW | (pair ? 14 << 16 : 0) | 16;
    imem[stop_slot + 2] = 0xdu;
    imem[stop_slot + 3] = 0;
    sync_bus();

    struct address_arm capture = {0};
    accu_sp_response_warm_release();
    if (!address_anchor(&capture, blank))
        return BAD_VIDEO;
    accu_sp_response_release(capture.anchor_hi + RESPONSE_RELEASE_AGE, &capture.transfer.stamp);
    const unsigned terminal = finish_address_arm(&capture.transfer, 4 * (stop_slot + 3));
    r->epoch = capture.anchor_hi;
    r->beam_line = capture.beam;
    r->beam = (struct retire_span){capture.anchor_lo, capture.anchor_hi};
    r->release = (struct retire_span){capture.transfer.stamp.issue_lo, capture.transfer.stamp.issue_hi};
    r->sample = (struct retire_sample){dmem[3], dmem[RESULT_WORD], dmem[4]};
    r->sp_status = capture.transfer.status;
    r->terminal_addr = capture.transfer.dram;
    r->terminal_len = capture.transfer.rd_len;
    r->tag_hi = capture.transfer.payload[0];
    r->tag_lo = capture.transfer.payload[1];
    r->mi = capture.transfer.raw_sp;
    r->ack = capture.transfer.raw_acked;
    r->dp_status = *dpc;

    unsigned failure = terminal;
    const unsigned age = r->release.lo - r->epoch, width = r->release.hi - r->release.lo;
    const unsigned aperture = r->beam.hi - r->beam.lo;
    const bool anchored = blank ? aperture && aperture < RESPONSE_RELEASE_AGE : aperture == 0;
    if (!anchored || age < RESPONSE_RELEASE_AGE || age >= RESPONSE_RELEASE_AGE + 16 || !width || width >= 512)
        failure |= BAD_STAMP;
    const bool settled = r->slot == RESPONSE_RETIRE_SETTLED;
    if (retire_reads_busy(r->observer) && !retire_busy_ok(r, settled))
        failure |= BAD_BUSY;
    if (r->observer == RETIRE_DRAM) {
        if ((r->sample.word != SOURCE && r->sample.word != SOURCE + 8 && r->sample.word != PRIME_SOURCE + 8) ||
            (settled && r->sample.word != SOURCE + 8))
            failure |= BAD_SAMPLE_CURSOR;
    } else if (!retire_data_ok(r, GUARD, settled)) {
        failure |= BAD_SAMPLE_DATA;
    }
    return failure;
}

RETIRE_CODE void accu_sp_dma_response_retirement(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const size_t bytes = sizeof response_retire + RESPONSE_RETIRE_ROWS * sizeof(struct retire_row);
    struct retire_packet *const p = &response_retire;
    memset(p, 0, bytes);
    p->magic = RESPONSE_RETIRE_MAGIC;
    p->version = 2;
    p->count = RESPONSE_RETIRE_ROWS;
    p->stride = sizeof(struct retire_row);
    p->offer_pc = 4 * (sp_response_address_offer - sp_response_address);
    p->sample_pc = 4 * (sp_response_address_slots - sp_response_address);
    p->destination = RESPONSE_DESTINATION;
    p->line = ADDRESS_LINE;
    prepare_source();
    for (unsigned i = 0; i < sp_response_address_end - sp_response_address; ++i)
        imem[i] = sp_response_address[i];
    const unsigned early = sp_response_address_early - sp_response_address;
    imem[early] = 0;
    imem[p->offer_pc / 4 - 1] = *sp_response_address_early;
    /* Disabled VI can retain BUSY through gap 60. Keep that cut as a
       measurement and put the epilogue beyond the later settled control. */
    const unsigned stop_slot = p->sample_pc / 4 + RESPONSE_RETIRE_SETTLED + 12;
    _Static_assert(0x450 + 4 * (RESPONSE_RETIRE_SETTLED + 15) < 4096,
                   "Extended retirement runway fits in IMEM");
    for (unsigned i = sp_response_address_end - sp_response_address - 3; i < stop_slot - 1; ++i)
        imem[i] = 0;
    imem[stop_slot - 1] = RETIRE_SW | (15 << 16) | 8;
    unsigned prior_slot = 0;
    const unsigned cells = RETIRE_WORD_KINDS * RESPONSE_RETIRE_SLOTS;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned v = 0; v < VIDEO_MODES; ++v) {
            const bool blank = visit ? VIDEO_MODES - 1 - v : v;
            if (!address_video(blank) || !address_video_guard(device_state(), blank)) {
                p->flags |= BAD_VIDEO;
                goto finish;
            }
            for (unsigned i = 0; i < cells; ++i) {
                const unsigned cell = visit ? cells - 1 - i : i;
                struct retire_row *const r = &p->rows[p->complete++];
                r->sequence = p->complete;
                r->visit = visit;
                r->placement = blank;
                r->observer = cell / RESPONSE_RETIRE_SLOTS;
                const unsigned index = cell % RESPONSE_RETIRE_SLOTS;
                r->slot = index == RETIRE_SLOTS ? RESPONSE_RETIRE_SETTLED : retire_slot(index);
                r->source = SOURCE;
                r->expected = tag(0);
                r->flags = response_retire_visit(r, &prior_slot, stop_slot, blank);
                p->flags |= r->flags;
                if (r->flags & (BAD_SETUP | BAD_STOP | BAD_VIDEO))
                    goto finish;
            }
            if (!address_video_guard(device_state(), blank)) {
                p->flags |= BAD_VIDEO;
                goto finish;
            }
        }
finish:
    data_cache_hit_writeback(p, bytes);
    accu_probe_capture(ACCU_SP_DMA_RESPONSE, p, bytes);
    accu_exact(result, p->flags, 0);
}
