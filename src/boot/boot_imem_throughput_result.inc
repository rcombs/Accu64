/* #1355 compares the same register-only or local-data loop on both sides
   of RAM training. Only state, data and control flow affect the ROM grade. */
#include "boot_imem_throughput.h"
#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_devices.h"
#include "rdp/rdp_test.h"
#include "refresh.h"
#include "refresh_pause.h"
#include "scratch_code.h"

#include "boot_imem_throughput_common.inc"

struct boot_imem_packet {
    uint32_t magic, version, profile, flags, epochs, runner;
    uint32_t status[2], compare[2], ri[2], horizontal[2], leap[2];
    struct boot_imem_epoch epoch[3];
};

#define EIT_PACKET (*(struct boot_imem_packet *)ACCU_SCRATCH(probe_packet))
#define EIT_CALLER ACCU_SCRATCH(grant_release_code)

_Static_assert(sizeof EIT_PACKET <= ACCU_probe_packet_BYTES - 64 &&
               EIT_RUNNER_BYTES <= ACCU_grant_release_code_BYTES &&
               offsetof(struct boot_imem_stamps, done) == EIT_DONE &&
               sizeof(struct boot_imem_visit) == 144,
               "EIT1 scratch and capture layout");

static volatile uint32_t eit_armed;
static uint32_t eit_last_resume;
static exception_handler_t eit_previous;

static void eit_resume(void)
{
    if (eit_armed) {
        const uint32_t ri = eit_read(0xa4700010u);
        if ((ri ^ eit_armed) & ~ACCU_IPL3_REFRESH_BANK)
            refresh_write(0xa4700010u, (eit_armed & ~ACCU_IPL3_REFRESH_BANK) | (ri & ACCU_IPL3_REFRESH_BANK));
        eit_armed = 0;
        eit_last_resume = eit_count();
    }
}

static void eit_fault(exception_t *exception)
{
    eit_resume();
    eit_previous(exception);
}

static void eit_restore(void)
{
    eit_resume();
    if (eit_last_resume)
        while (eit_count() - eit_last_resume < TICKS_FROM_MS(45)) {}
    register_exception_handler(eit_previous);
    accu_probe_restore_rdp_sp_video();
}

static void eit_capture(struct accu_result *result)
{
    struct boot_imem_packet *const p = &EIT_PACKET;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    p->ri[1] = eit_read(0xa4700010u);
    p->horizontal[1] = eit_read(0xa440001cu);
    p->leap[1] = eit_read(0xa4400020u);
    if (p->status[0] != p->status[1] || p->compare[0] != p->compare[1] ||
        ((p->ri[0] ^ p->ri[1]) & ~ACCU_IPL3_REFRESH_BANK) ||
        p->horizontal[0] != p->horizontal[1] || p->leap[0] != p->leap[1])
        p->flags |= EIT_BAD_RESTORE;
    const size_t bytes = offsetof(struct boot_imem_packet, epoch) + p->epochs * sizeof *p->epoch;
    data_cache_hit_writeback(p, bytes);
    accu_boot_probe_record(ACCU_BOOT_COUNT, p->flags, p, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
}

static void eit_late_visit(volatile struct boot_imem_visit *row, unsigned order,
                           uint32_t ri, bool automatic)
{
    eit_prepare(row, order);
    struct refresh_pause guard;
    if (!refresh_pause_guard(&eit_armed, &guard, true, automatic)) {
        row->flags |= EIT_BAD_PAUSE;
        return;
    }
    const uint32_t expected = ri & ~(ACCU_IPL3_REFRESH_BANK | (automatic ? 0 : ACCU_IPL3_REFRESH_AUTO));
    const uint32_t before = eit_read(0xa4700010u);
    if (before == (expected | ACCU_IPL3_REFRESH_BANK))
        ((eit_call)EIT_CALLER)(&row->stamp, row->requested);
    const uint32_t end = eit_read(0xa4700010u);
    const uint32_t restore_start = eit_count();
    eit_resume();
    const uint32_t restored = eit_count();

    row->guard[0] = guard.lower;
    row->guard[1] = guard.upper;
    row->guard[2] = guard.opened;
    row->guard[3] = guard.written;
    row->ri[0] = before;
    row->ri[1] = end;
    row->ri[2] = eit_read(0xa4700010u);
    row->resume[0] = restore_start;
    row->resume[1] = restored;
    if (before != (expected | ACCU_IPL3_REFRESH_BANK) || (end & ~ACCU_IPL3_REFRESH_BANK) != expected ||
        ((row->ri[2] ^ ri) & ~ACCU_IPL3_REFRESH_BANK) ||
        (!automatic && restored - guard.opened > TICKS_FROM_MS(3)))
        row->flags |= EIT_BAD_PAUSE;
    if (!row->flags) {
        eit_check(row);
        if (!row->clocks)
            row->flags |= EIT_BAD_PATH;
    }
    if (!automatic)
        while (eit_count() - restored < TICKS_FROM_MS(45)) {}
}

static void eit_late(struct boot_imem_packet *p, uint32_t origin, bool automatic)
{
    volatile struct boot_imem_epoch *const live = (void *)EIT_TRACE;
    eit_clear(live);
    live->profile = p->profile;
    live->origin = origin;
    eit_state(&live->before);
    if (!eit_idle(&live->before) || live->before.horizontal != 0x7ff || live->before.leap != 0x07ff07ffu ||
        !(live->before.ri_refresh & ACCU_IPL3_REFRESH_AUTO) || accu_refresh_devices_busy()) {
        live->flags = EIT_BAD_CONTEXT;
    } else {
        for (unsigned i = 0; i < EIT_VISITS; ++i) {
            const unsigned order = p->profile == EIT_REVERSE ? EIT_VISITS - 1 - i : i;
            volatile struct boot_imem_visit *const row = &live->rows[i];
            eit_late_visit(row, order, live->before.ri_refresh, automatic);
            live->flags |= row->flags;
            ++live->visits;
            if (row->flags)
                break;
        }
    }
    eit_state(&live->after);
    if (!eit_same_context(live) || accu_refresh_devices_busy())
        live->flags |= EIT_BAD_CONTEXT;
    live->magic = EIT_MAGIC;
    eit_copy(&p->epoch[p->epochs++], live);
    p->flags |= live->flags;
}

static void boot_imem_result(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    const volatile struct boot_imem_epoch *const early = (void *)EIT_SAVED;
    if (!ACCU64_BOOT_IMEM_ENABLED || get_tv_type() != TV_NTSC || sys_reset_type() != RESET_COLD ||
        !accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != ACCU_BOOT_COUNT || selection.parameter != profile) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    struct boot_imem_packet *const p = &EIT_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = EIT_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->runner = (uintptr_t)EIT_CALLER;
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    p->ri[0] = eit_read(0xa4700010u);
    p->horizontal[0] = eit_read(0xa440001cu);
    p->leap[0] = eit_read(0xa4400020u);
    eit_armed = 0;
    eit_last_resume = 0;
    eit_previous = register_exception_handler(eit_fault);
    accu_on_cleanup(eit_restore);
    accu_after_cleanup(eit_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    eit_copy(&p->epoch[p->epochs++], early);
    if (early->magic != EIT_MAGIC || early->profile != profile || early->first != report.ipl3.first ||
        early->visits != EIT_VISITS) {
        p->flags = EIT_BAD_CONTEXT;
        return;
    }
    p->flags = early->flags;
    for (unsigned i = 0; i < EIT_VISITS; ++i) {
        const unsigned order = profile == EIT_REVERSE ? EIT_VISITS - 1 - i : i;
        if (early->rows[i].requested != eit_trips(order) || early->rows[i].form != order % EIT_FORMS)
            p->flags |= EIT_BAD_PATH;
    }
    if (p->flags)
        return;

    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = EIT_BAD_CONTEXT;
        return;
    }
    struct refresh_vi_horizontal horizontal;
    refresh_vi_match_ntsc(&horizontal, 0x7ff);
    const uint32_t changed = eit_count();
    while (eit_count() - changed < TICKS_FROM_US(400)) {}
    uint32_t origin;
    if (!accu_rdp_entry_phase(&origin)) {
        p->flags = EIT_BAD_CONTEXT;
        return;
    }
    accu_install_code(EIT_CALLER, eit_runner, EIT_RUNNER_BYTES);
    eit_late(p, origin, profile == EIT_FORWARD);
    if (!p->flags)
        eit_late(p, origin, profile == EIT_REVERSE);
}
