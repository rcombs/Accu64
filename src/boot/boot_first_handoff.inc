#include "probe_devices.h"
#include "refresh.h"

__asm__(".include \"src/boot/boot_first_handoff_body.inc\"");

enum {
    BFH_MAGIC = 0x42464831, /* BFH1 */
    BFH_LOCAL = 0xa4000000u, BFH_WRAPPER = BFH_LOCAL + 0x1800,
    BFH_CART = 0xb0001040u, BFH_BYTES = 0xfc0, BFH_SP_WORDS = 0x2000 / 4,
    BFH_ENVELOPES = 4, BFH_SHORT_ARMS = 3,
    BFH_SETUP = 1, BFH_DATA = 2, BFH_CLOCK = 4, BFH_STATE = 8,
    BFH_TIMER = 16, BFH_PI = 32,
};

enum {
#define BOOT_WORD(slot, name, operation, address) BFH_ENTRY_##name = slot,
#include "boot_fields.inc"
#undef BOOT_WORD
};

struct bfh_state {
    uint32_t sp, pi, mi, ri;
};

struct bfh_envelope {
    uint32_t open, first, exit, drain, close, local_end, cart_end;
    uint32_t arm, mismatches, prefix_mismatches;
    struct bfh_state before, after;
};

struct bfh_short {
    uint32_t count[4], arm, compare, cause_before, cause_after;
};

struct bfh_packet {
    uint32_t magic, version, profile, flags, first, compare_saved, pi_entry[4], pi_before[4], pi_after[4];
    struct bfh_envelope envelope[BFH_ENVELOPES];
    struct bfh_short short_run[BFH_SHORT_ARMS];
};

_Static_assert(sizeof(struct bfh_packet) == 456 && sizeof(struct bfh_envelope) == 72 &&
               offsetof(struct bfh_envelope, arm) == 28 && offsetof(struct bfh_short, arm) == 16,
               "BFH1 SP and packet layout");

extern const uint32_t bfh_start[], bfh_start_end[], bfh_worker[], bfh_worker_end[];
extern const uint32_t bfh_exit[], bfh_exit_end[], bfh_tap[], bfh_run[], bfh_run_end[];
extern const uint32_t bfh_short[], bfh_short_end[], bfh_short_slot[], bfh_short_ops[];

static void bfh_install(volatile uint32_t *dest, const uint32_t *start, const uint32_t *end)
{
    const size_t words = ((uintptr_t)end - (uintptr_t)start) / sizeof *start;
    for (size_t i = 0; i < words; ++i)
        dest[i] = start[i];
}

static struct bfh_state bfh_state(void)
{
    return (struct bfh_state){*SP_STATUS, *PI_STATUS, *(volatile uint32_t *)0xa4300008u,
                              *(volatile uint32_t *)0xa4700010u};
}

static bool bfh_ordered(uint32_t a, uint32_t b)
{
    return (int32_t)(b - a) >= 0;
}

static unsigned bfh_score_envelope(const struct bfh_envelope *r)
{
    unsigned bad = 0;
    if (r->mismatches || r->prefix_mismatches || r->local_end != BFH_LOCAL + BFH_BYTES ||
        r->cart_end != BFH_CART - 0x1040 + BFH_BYTES)
        bad |= BFH_DATA;
    if (!bfh_ordered(r->open, r->exit) || !bfh_ordered(r->exit, r->drain) ||
        !bfh_ordered(r->drain, r->close) || r->open == r->exit ||
        ((r->arm & 1) ? r->first != 0 : !bfh_ordered(r->open, r->first) ||
                                                      !bfh_ordered(r->first, r->exit)))
        bad |= BFH_CLOCK;
    if ((r->before.sp & 13) != 1 || r->before.sp != r->after.sp ||
        ((r->before.pi | r->after.pi) & 7) || ((r->before.mi ^ r->after.mi) & 0x37))
        bad |= BFH_STATE;
    return bad;
}

static unsigned bfh_score_short(const struct bfh_short *r, uint32_t compare)
{
    const uint32_t *const t = r->count;
    /* Count and Compare have separate effects. The first return after a
       Count write is zero on this adjacent pair (VR4300 UM §6.3.3).
       The sham and Compare visit keep the current Count epoch. */
    if (r->compare != compare || ((r->cause_before | r->cause_after) & TIMER_IRQ) ||
        !bfh_ordered(t[1], t[2]) || !bfh_ordered(t[2], t[3]) ||
        (r->arm == 0 ? t[1] != 0 || !t[3] : !bfh_ordered(t[0], t[1]) || t[0] == t[1]))
        return BFH_TIMER;
    return 0;
}

static uint32_t bfh_compare_target(uint32_t saved)
{
    return saved == 0x40000000 ? 0x80000000 : 0x40000000;
}

static unsigned bfh_capture(struct bfh_packet *p, struct accu_result *result, unsigned profile)
{
    const volatile uint32_t *const entry = UncachedAddr(accu_boot_entry_words);
    const volatile uint32_t *const pi = (void *)0xa4600014u;
    volatile uint32_t *const sp = (void *)BFH_LOCAL;
    volatile uint32_t *const imem = (void *)BFH_WRAPPER;
    const volatile uint32_t *const cart = (void *)BFH_CART;
    volatile uint32_t *const backup = UncachedAddr((uint32_t *)ACCU_SCRATCH(probe_packet) +
                                        ACCU_probe_packet_BYTES / 4 - BFH_SP_WORDS);
    const bool reverse = profile == ACCU_IPL3_HANDOFF_REVERSE;
    uint32_t prefix[16];

    memset(p, 0, sizeof *p);
    p->magic = BFH_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->first = report.ipl3.first;
    if (accu_refresh_devices_busy() || !accu_probe_claim_rdp_sp_video(result) ||
        !accu_probe_quiet_ntsc_video() || !(*SP_STATUS & 1) || *SP_DMA_BUSY || *SP_DMA_FULL)
        return p->flags = BFH_SETUP;

    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    const uint32_t compare = C0_COMPARE();
    p->compare_saved = compare;
    if (C0_CAUSE() & TIMER_IRQ) {
        C0_WRITE_STATUS(status);
        return p->flags = BFH_SETUP;
    }
    for (unsigned i = 0; i < 4; ++i) {
        p->pi_entry[i] = entry[BFH_ENTRY_pi_dom1_lat + i];
        p->pi_before[i] = pi[i];
        if (p->pi_before[i] != p->pi_entry[i])
            p->flags |= BFH_PI;
    }
    for (unsigned i = 0; i < BFH_SP_WORDS; ++i)
        backup[i] = sp[i];
    bfh_install(imem, bfh_run, bfh_run_end);

    for (unsigned i = 0; i < BFH_ENVELOPES; ++i) {
        struct bfh_envelope *const r = &p->envelope[i];
        r->arm = reverse ? BFH_ENVELOPES - 1 - i : i;
        /* Every visit has to publish the full payload on its own. These
           preparation reads and stores take place before the opening. */
        for (unsigned w = 0; w < BFH_BYTES / 4; ++w)
            sp[0x40 / 4 + w] = ~cart[w];
        bfh_install(sp + 0x40 / 4, bfh_start, bfh_start_end);
        bfh_install(sp + 0x64 / 4, bfh_worker, bfh_worker_end);
        bfh_install(sp + 0x28 / 4, bfh_exit, bfh_exit_end);
        if (r->arm & 2)
            sp[0x2c / 4] = 0; /* Same-slot NOP control for SYNC. */
        sp[0x3c / 4] = (r->arm & 1) ? 0 : *bfh_tap;
        for (unsigned w = 0; w < 10; ++w)
            prefix[w] = bfh_worker[w];
        for (unsigned w = 10; w < 16; ++w)
            prefix[w] = sp[w];
        __asm__ volatile("sync" ::: "memory");
        r->before = bfh_state();
        ((void (*)(void *, uintptr_t))BFH_WRAPPER)(r, BFH_LOCAL);
        r->after = bfh_state();
        for (unsigned w = 0; w < BFH_BYTES / 4; ++w) {
            const uint32_t actual = sp[0x40 / 4 + w];
            r->mismatches += actual != cart[w];
        }
        for (unsigned w = 0; w < 16; ++w)
            r->prefix_mismatches += sp[w] != prefix[w];
        p->flags |= bfh_score_envelope(r);
    }

    bfh_install(sp + 0x3c / 4, bfh_short, bfh_short_end);
    for (unsigned i = 0; i < BFH_SHORT_ARMS; ++i) {
        struct bfh_short *const r = &p->short_run[i];
        r->arm = reverse ? BFH_SHORT_ARMS - 1 - i : i;
        const uint32_t want = r->arm == 1 ? bfh_compare_target(compare) : compare;
        sp[0x3c / 4 + ((uintptr_t)bfh_short_slot - (uintptr_t)bfh_short) / 4] = bfh_short_ops[r->arm];
        __asm__ volatile("sync" ::: "memory");
        r->cause_before = C0_CAUSE();
        ((void (*)(void *, uint32_t))(BFH_LOCAL + 0x3c))(r, want);
        r->cause_after = C0_CAUSE();
        r->compare = C0_COMPARE();
        if (!r->arm)
            write_count(r->count[0] + C0_COUNT());
        if (r->arm == 1)
            C0_WRITE_COMPARE(compare);
        p->flags |= bfh_score_short(r, want);
    }
    for (unsigned i = 0; i < BFH_SP_WORDS; ++i)
        sp[i] = backup[i];
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        p->pi_after[i] = pi[i];
        if (p->pi_after[i] != p->pi_before[i])
            p->flags |= BFH_PI;
    }
    if (C0_CAUSE() & TIMER_IRQ)
        C0_WRITE_COMPARE(compare);
    C0_WRITE_STATUS(status);
    return p->flags;
}
