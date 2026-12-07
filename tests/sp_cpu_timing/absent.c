#include <libdragon.h>
#include <stdint.h>
#include <usb.h>

enum {
    VISITS = 4, GROUPS = 120,
#ifdef ABSENT_SPACING
    MAGIC = 0x53414c32, ARMS = 4, LOAD = 1, SPACED = 2,
#else
    MAGIC = 0x53414c31, ARMS = 2,
#endif
    CODE = 0xa00, CANARY = 0x3b0804, ABSENT = CANARY + 0x800000,
    REFRESH_ENABLE = 1 << 17, BAD_SETUP = 1, BAD_STATE = 2, BAD_DATA = 4,
    ZERO_REGISTER = 0x00005021,
};
#define GUARD UINT32_C(0x23b7ca85)

extern const uint32_t absent_start[], absent_end[], absent_load_slot[];
#ifdef ABSENT_SPACING
extern const uint32_t absent_spaced[];
#endif
extern char __bss_end[];
static volatile uint32_t *const dmem = (void *)0xa4000000;
static volatile uint32_t *const installed = (void *)(0xa0000000u | CANARY);
static volatile const uint32_t *const sp = (void *)0xa4040000, *const pc = (void *)0xa4080000;
static volatile const uint32_t *const mi = (void *)0xa4300000, *const ri = (void *)0xa4700000;
static volatile const uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const ai = (void *)0xa4500000;
static volatile const uint32_t *const si = (void *)0xa4800018, *const pi = (void *)0xa4600010;
static const uint32_t canary[] = {0x35cb821e, 0xac721b3d, 0xf5836107};

struct timing { uint32_t start, returned, synced, value; };
extern void sp_cpu_measure_issuer(uintptr_t target, uint32_t groups, uintptr_t data, struct timing *out);

struct state {
    uint32_t sp, pc, full, busy, mi, dpc, ri_mode, ri_select, ri_refresh;
#ifdef ABSENT_SPACING
    uint32_t mi_init;
#endif
};
struct trial {
    struct timing time;
    struct state before, after;
    uint32_t canary_before[3], canary_after[3], code_errors;
};
static _Alignas(16) struct {
    uint32_t magic, version, ready, failed, tv, ram, completed, mi_version, installed, absent, words, slots;
    struct trial trial[VISITS][ARMS];
} report;
#ifdef ABSENT_SPACING
_Static_assert(sizeof report == 2032, "Absent CPU load spacing report");
#else
_Static_assert(sizeof report == 976, "Absent CPU load report");
#endif

static void fence(void) { __asm__ volatile("sync" ::: "memory"); }

static struct state state(void)
{
    return (struct state){sp[4], *pc, sp[5], sp[6], mi[2], dp[3], ri[0], ri[3], ri[4],
#ifdef ABSENT_SPACING
                          mi[0],
#endif
    };
}

static bool idle(struct state s)
{
    return (s.sp & 0xdu) == 1 && !s.full && !s.busy && !(s.mi & 0x21) &&
           !(s.dpc & 0x742) && s.ri_refresh & REFRESH_ENABLE;
}

static uint32_t opcode(const uint32_t *body, unsigned word, bool load)
{
    return !load && word == report.slots ? ZERO_REGISTER : body[word];
}

static void measure(struct trial *t, const uint32_t *body, bool load)
{
    volatile uint32_t *const code = dmem + CODE / 4;
    code[-1] = code[report.words] = GUARD;
    for (unsigned i = 0; i < report.words; ++i)
        code[i] = opcode(body, i, load);
    fence();
    for (unsigned i = 0; i < 3; ++i)
        t->canary_before[i] = installed[(int)i - 1];
    t->before = state();
    if (!idle(t->before)) {
        report.failed |= BAD_STATE;
        return;
    }
    sp_cpu_measure_issuer((uintptr_t)code, GROUPS, 0xa0000000u | ABSENT, &t->time);
    t->after = state();
    if (!idle(t->after) || t->after.pc != t->before.pc ||
        t->after.ri_mode != t->before.ri_mode || t->after.ri_select != t->before.ri_select)
        report.failed |= BAD_STATE;
#ifdef ABSENT_SPACING
    if (t->after.mi_init != t->before.mi_init)
        report.failed |= BAD_STATE;
#endif
    for (unsigned i = 0; i < 3; ++i) {
        t->canary_after[i] = installed[(int)i - 1];
        if (t->canary_before[i] != canary[i] || t->canary_after[i] != canary[i])
            report.failed |= BAD_DATA;
    }
    t->code_errors = code[-1] != GUARD || code[report.words] != GUARD;
    for (unsigned i = 0; i < report.words; ++i)
        t->code_errors += code[i] != opcode(body, i, load);
    if (t->code_errors)
        report.failed |= BAD_DATA;
    ++report.completed;
}

int main(void)
{
    report.magic = MAGIC;
    report.version = 1;
    report.tv = get_tv_type();
    report.ram = get_memory_size();
    report.mi_version = mi[1];
    report.installed = CANARY;
    report.absent = ABSENT;
    report.words = absent_end - absent_start;
    report.slots = absent_load_slot - absent_start;
    disable_interrupts();
    if (report.tv != TV_NTSC || report.ram != 8 * 1024 * 1024 || report.mi_version != 0x02020102u ||
        PhysicalAddr(__bss_end) >= CANARY - 16 || (vi[0] & 3) || (ai[2] & 1) || ai[1] ||
        (ai[3] & 0x80000000u) || ((*pi | *si) & 3) || !idle(state())) {
        report.failed = BAD_SETUP;
    } else {
        uint32_t saved[3];
        for (unsigned i = 0; i < 3; ++i) {
            saved[i] = installed[(int)i - 1];
            installed[(int)i - 1] = canary[i];
        }
        fence();
        for (unsigned visit = 0; visit < VISITS && !report.failed; ++visit) {
            for (unsigned i = 0; i < ARMS && !report.failed; ++i) {
#ifdef ABSENT_SPACING
                /* Reverse both pair order and the order within each pair. */
                unsigned arm = i ^ visit;
                const uint32_t *body = arm & SPACED ? absent_spaced : absent_start;
                measure(&report.trial[visit][arm], body, arm & LOAD);
#else
                unsigned arm = i ^ (visit & 1);
                measure(&report.trial[visit][arm], absent_start, arm != 0);
#endif
            }
        }
        for (unsigned i = 0; i < 3; ++i)
            installed[(int)i - 1] = saved[i];
        fence();
    }
    enable_interrupts();
    data_cache_hit_writeback(&report, sizeof report);
    report.ready = 1;
    data_cache_hit_writeback(&report, 16);
    if (usb_initialize())
        usb_write(DATATYPE_RAWBINARY, &report, sizeof report);
    for (;;) {}
}
