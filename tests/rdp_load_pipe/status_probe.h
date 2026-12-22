#include "../../src/rdp/rdp_load_pipe_status_layout.h"
#include "../../src/scratch_code.h"

#include <stddef.h>

enum {
    ACCU_load_status_code_OFFSET = LOAD_STATUS_ADDRESS - ACCU_SCRATCH_BASE,
    ACCU_load_status_code_BYTES = LOAD_STATUS_CODE_BYTES,
    ACCU_load_status_live_OFFSET = LOAD_STATUS_LIVE_OFFSET,
    ACCU_load_status_live_BYTES = LOAD_STATUS_BYTES,
};

struct status_launch {
    uint32_t epoch;
    struct bracket offer[OFFERS];
    struct probe cut;
};

ACCU_SCRATCH_CHECK(load_status_code, LOAD_STATUS_CODE_BYTES, 32);
ACCU_SCRATCH_CHECK(load_status_live, LOAD_STATUS_BYTES, 16);
ACCU_SCRATCH_BEFORE(load_status_code, load_status_live);
ACCU_SCRATCH_BEFORE(load_status_live, probe_packet);
_Static_assert(SOURCE + sizeof source_page <= (LOAD_STATUS_ADDRESS & 0x1fffffff) &&
               OFFERS == 3 && HEAD * 8 == 32 && GROUP_QWORDS * 8 == 256 &&
               FIRST == LOAD_STATUS_PREFIX_AGE && FIRST + STEP == LOAD_STATUS_FIRST_AGE &&
               offsetof(struct status_launch, epoch) == LOAD_STATUS_EPOCH &&
               offsetof(struct status_launch, offer) == LOAD_STATUS_OFFERS &&
               offsetof(struct status_launch, cut) == LOAD_STATUS_PROBE &&
               sizeof(struct status_launch) == LOAD_STATUS_BYTES, "Load status scratch and launch layout");

extern const uint32_t accu_load_status_launch[LOAD_STATUS_CODE_BYTES / 4];
typedef void (*status_launch_fn)(uint32_t, uint32_t, uint32_t, struct status_launch *);

static bool paced(struct trial *r)
{
    const uint32_t final_target = FIRST + STEP + second_gap[r->profile];
    const uint32_t sync_target = final_target + HOLD;
    const unsigned measured_offer = report.plan & AFTER_SECOND ? 2 : 1;
    const unsigned offset = report.plan & 0xffff;
    const unsigned mode = report.plan >> 24;

    struct status_launch *const live = (void *)ACCU_SCRATCH(load_status_live);
    r->start_tmem = dp[TMEM];
    ((status_launch_fn)ACCU_SCRATCH(load_status_code))(report.base, final_target, report.plan, live);
    const uint32_t epoch = live->epoch;
    r->cut = live->cut;
    for (unsigned i = 0; i < OFFERS; ++i) {
        struct offer *const o = &r->offers[i];
        const uint32_t target = i == 2 ? final_target : FIRST + i * STEP;
        o->end = report.base + 8 * (HEAD + i * GROUP_QWORDS);
        o->write = live->offer[i];
        if (o->write.lo < target || o->write.hi > target + POLL)
            r->failed |= BAD_PACE;
    }
    const uint32_t cut_target = (measured_offer == 1 ? FIRST + STEP : final_target) + offset;
    if (r->cut.tick.lo < cut_target || r->cut.tick.lo > cut_target + POLL ||
        r->cut.tick.lo < r->offers[measured_offer].write.hi ||
        (measured_offer == 1 && r->cut.tick.hi > r->offers[2].write.lo))
        r->failed |= BAD_PACE;
    if ((r->cut.status & 2) || ((mode == STATUS_FIRST || mode == CURRENT_FIRST) &&
        (r->cut.end != r->offers[measured_offer].end || r->cut.current < report.base ||
         r->cut.current > r->cut.end || (r->cut.current & 7) || (r->cut.mi & MI_DP))))
        r->failed |= BAD_DP;

    wait_until(epoch, sync_target - LEAD);
    r->before_sync = observe(epoch);
    if (r->before_sync.current != report.data_end || r->before_sync.end != report.data_end ||
        (r->before_sync.mi & MI_DP))
        return false;

    wait_until(epoch, sync_target);
    r->sync_offer = extend(epoch, report.sync_end);
    if (r->sync_offer.hi > sync_target + POLL)
        r->failed |= BAD_PACE;
    r->sync_current.lo = r->raw_dp.lo = r->sync_offer.lo;
    for (uint32_t target = sync_target + POLL; target < LIMIT; target += POLL) {
        wait_until(epoch, target);
        const struct sample s = observe(epoch);
        record_edge(&r->sync_current, s.current == report.sync_end, s.tick);
        record_edge(&r->raw_dp, s.mi & MI_DP, s.tick);
        if (r->sync_current.hi && r->raw_dp.hi) {
            r->terminal = s;
            r->ack = ack_dp();
            return s.end == report.sync_end && !(s.status & DPC_UNSETTLED) &&
                   (s.mi & MI_DP) && !(r->ack & MI_DP);
        }
    }
    return false;
}
