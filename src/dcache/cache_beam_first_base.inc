enum { SOURCE_STATES = 2 };
enum {
    BEAM_FIRST_VERSION = 11,
    FIRST_BASE = 102, FIRST_LINE = 104,
    FIRST_CAL_BEFORE = 98, FIRST_CAL_AFTER = 114,
    FIRST_CAL_LINES = (FIRST_CAL_AFTER - FIRST_CAL_BEFORE) / 2,
};
enum { FIRST_VI, FIRST_CAUSE, FIRST_SAME, FIRST_OTHER, FIRST_SAME_AGED, FIRST_OTHER_AGED, FIRST_PREDECESSORS };
enum { FIRST_PHASES = 2, FIRST_CELLS = FIRST_PHASES * FIRST_PREDECESSORS * 2 * SOURCE_STATES };
#define FIRST_NEW UINT32_C(0x13579be0)
#define FIRST_NEAR UINT32_C(0x518a6d24)
#define FIRST_REMOTE UINT32_C(0xc523489a)
#define first_same ACCU_SCRATCH_ARRAY(beam_first_same, uint32_t)
#define first_other ACCU_SCRATCH_ARRAY(beam_first_other, uint32_t)

extern const uint8_t accu_cache_beam_first_work[], accu_cache_beam_first_work_end[];
extern const uint8_t accu_cache_beam_first_pre_slot[], accu_cache_beam_first_demand_slot[];
extern const uint8_t accu_cache_beam_first_cause[], accu_cache_beam_first_sw[];

struct first_calibration {
    struct edge begin, end;
    uint32_t period_lo, period_hi;
};

struct first_window {
    uint32_t addr, predecessor, phase, lead, timeout, write_value;
    uint32_t tag_before, tag_after;
    struct edge edge;
    struct bracket pre;
    uint32_t pre_value;
    struct bracket demand;
    uint32_t value;
    struct bracket end;
    uint32_t end_vi;
};

struct first_trial {
    struct first_window timed;
    struct sound before, after;
    uint32_t devices_before[DEVICES], devices_after[DEVICES];
    uint32_t errors, failed;
};

_Static_assert(offsetof(struct first_window, tag_before) == BEAM_FIRST_TAG_BEFORE &&
               offsetof(struct first_window, edge) == BEAM_FIRST_EDGE &&
               offsetof(struct first_window, pre) == BEAM_FIRST_PRE &&
               offsetof(struct first_window, demand) == BEAM_FIRST_DEMAND &&
               offsetof(struct first_window, end) == BEAM_FIRST_END &&
               sizeof(struct first_window) == BEAM_FIRST_WINDOW_BYTES &&
               sizeof(struct first_trial) == 180 &&
               sizeof(struct first_trial) <= ACCU_beam_store_trial_BYTES &&
               sizeof(struct packet) + sizeof(struct first_calibration) +
                   VISITS * FIRST_CELLS * sizeof(struct first_trial) <= ACCU_probe_packet_BYTES,
               "Beam first-access packet and assembly layout");
_Static_assert((ACCU_beam_copy_source_OFFSET >> 11) == (ACCU_beam_first_same_OFFSET >> 11) &&
               (ACCU_beam_first_same_OFFSET >> 11) != (ACCU_beam_first_other_OFFSET >> 11) &&
               (ACCU_beam_first_same_OFFSET % 2048) == (ACCU_beam_first_other_OFFSET % 2048),
               "Matched RDRAM page offsets for the first-access predecessor");

static BEAM_LATE(first_patch) void patch_first(unsigned predecessor, bool store)
{
    const size_t pre = (uintptr_t)accu_cache_beam_first_pre_slot - (uintptr_t)accu_cache_beam_first_work;
    const size_t demand = (uintptr_t)accu_cache_beam_first_demand_slot - (uintptr_t)accu_cache_beam_first_work;
    const uint8_t *pre_code = predecessor == FIRST_CAUSE ? accu_cache_beam_first_cause
                                                         : accu_cache_beam_first_pre_slot;
    const uint8_t *demand_code = store ? accu_cache_beam_first_sw : accu_cache_beam_first_demand_slot;
    memcpy(code_area + pre, pre_code, 4);
    memcpy(code_area + demand, demand_code, 4);
    data_cache_hit_writeback(code_area + pre, demand - pre + 4);
    inst_cache_hit_invalidate(code_area + pre, demand - pre + 4);
}

static BEAM_LATE(first_calibrate) bool calibrate_first(volatile struct first_calibration *cal)
{
    if (!beam_first_anchor(&cal->begin, FIRST_CAL_BEFORE) ||
        !beam_first_anchor(&cal->end, FIRST_CAL_AFTER))
        return false;
    cal->period_lo = (cal->end.count.lo - cal->begin.count.hi) / FIRST_CAL_LINES;
    cal->period_hi = (cal->end.count.hi - cal->begin.count.lo + FIRST_CAL_LINES - 1) / FIRST_CAL_LINES;
    return cal->period_lo >= 2800 && cal->period_hi <= 3100 &&
           cal->period_hi - cal->period_lo < 64;
}
