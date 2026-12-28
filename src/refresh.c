#include "refresh.h"
#include "refresh_hw.h"

enum {
    RI_REFRESH = 0xa4700010u, VI_CONTROL = 0xa4400000u,
    VI_CURRENT = 0xa4400010u, VI_INTR = 0xa440000cu,
    VI_V_TOTAL_ADDR = 0xa4400018u, VI_H_START = 0xa4400024u,
    VI_V_START = 0xa4400028u,
    VI_H_TOTAL_ADDR = 0xa440001cu, VI_LEAP = 0xa4400020u,
    ENABLE = 1u << 17, BANK = 1u << 16,
    FAST_TOTAL = 1023, FAST_LEAP = 0x03ff03ff,
    QUIET_TOTAL = 4095, QUIET_LEAP = 0x0fff0fff,
    QUIET_V_TOTAL = 511, QUIET_V_START = 0x03ff0000,
    SWEEP_EDGES = 512,
};

static bool active, window_open, failed;
static bool quiet_mode, quiet_clock;
static uint32_t saved_h_start, saved_v_start, saved_v_total, saved_intr;
static uint32_t saved_total, saved_leap, epoch, pause_start;
static unsigned probe_total;
static bool probe_clock;
static uint32_t failure_value, failure_expected;
static enum accu_refresh_timeout timeout_reason;

enum accu_refresh_timeout accu_refresh_timeout_reason(void)
{
    return timeout_reason;
}

static bool fail(uint32_t value, uint32_t expected)
{
    if (!failed) {
        failed = true;
        failure_value = value;
        failure_expected = expected;
    }
    return false;
}

static void note_timeout(enum accu_refresh_timeout reason)
{
    if (!failed)
        timeout_reason = reason;
}

static bool report(struct accu_result *r)
{
    if (failed && r->kind != ACCU_FAULT)
        accu_exact(r, failure_value, failure_expected);
    return !failed;
}

static void enable(void)
{
    if (quiet_clock) {
        refresh_write(VI_CONTROL, 0);
        refresh_write(VI_H_TOTAL_ADDR, FAST_TOTAL);
        refresh_write(VI_LEAP, FAST_LEAP);
        quiet_clock = false;
    }
    uint32_t value = refresh_read(RI_REFRESH);
    /* BANK changes asynchronously. In particular, do not write its sampled
     * value back just to set an enable bit which is already set. */
    if (!(value & ENABLE))
        refresh_write(RI_REFRESH, value | ENABLE);
}

static bool sweep(void)
{
    enable();
    if (probe_clock) {
        refresh_write(VI_H_TOTAL_ADDR, FAST_TOTAL);
        refresh_write(VI_LEAP, FAST_LEAP);
        probe_clock = false;
    }
    uint32_t start = refresh_count(), edge = start;
    uint32_t bank = refresh_read(RI_REFRESH) & BANK;
    unsigned edges = 0;
    while (edges < SWEEP_EDGES) {
        uint32_t next = refresh_read(RI_REFRESH) & BANK;
        uint32_t now = refresh_count();
        if (next != bank) {
            bank = next;
            edge = now;
            ++edges;
        }
        if ((uint32_t)(now - edge) > TICKS_FROM_US(200)) {
            note_timeout(ACCU_REFRESH_BANK_EDGE_TIMEOUT);
            return fail(now - edge, TICKS_FROM_US(200));
        }
        if ((uint32_t)(now - start) > TICKS_FROM_MS(14)) {
            note_timeout(ACCU_REFRESH_BANK_SWEEP_TIMEOUT);
            return fail(now - start, TICKS_FROM_MS(14));
        }
    }
    epoch = refresh_count();
    return true;
}

static bool reject(struct accu_result *r, uint32_t value, uint32_t expected)
{
    fail(value, expected);
    return report(r);
}

uint32_t accu_refresh_devices_busy(void)
{
    return ((refresh_read(0xa4040010u) & 0xdu) != 1) |
                    (uint32_t)!!(refresh_read(0xa410000cu) & 0x740u) << 1 |
                    (uint32_t)!!refresh_read(0xa4500004u) << 2 |
                    (uint32_t)!!(refresh_read(0xa450000cu) & 0xc0000000u) << 3 |
                    (uint32_t)!!(refresh_read(0xa4600010u) & 3u) << 4 |
                    (uint32_t)!!(refresh_read(0xa4800018u) & 3u) << 5;
}

bool accu_refresh_begin_horizontal(struct accu_result *r, unsigned total)
{
    if (active)
        return reject(r, 1, 0);
    failed = false;
    timeout_reason = ACCU_REFRESH_NO_TIMEOUT;
    failure_value = failure_expected = 0;
    uint32_t ri = refresh_read(RI_REFRESH);
    uint32_t vi = refresh_read(VI_CONTROL);
    if (vi)
        return reject(r, vi, 0);
    if (!(ri & ENABLE))
        return reject(r, ri & ENABLE, ENABLE);
    const uint32_t busy = accu_refresh_devices_busy();
    if (busy)
        return reject(r, busy, 0);
    saved_total = refresh_read(VI_H_TOTAL_ADDR);
    saved_leap = refresh_read(VI_LEAP);
    probe_total = total;
    active = true;
    refresh_write(VI_H_TOTAL_ADDR, FAST_TOTAL);
    refresh_write(VI_LEAP, FAST_LEAP);
    if (!sweep())
        return report(r);
    return true;
}

bool accu_refresh_begin(struct accu_result *r)
{
    return accu_refresh_begin_horizontal(r, 0);
}

bool accu_refresh_quiet_begin(struct accu_result *r)
{
    if (!accu_refresh_begin(r))
        return false;
    saved_h_start = refresh_read(VI_H_START);
    saved_v_start = refresh_read(VI_V_START);
    saved_v_total = refresh_read(VI_V_TOTAL_ADDR);
    saved_intr = refresh_read(VI_INTR);
    quiet_mode = true;
    refresh_write(VI_H_START, 0);
    refresh_write(VI_V_START, QUIET_V_START);
    refresh_write(VI_V_TOTAL_ADDR, QUIET_V_TOTAL);
    refresh_write(VI_INTR, 1023); /* Outside the temporary field. */
    refresh_write(VI_CONTROL, 2);
    /* Clear any previously active vertical-fetch state at a field boundary.
     * Refresh stays enabled throughout this bounded setup. */
    uint32_t start = refresh_count();
    bool zero_seen = false;
    for (;;) {
        uint32_t line = refresh_read(VI_CURRENT) & 0x3feu;
        if (!line)
            zero_seen = true;
        else if (zero_seen)
            break;
        if ((uint32_t)(refresh_count() - start) > TICKS_FROM_MS(40)) {
            note_timeout(ACCU_REFRESH_VI_FIELD_TIMEOUT);
            return reject(r, line, 0);
        }
    }
    refresh_write(VI_CONTROL, 0);
    return true;
}
#ifdef __mips__
/* The horizontal guard includes the time from just before the last
 * BANK=0 read through just after the first BANK=1 read. Even the first
 * pair must run without an instruction refill. Fill all six 32-byte lines
 * before sampling and keep the timeout and both endpoints in registers.
 * Start with previous=1 so a high initial sample cannot count as an edge.
 * Leave 32 CPU clocks free of RI traffic between polls. Back-to-back
 * reads can miss BANK changes at the longest horizontal period. */
static inline __attribute__((always_inline)) bool rising_edge(struct accu_refresh_edge *edge, uint32_t limit)
{
    uint32_t start, previous, before, next, lo, hi, valid;
    asm volatile(
        ".set push\n\t.set noreorder\n\t"
        "la %[valid],1f\n\t"
        "cache 0x14,0(%[valid])\n\t"
        "cache 0x14,32(%[valid])\n\t"
        "cache 0x14,64(%[valid])\n\t"
        "cache 0x14,96(%[valid])\n\t"
        "cache 0x14,128(%[valid])\n\t"
        "cache 0x14,160(%[valid])\n\t"
        "b 1f\n\t"
        " nop\n\t"
        ".balign 32\n"
        "1: mfc0 %[start],$9\n\t"
        "li %[previous],1\n"
        "2: mfc0 %[before],$9\n\t"
        "lw %[next],0(%[ri])\n\t"
        "mfc0 %[hi],$9\n\t"
        "and %[next],%[next],%[bank]\n\t"
        "subu %[valid],%[hi],%[start]\n\t"
        "sltu %[valid],%[valid],%[limit]\n\t"
        "beqz %[valid],3f\n\t"
        " nop\n\t"
        "bnez %[previous],4f\n\t"
        " move %[previous],%[next]\n\t"
        "bnez %[next],3f\n\t"
        " nop\n"
        "4: .rept 32\n\t nop\n\t .endr\n\t"
        "b 2b\n\t"
        " move %[lo],%[before]\n"
        "3: .set pop"
        : [start] "=&r"(start), [previous] "=&r"(previous), [before] "=&r"(before),
          [next] "=&r"(next), [lo] "=&r"(lo), [hi] "=&r"(hi), [valid] "=&r"(valid)
        : [ri] "r"(RI_REFRESH), [bank] "r"(BANK), [limit] "r"(limit)
        : "memory");
    if (valid && edge)
        *edge = (struct accu_refresh_edge){lo, hi};
    return valid;
}
__attribute__((noipa, section(".text.accu64.after_scopes.final.355.ri_bank_edge")))
#endif

bool accu_refresh_bank_edge(struct accu_refresh_edge *edge)
{
    return active && !window_open && (refresh_read(RI_REFRESH) & ENABLE) &&
           rising_edge(edge, TICKS_FROM_US(200));
}

enum window_edge { EITHER_EDGE, RISING_EDGE, BRACKETED_RISING_EDGE };

static bool settle_horizontal(struct accu_result *r, unsigned total)
{
    const uint32_t leap = total << 16 | total;
    refresh_write(VI_H_TOTAL_ADDR, total);
    refresh_write(VI_LEAP, leap);
    /* Wait for two complete lines at the longest supported period. */
    const uint32_t changed = refresh_count();
    while ((uint32_t)(refresh_count() - changed) < TICKS_FROM_US(180)) {}
    if (refresh_read(VI_H_TOTAL_ADDR) != total || refresh_read(VI_LEAP) != leap)
        return reject(r, 0, 1);
    return true;
}

static bool open_window(struct accu_result *r, bool automatic,
                        struct accu_refresh_edge *edge, bool quiet, enum window_edge mode,
                        unsigned horizontal)
{
    if (!active || window_open || quiet != quiet_mode)
        return reject(r, 0, 1);
    /* Fast sweeps separate short groups. At most
     * 2 ms since the last completed sweep plus a 3 ms probe is allowed.
     * Sweep time is spent with automatic refresh enabled. */
    if ((uint32_t)(refresh_count() - epoch) > TICKS_FROM_MS(2) && !sweep())
        return report(r);

    if (probe_total) {
        if (horizontal)
            return reject(r, 0, 1);
        if (!probe_clock) {
            probe_clock = true;
            if (!settle_horizontal(r, probe_total))
                return false;
        }
    } else if (horizontal) {
        quiet_clock = true;
        if (!settle_horizontal(r, horizontal))
            return false;
    }

    if (mode == BRACKETED_RISING_EDGE) {
        if (!rising_edge(edge, TICKS_FROM_US(horizontal || probe_total ? 400 : 200))) {
            note_timeout(ACCU_REFRESH_BANK_EDGE_TIMEOUT);
            return reject(r, 0, 1);
        }
    } else {
        /* The ordinary contention window can use either direction. */
        uint32_t start = refresh_count(), lower = start, upper;
        const uint32_t limit = TICKS_FROM_US(probe_total ? 400 : 200);
        uint32_t bank = refresh_read(RI_REFRESH) & BANK;
        for (;;) {
            uint32_t before = refresh_count();
            uint32_t next = refresh_read(RI_REFRESH) & BANK;
            upper = refresh_count();
            if (next != bank && (mode == EITHER_EDGE || next))
                break;
            bank = next;
            lower = before;
            if ((uint32_t)(upper - start) > limit) {
                note_timeout(ACCU_REFRESH_BANK_EDGE_TIMEOUT);
                return reject(r, 0, 1);
            }
        }
        if (edge)
            *edge = (struct accu_refresh_edge){lower, upper};
    }
    uint32_t start = refresh_count();
    while ((uint32_t)(refresh_count() - start) < TICKS_FROM_US(2)) {}
    uint32_t ri = refresh_read(RI_REFRESH);
    if (!(ri & ENABLE))
        return reject(r, 0, ENABLE);
    pause_start = refresh_count();
    window_open = true;
    if (!automatic)
        refresh_write(RI_REFRESH, ri & ~ENABLE);
    if (quiet) {
        quiet_clock = true;
        refresh_write(VI_H_TOTAL_ADDR, QUIET_TOTAL);
        refresh_write(VI_LEAP, QUIET_LEAP);
        refresh_write(VI_CONTROL, 2);
    }
    /* Keep any already-issued refresh work outside the probe. */
    start = refresh_count();
    while ((uint32_t)(refresh_count() - start) < TICKS_FROM_US(2)) {}
    uint32_t observed = refresh_read(RI_REFRESH) & ENABLE;
    if (observed != (automatic ? ENABLE : 0))
        return reject(r, observed, automatic ? ENABLE : 0);
    if (quiet && (refresh_read(VI_CONTROL) != 2 ||
                  refresh_read(VI_H_TOTAL_ADDR) != QUIET_TOTAL ||
                  refresh_read(VI_LEAP) != QUIET_LEAP ||
                  refresh_read(VI_H_START) != 0 ||
                  refresh_read(VI_V_START) != QUIET_V_START ||
                  refresh_read(VI_V_TOTAL_ADDR) != QUIET_V_TOTAL))
        return reject(r, 0, 1);
    return true;
}

bool accu_refresh_window(struct accu_result *r, bool automatic, struct accu_refresh_edge *edge)
{
    return open_window(r, automatic, edge, false, EITHER_EDGE, 0);
}

bool accu_refresh_rising_window(struct accu_result *r, bool automatic, struct accu_refresh_edge *edge)
{
    return open_window(r, automatic, edge, false, RISING_EDGE, 0);
}

bool accu_refresh_rising_window_horizontal(struct accu_result *r, struct accu_refresh_edge *edge, unsigned total)
{
    return open_window(r, false, edge, false, BRACKETED_RISING_EDGE, total);
}

bool accu_refresh_pause(struct accu_result *r)
{
    return accu_refresh_window(r, false, NULL);
}

bool accu_refresh_quiet_pause(struct accu_result *r)
{
    return open_window(r, false, NULL, true, RISING_EDGE, 0);
}

bool accu_refresh_resume(struct accu_result *r)
{
    if (!active || !window_open)
        return reject(r, 0, 1);
    if (quiet_clock || probe_clock) {
        uint32_t control = refresh_read(VI_CONTROL);
        if (control)
            fail(control, 0); /* The assembly must stop VI before scoring. */
    }
    enable();
    uint32_t elapsed = refresh_count() - pause_start;
    window_open = false;
    if (!(refresh_read(RI_REFRESH) & ENABLE))
        fail(0, ENABLE);
    if (elapsed > TICKS_FROM_MS(3))
        fail(elapsed, TICKS_FROM_MS(3));
    return report(r);
}

void accu_refresh_fault(void)
{
    if (active) {
        enable();
        window_open = false;
    }
}

void accu_refresh_cleanup(struct accu_result *r)
{
    if (!active)
        return;
    if (window_open)
        fail(1, 0);
    enable();
    window_open = false;
    /* Finish a fast sweep before restoring the slower inherited period. */
    sweep();
    refresh_write(VI_H_TOTAL_ADDR, saved_total);
    refresh_write(VI_LEAP, saved_leap);
    if (quiet_mode) {
        refresh_write(VI_CONTROL, 0);
        refresh_write(VI_H_START, saved_h_start);
        refresh_write(VI_V_START, saved_v_start);
        refresh_write(VI_V_TOTAL_ADDR, saved_v_total);
        refresh_write(VI_INTR, saved_intr);
        if (refresh_read(VI_H_START) != saved_h_start ||
            refresh_read(VI_V_START) != saved_v_start ||
            refresh_read(VI_V_TOTAL_ADDR) != saved_v_total ||
            refresh_read(VI_INTR) != saved_intr)
            fail(0, 1);
        quiet_mode = false;
    }
    active = false;
    probe_total = 0;
    uint32_t total = refresh_read(VI_H_TOTAL_ADDR), leap = refresh_read(VI_LEAP);
    if (total != saved_total) fail(total, saved_total);
    if (leap != saved_leap) fail(leap, saved_leap);
    if (!(refresh_read(RI_REFRESH) & ENABLE)) fail(0, ENABLE);
    report(r);
}
