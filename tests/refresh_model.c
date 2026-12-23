#include "refresh.h"
#include "refresh_hw.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>

enum { RI = 0xa4700010u, CONTROL = 0xa4400000u,
       TOTAL = 0xa440001cu, LEAP = 0xa4400020u,
       CURRENT = 0xa4400010u, INTR = 0xa440000cu, VTOTAL = 0xa4400018u,
       HSTART = 0xa4400024u, VSTART = 0xa4400028u, EN = 1u << 17, BANK = 1u << 16 };
static uint32_t now, next, last_edge, ri, total, leap, control;
static uint32_t next_line, current, intr, vtotal, hstart, vstart;
static bool vi_stalled;
static unsigned enables, disables, edges;
static bool stopped;
static uint32_t ai_length;
static uint32_t refreshed[512];
static unsigned next_row;

static void advance(uint32_t ticks)
{
    now += ticks;
    while ((int32_t)(now-next_line) >= 0) {
        if ((control & 3) && !vi_stalled) {
            current += 2;
            if (current > vtotal) current = 0;
        }
        next_line += total == 4095 ? 4000 : total == 1023 ? 1000 : 3000;
    }
    if (stopped || !(ri & EN))
        return;
    while ((int32_t)(now - next) >= 0) {
        for (unsigned n = 0; n < 2; ++n) {
            assert((uint32_t)(next - refreshed[next_row]) <= TICKS_FROM_MS(17));
            refreshed[next_row] = next;
            next_row = (next_row + 1) % 512;
        }
        ri ^= BANK;
        last_edge = next;
        next += total == 4095 ? 4000 : total == 1023 ? 1000 : 3000;
        ++edges;
    }
}

uint32_t refresh_count(void)
{
    advance(10);
    return now;
}

uint32_t refresh_read(uintptr_t address)
{
    advance(10);
    switch (address) {
    case RI: return ri;
    case CONTROL: return control;
    case TOTAL: return total;
    case LEAP: return leap;
    case CURRENT: return current;
    case INTR: return intr;
    case VTOTAL: return vtotal;
    case HSTART: return hstart;
    case VSTART: return vstart;
    case 0xa4040010u: return 1;
    case 0xa410000cu: case 0xa450000cu: case 0xa4600010u: case 0xa4800018u: return 0;
    case 0xa4500004u: return ai_length;
    default: assert(false); return 0;
    }
}

void refresh_write(uintptr_t address, uint32_t value)
{
    advance(10);
    switch (address) {
    case RI:
        /* Read-modify-write must never feed an asynchronous bank snapshot
         * back to RI merely to enable refresh which is already enabled. */
        assert((value & EN) != (ri & EN));
        assert((value & ~(EN | BANK)) == (ri & ~(EN | BANK)));
        if (value & EN) {
            ++enables;
            next = now + 1000;
        } else {
            ++disables;
            /* Disabling must happen after the witnessed command settles. */
            assert((uint32_t)(now - last_edge) >= TICKS_FROM_US(2));
            assert((int32_t)(next - now) > 0);
        }
        ri = value;
        break;
    case TOTAL:
        total = value;
        next_line = now + (total == 4095 ? 4000 : total == 1023 ? 1000 : 3000);
        next = now + (total == 1023 ? 1000 : 3000);
        break;
    case LEAP: leap = value; break;
    case CONTROL: control = value; break;
    case INTR: intr = value; break;
    case VTOTAL: vtotal = value; break;
    case HSTART: hstart = value; break;
    case VSTART: vstart = value; break;
    default: assert(false);
    }
}

bool rising_edge(struct accu_refresh_edge *edge, uint32_t limit)
{
    /* The host RI model advances time at register accesses. */
    const uint32_t start = refresh_count();
    uint32_t previous = BANK, lo = start;
    for (;;) {
        const uint32_t before = refresh_count();
        const uint32_t next = refresh_read(RI) & BANK;
        const uint32_t hi = refresh_count();
        if (hi - start >= limit)
            return false;
        if (!previous && next) {
            if (edge)
                *edge = (struct accu_refresh_edge){lo, hi};
            return true;
        }
        previous = next;
        lo = before;
    }
}

static void reset(uint32_t start)
{
    now = start;
    next = now + 3000;
    next_line = now + 3000;
    current = 126;intr = 2;vtotal = 525;hstart = 0x006c02ec;vstart = 0x002501ff;
    vi_stalled = false;
    last_edge = now;
    ri = 0x007e3634;
    total = 3093;
    leap = 0x0c150c15;
    control = ai_length = 0;
    enables = disables = edges = 0;
    stopped = false;
    next_row = 0;
    for (unsigned row = 0; row < 512; ++row)
        refreshed[row] = now - (255 - row / 2) * 3000;
}

static void restored(void)
{
    assert(ri & EN);
    assert((ri & ~BANK) == 0x007e3634);
    assert(total == 3093 && leap == 0x0c150c15);
    assert(!control && intr == 2 && vtotal == 525);
    assert(hstart == 0x006c02ec && vstart == 0x002501ff);
}

static void ordinary(uint32_t start, bool idle)
{
    reset(start);
    struct accu_result r = {0};
    assert(accu_refresh_begin(&r));
    assert(edges >= 512);
    unsigned before = edges;
    for (unsigned n = 0; n < 32; ++n) {
        assert(accu_refresh_pause(&r));
        assert(!(ri & EN));
        advance(TICKS_FROM_US(200));
        assert(accu_refresh_resume(&r));
        assert(ri & EN);
        if (idle) advance(TICKS_FROM_MS(2));
    }
    assert(edges - before > 512); /* Long groups require additional sweeps. */
    accu_timing(&r, 100, 99, 101);
    accu_refresh_cleanup(&r);
    assert(r.kind == ACCU_TIMING);
    assert(enables == 32 && disables == 32);
    restored();
    advance(TICKS_FROM_MS(17)); /* Returning to the slow cycle preserves retention. */
    unsigned writes = enables;
    accu_refresh_cleanup(&r); /* Inactive cleanup is harmless. */
    assert(writes == enables);
}

static void automatic_windows(void)
{
    reset(0);
    struct accu_result r = {0};
    assert(accu_refresh_begin(&r));
    for (unsigned n = 0; n < 16; ++n) {
        struct accu_refresh_edge edge;
        assert(accu_refresh_window(&r, true, &edge));
        assert((int32_t)(last_edge-edge.lower) >= 0);
        assert((int32_t)(edge.upper-last_edge) >= 0);
        advance(TICKS_FROM_US(500));
        assert(accu_refresh_resume(&r));
        assert(ri & EN);
    }
    accu_refresh_cleanup(&r);
    assert(!enables && !disables);
    restored();
}

static void horizontal_windows(void)
{
    const unsigned totals[] = {0, 3093, 4095};
    for (unsigned i = 0; i < 3; ++i) {
        reset(0);
        struct accu_result r = {0};
        assert(accu_refresh_begin(&r));
        for (unsigned initial = 0; initial < 2; ++initial) {
            if (!!(ri & BANK) != initial)
                advance(next - now);
            struct accu_refresh_edge edge;
            assert(accu_refresh_rising_window_horizontal(&r, &edge, totals[i]));
            assert(total == (totals[i] ? totals[i] : 1023));
            assert(!(ri & EN) && (ri & BANK));
            assert(last_edge - edge.lower <= edge.upper - edge.lower);
            assert(edge.upper - edge.lower <= 128);
            assert(accu_refresh_resume(&r));
            assert(total == 1023 && (ri & EN));
        }
        stopped = true;
        assert(!accu_refresh_rising_window_horizontal(&r, NULL, totals[i]));
        assert(accu_refresh_timeout_reason() == ACCU_REFRESH_BANK_EDGE_TIMEOUT);
        assert(ri & EN);
        stopped = false;
        accu_refresh_cleanup(&r);
        restored();
    }
}

static void quiet_windows(uint32_t start, bool exception)
{
    reset(start);
    struct accu_result r = {0};
    assert(accu_refresh_quiet_begin(&r));
    assert(!control && !hstart && vstart == 0x03ff0000 && vtotal == 511 && intr == 1023);
    for (unsigned n = 0; n < 16; ++n) {
        assert(accu_refresh_quiet_pause(&r));
        assert(!(ri & EN) && control == 2 && total == 4095 && leap == 0x0fff0fff);
        assert(ri & BANK); /* Quiet probes always use the rising bank edge. */
        if (exception) {
            accu_refresh_fault();
            assert((ri & EN) && !control && total == 1023);
            r = (struct accu_result){.kind=ACCU_EXPECTED_FAULT,.value=0x24};
            break;
        }
        uint32_t line = refresh_read(CURRENT);
        while (refresh_read(CURRENT) == line) {}
        refresh_write(CONTROL,0); /* Assembly's line-aligned stop. */
        advance(TICKS_FROM_US(200));
        assert(accu_refresh_resume(&r));
        assert((ri & EN) && !control && total == 1023 && leap == 0x03ff03ff);
    }
    accu_refresh_cleanup(&r);
    if (exception) assert(r.kind == ACCU_EXPECTED_FAULT);
    restored();
}

int main(void)
{
    quiet_windows(0,false);
    quiet_windows(UINT32_MAX-100000,false);
    quiet_windows(0,true);
    reset(0);
    struct accu_result quiet_result = {0};
    assert(accu_refresh_quiet_begin(&quiet_result));
    assert(accu_refresh_quiet_pause(&quiet_result));
    assert(!accu_refresh_resume(&quiet_result)); /* Assembly omitted VI stop. */
    accu_refresh_cleanup(&quiet_result);
    restored();
    reset(0);
    vi_stalled = true;
    assert(!accu_refresh_quiet_begin(&quiet_result));
    accu_refresh_cleanup(&quiet_result);
    restored();
    reset(0);
    assert(accu_refresh_begin(&quiet_result));
    assert(!accu_refresh_quiet_pause(&quiet_result)); /* Wrong cohort API. */
    accu_refresh_cleanup(&quiet_result);
    restored();
    automatic_windows();
    horizontal_windows();
    ordinary(0, false);
    ordinary(0, true);
    ordinary(UINT32_MAX - 100000, false); /* Count wrap in a recovery sweep. */
    reset(0);
    struct accu_result r = {0};
    control = 2;
    assert(!accu_refresh_begin(&r));
    assert(r.kind == ACCU_DIFFERENT && total == 3093 && !enables && !disables);
    reset(0);
    ai_length = 128;
    assert(!accu_refresh_begin(&r));
    assert(r.kind == ACCU_DIFFERENT && total == 3093 && !disables);
    reset(0);
    ri &= ~EN;
    assert(!accu_refresh_begin(&r));
    accu_refresh_cleanup(&r);
    assert(!(ri & EN) && !enables); /* Failed preconditions borrow no state. */
    assert(!accu_refresh_resume(&r));
    assert(!(ri & EN) && !enables);
    reset(0);
    stopped = true;
    uint32_t start = now;
    assert(!accu_refresh_begin(&r));
    accu_refresh_cleanup(&r);
    assert((uint32_t)(now - start) < TICKS_FROM_US(500));
    restored();
    reset(0);
    assert(accu_refresh_begin(&r));
    assert(accu_refresh_pause(&r));
    advance(TICKS_FROM_US(2900));
    assert(accu_refresh_resume(&r));
    accu_refresh_cleanup(&r);
    restored();
    reset(0);
    assert(accu_refresh_begin(&r));
    assert(accu_refresh_pause(&r));
    advance(TICKS_FROM_US(3100));
    assert(!accu_refresh_resume(&r));
    accu_refresh_cleanup(&r);
    assert(r.kind == ACCU_DIFFERENT);
    restored();
    reset(0);
    assert(accu_refresh_begin(&r));
    assert(accu_refresh_pause(&r));
    accu_refresh_fault();
    assert(ri & EN); /* Restore refresh before returning from the exception. */
    r = (struct accu_result){.kind = ACCU_EXPECTED_FAULT, .value = 0x24};
    accu_refresh_cleanup(&r);
    assert(r.kind == ACCU_EXPECTED_FAULT && r.value == 0x24);
    restored();
    reset(0);
    assert(accu_refresh_begin(&r));
    assert(accu_refresh_pause(&r));
    accu_refresh_fault();
    stopped = true;
    r.kind = ACCU_EXPECTED_FAULT;
    accu_refresh_cleanup(&r);
    assert(r.kind == ACCU_DIFFERENT); /* Expected faults cannot hide cleanup failures. */
    restored();
    reset(0);
    assert(accu_refresh_begin(&r));
    assert(accu_refresh_pause(&r));
    r.kind = ACCU_PENDING;
    accu_refresh_cleanup(&r); /* Missing resume is a test bug, not a pass. */
    assert(r.kind == ACCU_DIFFERENT);
    restored();
    return 0;
}
