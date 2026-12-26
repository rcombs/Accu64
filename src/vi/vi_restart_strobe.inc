/* Fixed VRE1 store and read PCs, with an independent VI compare epoch
   collected while the beam is still moving. */
#include "rdram/ri_own_strobe_fit.h"

enum { VRS_NEUTRAL, VRS_BANK, VRS_CONTROL, VRS_STOPPED, VRS_RUNNING };
enum {
    VRS_MAGIC = 0x56525331, VRS_MARKS = 4, VRS_SHIFTS = 7, VRS_STRIDE = 7,
    VRS_FIRST = 22, VRS_LAST = 33, VRS_SLED_BASE = 19, VRS_GUARD_LAST = 55,
    VRS_BAD_MARKER = 1 << 12, VRS_BAD_STATE = 1 << 13, VRS_BAD_PORT = 1 << 14,
    VRS_BAD_SLOT = 1 << 15,
    VRS_MI_MASK = 0xa430000c, VRS_IP2 = 0x400, VRS_BANK_BIT = 0x10000,
};
static const uint8_t vrs_controls[] __attribute__((section(".rodata.vrs_controls"))) = {22, 25, 28, 33};
static const uint8_t vrs_second_age[] __attribute__((section(".rodata.vrs_second_age"))) = {22, 24, 25, 26, 28, 33};
static const uint8_t vrs_lines[VRS_MARKS] __attribute__((section(".rodata.vrs_lines"))) = {38, 44, 48, 52};
enum {
    VRS_DENSE = VRS_SHIFTS * (VRS_LAST - VRS_FIRST + 1) * VRQ_PHASES * 2,
    VRS_CONTROLS = VRS_SHIFTS * sizeof vrs_controls * VRQ_PHASES,
    VRS_GUARD = (VRS_GUARD_LAST - VRS_LAST) * VRQ_PHASES,
    VRS_ALTERNATE = sizeof vrs_second_age * VRQ_PHASES,
    VRS_ROWS = VRS_DENSE + VRS_CONTROLS + VRS_GUARD + VRS_ALTERNATE + VRQ_REFERENCES,
};
struct vrs_marker { uint32_t lo, hi, halves; };
struct vrs_cause { uint32_t count, next, cause; };
struct vrs_plan { struct vrq_plan timing; unsigned port; };
struct vrs_row {
    struct vrq_row timing;
    struct vps_write disable;
    uint32_t bank_before[3], bank_after[3];
    struct vrs_marker marker[VRS_MARKS];
};
struct vrs_packet {
    struct vps_run_header h;
    uint32_t code, read, control, before, after, mask_before, mask_after;
    struct vrs_row rows[VRS_ROWS];
};

extern const uint32_t vrq_warm_limit[], vrs_dispatch[], vrs_prepare[], vrs_load[], vrs_end[];
static uint32_t vrs_saved_mask;

_Static_assert(sizeof(struct vrs_row) == 188 && offsetof(struct vrs_packet, rows) == 304 &&
               sizeof(struct vrs_packet) + 64 <= ACCU_probe_packet_BYTES,
               "VRS1 raw packet and scope mailbox capacity");

static void vrs_restore(void)
{
    restore();
    uint32_t commands = 0;
    for (unsigned bit = 0; bit < 6; ++bit)
        commands |= (vrs_saved_mask & (1u << bit) ? 2u : 1u) << (2 * bit);
    refresh_write(VRS_MI_MASK, commands);
}

static inline struct vrs_cause vrs_cause(void)
{
    struct vrs_cause s;
    __asm__ volatile("mfc0 %0,$9; mfc0 %1,$13; nop; mfc0 %2,$9"
                     : "=&r"(s.count), "=&r"(s.cause), "=&r"(s.next) :: "memory");
    return s;
}

static bool vrs_capture_marker(unsigned compare, struct vrs_marker *edge)
{
    vi_write_index(INTR, compare);
    vi_write_index(CURRENT, 0);
    const uint32_t start = TICKS_READ();
    struct vrs_cause low, high;
    do {
        low = vrs_cause();
        if (low.count - start > TICKS_FROM_US(200))
            return false;
    } while (low.cause & VRS_IP2);
    for (;;) {
        high = vrs_cause();
        if (high.cause & VRS_IP2)
            break;
        if (high.count - start > TICKS_FROM_MS(4))
            return false;
        low = high;
    }
    const unsigned low_half = low.next - low.count - 1, high_half = high.next - high.count - 1;
    *edge = (struct vrs_marker){low.count, high.count, low_half | high_half << 1};
    return low_half <= 1 && high_half <= 1 && high.count - low.count <= 64 &&
           line(vi_read_index(CURRENT)) == compare;
}

static bool vrs_mark(struct vrs_marker edges[VRS_MARKS])
{
    const uint32_t start = TICKS_READ();
    while (line(vi_read_index(CURRENT)) >= vrs_lines[0] - 4)
        if (TICKS_READ() - start > TICKS_FROM_MS(21))
            return false;
    bool valid = true;
    for (unsigned i = 0; i < VRS_MARKS; ++i) {
        if (!vrs_capture_marker(vrs_lines[i], &edges[i])) {
            valid = false;
            break;
        }
    }
    vi_write_index(INTR, VPS_IRQ_PARK);
    vi_write_index(CURRENT, 0);
    return valid;
}

static struct vrs_plan vrs_plan_at(unsigned index)
{
    if (index < VRQ_REFERENCES / 2 || index >= VRS_ROWS - VRQ_REFERENCES / 2) {
        const unsigned slot = index < VRQ_REFERENCES / 2 ? index : VRQ_ROWS - (VRS_ROWS - index);
        const struct vrq_plan ref = vrq_plan_at(slot);
        return (struct vrs_plan){ref, ref.arm == VRQ_STOPPED ? VRS_STOPPED : VRS_RUNNING};
    }
    index -= VRQ_REFERENCES / 2;
    unsigned age, phase, shift = 0, arm = VRS_NEUTRAL, stop_age = VPS_EARLY_AGE;
    if (index < VRS_DENSE) {
        arm = index & 1 ? VRS_BANK : VRS_NEUTRAL;
        phase = index / 2 % VRQ_PHASES;
        index /= 2 * VRQ_PHASES;
        age = VRS_FIRST + index % (VRS_LAST - VRS_FIRST + 1);
        shift = index / (VRS_LAST - VRS_FIRST + 1);
    } else if ((index -= VRS_DENSE) < VRS_CONTROLS) {
        arm = VRS_CONTROL;
        phase = index % VRQ_PHASES;
        index /= VRQ_PHASES;
        age = vrs_controls[index % sizeof vrs_controls];
        shift = index / sizeof vrs_controls;
    } else if ((index -= VRS_CONTROLS) < VRS_GUARD) {
        phase = index % VRQ_PHASES;
        age = VRS_LAST + 1 + index / VRQ_PHASES;
    } else {
        index -= VRS_GUARD;
        phase = index % VRQ_PHASES;
        age = vrs_second_age[index / VRQ_PHASES];
        stop_age = 960;
        shift = 3;
    }
    return (struct vrs_plan){{VRQ_CPU_ONLY, phase, stop_age, age - VRS_SLED_BASE,
                              VRQ_RESUME_LEAD - shift * VRS_STRIDE}, arm};
}

static void vrs_patch(const uint32_t *slot, const uint32_t *words, unsigned bytes)
{
    accu_install_code(VRQ_CODE + (slot - vrq_image) * 4, words, bytes);
}

static bool vrs_install(struct vrs_packet *p, unsigned profile)
{
    const uintptr_t code = (uintptr_t)VRQ_CODE;
    const unsigned bytes = (vrs_end - vrq_image) * 4;
    const unsigned stop_bytes = (vps_end - vps_image) * 4;
    const uintptr_t stop_index = (uintptr_t)VPS_CODE & 0x3fff, offer_index = code & 0x3fff;
    if (bytes > ACCU_yield_dpc_list_BYTES - 0x800 || stop_index + stop_bytes > offer_index ||
        offer_index + bytes > 0x4000 || !vps_install(&p->h, profile))
        return false;
    p->code = code;
    p->read = code + (vrq_read - vrq_image) * 4;
    p->control = code + (vrq_control - vrq_image) * 4;
    p->h.on = code + (vrq_enable - vrq_image) * 4;
    accu_install_code(VRQ_CODE, vrq_image, bytes);
    const uint32_t dispatch[] = {0x10000000u | (uint16_t)(vrs_prepare - vrs_dispatch - 1), 0};
    const uint32_t warm = (vrq_warm_limit[0] & 0xffff0000u) | bytes;
    vrs_patch(vrs_dispatch, dispatch, sizeof dispatch);
    vrs_patch(vrq_warm_limit, &warm, sizeof warm);
    vrs_patch(vrq_read, vrs_load, 4);
    vrs_saved_mask = p->mask_before;
    accu_on_cleanup(vrs_restore);
    refresh_write(VRS_MI_MASK, 0x555);
    refresh_write(VRS_MI_MASK, 0x080);
    return true;
}

static unsigned vrs_visit(struct vrs_row *out, const struct vrs_plan *plan, const struct vps_run_header *h)
{
    const unsigned kind = plan->port;
    struct vrq_row *const row = &out->timing;
    if (kind >= VRS_STOPPED)
        return vrq_visit(row, &plan->timing, h, NULL);
    const uintptr_t port = kind == VRS_BANK ? VRQ_RI_BASE :
                           kind == VRS_CONTROL ? VRQ_VI_BASE - 16 : VRQ_VI_BASE;
    struct vrq_aux aux = {.port = port};
    /* Finish initializing the worker before the line-52 compare. The
       resident sampler must start watching CURRENT in that same field. */
    vrq_prepare(VPS_WORK, &plan->timing, h, port, 0);
    if (!vrs_mark(out->marker))
        return VRS_BAD_MARKER;
    unsigned flags = vrq_visit(row, &plan->timing, h, &aux);
    out->disable = aux.disable;
    memcpy(out->bank_before, aux.bank_before, sizeof out->bank_before);
    memcpy(out->bank_after, aux.bank_after, sizeof out->bank_after);
    if (row->offer[3] == 0 && (flags & RESTART_NO_START))
        return flags;

    const uint32_t from = row->offer[2];
    const int opening = vrq_age(row->current.stamp, false, from) - vrq_age(row->offer, false, from);
    const int offer = vrq_age(row->offer, true, from) - vrq_age(row->offer, false, from);
    if (opening != VRS_SLED_BASE + (int)plan->timing.lag || offer != 2 ||
        row->edge_lo - out->marker[VRS_MARKS - 1].hi > 4 * vps_period(h) ||
        (int32_t)(row->offer[2] - aux.disable.close) <= 0)
        flags |= VPS_BAD_PHASE;
    if (kind == VRS_CONTROL && (aux.bank_before[1] != 0 || row->current.value != 2))
        flags |= VRS_BAD_PORT;
    if (kind != VRS_NEUTRAL &&
        (aux.bank_before[2] - aux.bank_before[0] > 96 ||
         (int32_t)(aux.bank_before[0] - aux.disable.close) <= 0 ||
         (int32_t)(row->offer[2] - aux.bank_before[2]) <= 0))
        flags |= VRS_BAD_PORT;
    if (kind == VRS_BANK &&
        ((row->current.value ^ aux.bank_before[1]) & ~VRS_BANK_BIT ||
         (row->current.value ^ aux.bank_after[1]) & ~VRS_BANK_BIT ||
         aux.bank_after[2] - aux.bank_after[0] > 96 ||
         (int32_t)(aux.bank_after[0] - row->current.stamp[3]) <= 0))
        flags |= VRS_BAD_PORT;
    return flags;
}

static unsigned vrs_issue_residue(const uint32_t stamp[6], uint32_t origin)
{
    /* Count advances every two CPU clocks (VR4300 manual §6.3.3).
       Both accesses issue one CPU clock after their opening stamp. */
    const unsigned half = stamp[1] - stamp[0] - 1;
    return (2 * ((stamp[2] - origin) % 3) + half + 1) % 3;
}

static bool vrs_slot_matches(const struct vrs_row *out, unsigned arm, uint32_t origin)
{
    const struct vrq_row *const row = &out->timing;
    const uint32_t *const load = row->current.stamp;
    uint32_t clocks;
    if (!accu_count_phase_cycles(load, &clocks))
        return false;

    const unsigned p = vrs_issue_residue(row->offer, origin), q = vrs_issue_residue(load, origin);
    const int age = vrq_age(load, false, row->offer[2]) - vrq_age(row->offer, false, row->offer[2]);
    static const int8_t nearest[] __attribute__((section(".rodata.nearest"))) = {0, 1, -1};
    const int aligned = 2 * age + nearest[q] - nearest[p];
    if (aligned % 3)
        return false;
    /* The load uses the nearest RCP edge. The CONTROL write crosses
       one slot later on residue two. The ROS1 spans use half CPU clocks. */
    const int slot = aligned / 3 - (p == 2);
    struct ros_span spans[2];
    const unsigned count = ros_spans(spans, q, (int)clocks - (25 + (q == 1)), false, false, false);
    for (int strobe = 22; strobe <= 23; ++strobe) {
        const uint32_t value = row->current.value;
        const bool value_matches = arm == VRS_BANK
            ? value == (out->bank_before[1] ^ (slot >= strobe ? VRS_BANK_BIT : 0))
            : line(value) == (slot < strobe - 5 ? PUB_START : 0);
        const int age_half = 3 * (slot - strobe);
        for (unsigned i = 0; value_matches && i < count; ++i)
            if ((spans[i].lo == ROS_PAST || age_half >= spans[i].lo) &&
                (spans[i].hi == ROS_FUTURE || age_half < spans[i].hi))
                return true;
    }
    return false;
}

static void vrs_experiment(struct accu_result *result, unsigned profile)
{
    struct vrs_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct vps_run_header *const h = &p->h;
    *p = (struct vrs_packet){
        .h = {.magic = VRS_MAGIC, .version = 1, .stride = sizeof(struct vrs_row), .elapsed = TICKS_READ()},
        .before = accu_refresh_devices_busy(), .mask_before = refresh_read(VRS_MI_MASK),
    };
    if (p->before || !vrs_install(p, profile)) {
        h->flags = VRS_BAD_STATE;
        restore();
    } else {
        vps_video(h, 0);
        const bool reverse = !(profile & 1);
        for (unsigned i = 0; i < VRS_ROWS; ++i) {
            const struct vrs_plan plan = vrs_plan_at(reverse ? VRS_ROWS - 1 - i : i);
            struct vrs_row *const row = &p->rows[h->count++];
            row->timing.flags = vrs_visit(row, &plan, h);
            h->flags |= row->timing.flags;
            if (row->timing.flags & (RESTART_NO_START | VRS_BAD_MARKER))
                break;
        }
        vrs_restore();
        for (unsigned i = 0; i < h->count; ++i) {
            const unsigned arm = vrs_plan_at(reverse ? VRS_ROWS - 1 - i : i).port;
            struct vrs_row *const row = &p->rows[i];
            if (arm <= VRS_BANK && !row->timing.flags && !vrs_slot_matches(row, arm, h->origin)) {
                row->timing.flags |= VRS_BAD_SLOT;
                h->flags |= VRS_BAD_SLOT;
            }
        }
    }
    snapshot(h->restored);
    p->after = accu_refresh_devices_busy();
    p->mask_after = refresh_read(VRS_MI_MASK);
    if (p->after || p->mask_after != p->mask_before || !same_mode(h->saved, h->restored))
        h->flags |= BAD_RESTORE;
    h->elapsed = TICKS_READ() - h->elapsed;
    accu_probe_capture(VI_PUBLICATION_WITNESS, p, offsetof(struct vrs_packet, rows) + h->count * sizeof p->rows[0]);
    accu_exact(result, h->flags, 0);
}
