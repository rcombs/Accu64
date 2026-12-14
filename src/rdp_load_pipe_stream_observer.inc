#include "rdp_load_pipe_stream_program.h"
#include "scratch_code.h"

enum {
    ACCU_load_pipe_stream_code_OFFSET = 0x4000,
    ACCU_load_pipe_stream_code_BYTES = LOAD_PIPE_STREAM_CODE_BYTES,
    ACCU_load_pipe_stream_work_OFFSET = 0x4800,
    ACCU_load_pipe_stream_work_BYTES = (LOAD_PIPE_STREAM_WORK_BYTES + 15) & ~15,
};
ACCU_SCRATCH_CHECK(load_pipe_stream_code, LOAD_PIPE_STREAM_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(load_pipe_stream_work, (sizeof(struct trial) + 15) & ~15, 32);
ACCU_SCRATCH_BEFORE(load_pipe_stream_code, load_pipe_stream_work);
_Static_assert(ACCU_load_pipe_stream_work_OFFSET + ACCU_load_pipe_stream_work_BYTES
               <= AUXILIARY - (ACCU_SCRATCH_BASE & 0x1fffffffu),
               "Stream observer overlaps the display-list buffers");
_Static_assert(sizeof(struct trial) == LOAD_PIPE_STREAM_WORK_BYTES &&
               offsetof(struct trial, data_current) == LOAD_PIPE_STREAM_DATA_CURRENT &&
               offsetof(struct trial, sync_offer) == LOAD_PIPE_STREAM_SYNC_OFFER &&
               offsetof(struct trial, sync_current) == LOAD_PIPE_STREAM_SYNC_CURRENT &&
               offsetof(struct trial, raw_dp) == LOAD_PIPE_STREAM_RAW_DP &&
               offsetof(struct trial, cuts) == LOAD_PIPE_STREAM_CUTS &&
               offsetof(struct trial, before_sync) == LOAD_PIPE_STREAM_BEFORE_SYNC &&
               offsetof(struct trial, terminal) == LOAD_PIPE_STREAM_TERMINAL &&
               offsetof(struct trial, offers) == LOAD_PIPE_STREAM_OFFERS &&
               offsetof(struct trial, start_tmem) == LOAD_PIPE_STREAM_START_TMEM &&
               offsetof(struct trial, ack) == LOAD_PIPE_STREAM_ACK &&
               sizeof(struct offer) == LOAD_PIPE_STREAM_OFFER_BYTES &&
               sizeof(struct sample) == 28,
               "Stream observer layout");
_Static_assert(FIRST == LOAD_PIPE_STREAM_STEP && STEP == LOAD_PIPE_STREAM_STEP &&
               LEAD == LOAD_PIPE_STREAM_LEAD && POLL == LOAD_PIPE_STREAM_POLL &&
               END_TARGET == LOAD_PIPE_STREAM_FINAL && SYNC_TARGET == LOAD_PIPE_STREAM_SYNC &&
               LIMIT == LOAD_PIPE_STREAM_LIMIT &&
               HEAD == 4 && GROUP_QWORDS == 32,
               "Stream observer schedule");

extern const uint32_t accu_rdp_load_pipe_stream_program[LOAD_PIPE_STREAM_CODE_BYTES / sizeof(uint32_t)];
typedef bool stream_program_fn(struct trial *work, uint32_t start, uint32_t fine_begin);

static bool paced(struct trial *r)
{
    struct trial *const work = (void *)ACCU_SCRATCH(load_pipe_stream_work);
    stream_program_fn *const run = (void *)ACCU_SCRATCH(load_pipe_stream_code);
    const unsigned fine_begin = r->arm & REPEATED ? (r->profile ? 9216 : 4096) : 384;
    memset(work, 0, sizeof *work);
    const bool complete = run(work, report.base, fine_begin);

    r->start_tmem = work->start_tmem;
    r->data_current = work->data_current;
    r->sync_offer = work->sync_offer;
    r->sync_current = work->sync_current;
    r->raw_dp = work->raw_dp;
    r->before_sync = work->before_sync;
    r->terminal = work->terminal;
    r->ack = work->ack;
    memcpy(r->offers, work->offers, sizeof r->offers);
    memcpy(r->cuts, work->cuts, sizeof r->cuts);
    for (unsigned i = 0; i < OFFERS; ++i) {
        if (r->offers[i].write.hi > FIRST + i * STEP + POLL)
            r->failed |= BAD_PACE;
        if (r->offers[i].before.mi & MI_DP)
            r->failed |= BAD_DP;
    }
    for (unsigned i = 0; i < CUTS; ++i) {
        if (r->cuts[i].tick.hi > END_TARGET + cut_offsets[i] + POLL)
            r->failed |= BAD_PACE;
        if (r->cuts[i].mi & MI_DP)
            r->failed |= BAD_DP;
    }
    if (r->sync_offer.hi > SYNC_TARGET + POLL)
        r->failed |= BAD_PACE;
    return complete;
}
