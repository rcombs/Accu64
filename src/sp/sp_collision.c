#include "probe_devices.h"
#include "scratch_code.h"
#include "word_checks.h"

/* N64brew RSP Interface, DMEM and IMEM. Does an unrelated CPU address
 * replace the RSP's local address or data? Give each participant its own
 * tag. A DMA can still reach the right endpoint after damaging a beat. */
enum {
    ACCU_collide_code_OFFSET = 0,
    ACCU_collide_code_BYTES = 1024,
    ACCU_collide_bus_OFFSET = 0x4000,
    ACCU_collide_bus_BYTES = 2048,
    SLOT = 0x900,
    SOURCE = 0x200,
    OUTPUT = 0x400,
    SAVE = 0xe00,
    OLD = 0x24210080,
    NEW = 0x24210800,
    OTHER = 0x24211000,
    POISON = 0x24212222,
    /* Benign ADDIU r1,r1,imm encodings even if a port tag is fetched. */
    INCREMENT = 0x24210001,
    STORED = 0x5a37,
    TARGET = 55,
    ACTIVE_MASK = SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL,
    FIRST = 61,
    SLOTS = 192
};
ACCU_SCRATCH_CHECK(collide_code, 1024, 32);
ACCU_SCRATCH_CHECK(collide_bus, 2048, 64);
ACCU_SCRATCH_BEFORE(collide_code, collide_bus);
ACCU_SCRATCH_BEFORE(collide_bus, probe_packet);
static volatile uint32_t *const sp = (void *)0xa4040000u, *const pc = (void *)0xa4080000u,
                                *const ram = (void *)0xa4000000u, *const imem = (void *)0xa4001000u;

struct offer {
    volatile uint32_t *launch;
    uint32_t command;
    volatile uint32_t *port;
    uint32_t data, write;
    volatile uint32_t *tap;
    uint32_t delay;
};
struct observation {
    uint32_t before, after, status, data, end;
};
_Static_assert(sizeof(struct offer) == 28 && sizeof(struct observation) == 20, "visitor ABI");
extern const uint32_t sp_collision_worker[];
typedef void (*worker_fn)(void *, const struct offer *, struct observation *);

static struct word_report *begin(struct accu_result *r, unsigned id)
{
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_claim_sp_video(r))
        return NULL;
    struct word_report *p = word_begin(id);
    if (!accu_probe_quiet_ntsc_video()) {
        word_expect(p, 0xffff, 0, 0, 1);
        word_finish(r, p);
        return NULL;
    }
    accu_install_code(ACCU_SCRATCH(collide_code), sp_collision_worker, ACCU_collide_code_BYTES);
    return p;
}
static bool visit(struct word_report *p, unsigned a, struct offer offer, bool dma, unsigned reply)
{
    void *entry = ACCU_SCRATCH(collide_code);
    struct observation obs;
    ((worker_fn)entry)(entry, &offer, &obs);
    /* Running PC is history-dependent. Use STATUS for liveness and
     * the continuation PC after BREAK for the execution endpoint.
     * DMA_BUSY instead brackets the visitor on halted transfers.
     * A CPU SW can queue with both IO_FULL and DMA_BUSY visible.
     * A CPU LW returns after DMA_BUSY drops, even on the other bank. */
    unsigned end = SP_STATUS_HALTED | (dma ? 0 : SP_STATUS_BROKE);
    unsigned posted = SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_IO_BUSY;
    unsigned tap_mask = dma ? UINT32_MAX : ACTIVE_MASK;
    word_mask(p, a, 0, obs.before, dma, tap_mask);
    word_mask(p, a, 1, obs.after, dma && offer.write, tap_mask);
    word_mask(p, a, 2, obs.status, dma ? (offer.write ? posted : SP_STATUS_HALTED) : 0,
              dma ? ACTIVE_MASK | SP_STATUS_IO_BUSY : ACTIVE_MASK);
    word_mask(p, a, 3, obs.data, reply, offer.write ? 0 : UINT32_MAX);
    word_mask(p, a, 4, obs.end, end, ACTIVE_MASK);
    return (obs.end & ACTIVE_MASK) == end;
}

/* The load train uses every nonzero GPR. Preserve them in DMEM
 * outside the CPU and RSP data ranges until the last visit. */
static bool registers(bool load)
{
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE;
    for (unsigned i = 1; i <= 31; i++)
        imem[i - 1] = (load ? 0x8c000000 : 0xac000000) | (i << 16) | (SAVE + 4 * i);
    imem[31] = 0;
    imem[32] = 13;
    *pc = 0;
    sp[4] = SP_WSTATUS_CLEAR_HALT;
    unsigned start = TICKS_READ();
    while ((sp[4] & 3) != 3)
        if (TICKS_READ() - start > 100000)
            return false;
    return true;
}
static void recover(void)
{
    registers(true);
    accu_probe_restore_sp_video();
}

enum stream { LOAD, STORE, FETCH };
static unsigned program(enum stream kind)
{
    unsigned n = 0;
    imem[n++] = 0x24010000; /* addiu r1,zero,0 */
    while (n < FIRST)
        imem[n++] = 0;
    /* Issue one local operation per scalar instruction. Preserve all
     * load replies until the burst is over. A distinct poisoned word
     * for each SW exposes a lost store even if later stores succeed.
     * For IMEM count the increments actually executed. */
    if (kind == LOAD) {
        for (unsigned i = 1; i <= 31; i++)
            imem[n++] = 0x8c000000 | (i << 16) | SOURCE;
        for (unsigned i = 1; i <= 31; i++)
            imem[n++] = 0xac000000 | (i << 16) | (OUTPUT + 4 * (i - 1));
    } else if (kind == STORE) {
        imem[FIRST - 1] = 0x34010000 | STORED; /* ori r1,zero,0x5a37 */
        for (unsigned i = 0; i < SLOTS; i++)
            imem[n++] = 0xac010000 | (OUTPUT + 4 * i);
    } else {
        for (unsigned i = 0; i < SLOTS; i++)
            imem[n++] = INCREMENT; /* addiu r1,r1,1 */
        imem[n++] = 0xac010000 | OUTPUT;
    }
    imem[n++] = 13;
    imem[n] = 0;
    return n * 4;
}
static void resident(struct accu_result *r, enum stream kind)
{
    struct word_report *p = begin(r, 2920 + kind);
    if (!p)
        return;
    bool saved = registers(false);
    word_expect(p, 0xffff, 5, saved, 1);
    if (!saved) {
        word_finish(r, p);
        return;
    }
    accu_on_cleanup(recover);
    unsigned stop = program(kind);
    unsigned previous = 0;
    unsigned words = kind == LOAD ? 31 : kind == STORE ? SLOTS : 1;

    /* Each delay runs LW/SW pairs at disjoint, opposite-bank,
     * disjoint +4 and matching addresses. The last pair is a
     * positive control for actually visiting the active stream. */
    for (unsigned a = 0; a < 32; a++) {
        unsigned op = a % 8, step = a / 8;
        bool write = op & 1, same = op == 7 && kind == LOAD;
        unsigned bank = kind == FETCH ? 1024 : 0;
        if (op == 2 || op == 3)
            bank ^= 1024;
        unsigned slot = SLOT / 4 + (op >= 4);
        for (unsigned i = 0; i < words + 2; i++)
            ram[OUTPUT / 4 - 1 + i] = POISON + i;
        ram[SOURCE / 4] = OLD;
        ram[slot] = imem[slot] = OTHER;
        sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE;
        *pc = 0;

        /* Two early and two late offers straddle slot TARGET.
         * Restore an instruction patched by an earlier CPU visit. */
        bool cross = op >= 6;
        bool early = step < 2;
        unsigned target = kind == LOAD    ? SOURCE / 4
                          : kind == STORE ? OUTPUT / 4 + TARGET
                                          : 1024 + FIRST + TARGET;
        if (kind == FETCH)
            ram[target] = INCREMENT;
        struct offer o = {sp + 4,
                          SP_WSTATUS_CLEAR_HALT,
                          cross ? ram + target : ram + bank + slot,
                          NEW,
                          write,
                          sp + 4,
                          step * (kind == LOAD ? 3 : 17)};
        unsigned reply = kind == FETCH  ? INCREMENT
                         : kind == LOAD ? OLD
                         : early        ? POISON + TARGET + 1
                                        : STORED;
        if (!visit(p, a, o, false, cross ? reply : OTHER))
            break;
        word_expect(p, a, 5, *pc, stop);
        word_expect(p, a, 6, ram[SOURCE / 4], same ? NEW : OLD);
        word_expect(p, a, 7, ram[slot], write && !cross && !bank ? NEW : OTHER);
        word_expect(p, a, 8, imem[slot], write && !cross && bank ? NEW : OTHER);
        word_expect(p, a, 9, ram[OUTPUT / 4 - 1], POISON);
        word_expect(p, a, 10, ram[OUTPUT / 4 + words], POISON + words + 1);
        if (kind == FETCH)
            word_expect(p, a, 11, ram[target], cross && write ? NEW : INCREMENT);

        /* The matching SW must split the loads into two nonempty
         * runs. Moving it later must advance the split on every step.
         * Score each reply, including any return to OLD after NEW. */
        bool transitioned = false;
        unsigned prefix = 0;
        for (unsigned i = 0; i < words; i++) {
            unsigned v = ram[OUTPUT / 4 + i];
            unsigned expected = kind == STORE ? STORED : kind == FETCH ? SLOTS : OLD;
            if (same) {
                if (v == NEW)
                    transitioned = true;
                if (!transitioned)
                    prefix++;
                expected = transitioned ? NEW : OLD;
            }
            if (kind == FETCH && cross && write && early)
                expected = SLOTS - 1 + (NEW & 0xffff);
            if (kind == STORE && cross && write && !early && i == TARGET)
                expected = NEW;
            word_expect(p, a, 32 + i, v, expected);
        }
        if (same) {
            word_expect(p, a, 12, prefix > previous && prefix < 31, 1);
            word_mask(p, a, 13, prefix, 0, 0);
            previous = prefix;
        }
    }
    bool restored = registers(true);
    word_expect(p, 0xffff, 6, restored, 1);
    accu_on_cleanup(accu_probe_restore_sp_video);
    word_finish(r, p);
}
static void loads(struct accu_result *r) { resident(r, LOAD); }
static void stores(struct accu_result *r) { resident(r, STORE); }
static void fetches(struct accu_result *r) { resident(r, FETCH); }

static uint32_t local_tag(unsigned i) { return 0x51a00000 | i; }
static uint32_t bus_tag(unsigned i) { return 0xb4200000 | i; }
static void transfer(struct accu_result *r, unsigned bank, bool out)
{
    struct word_report *p = begin(r, 2923 + bank * 2 + out);
    if (!p)
        return;
    const unsigned start = SOURCE / 4, count = 256, pad = 32;
    volatile uint32_t *local = ram + bank * 1024;
    volatile uint32_t *bus = UncachedAddr(ACCU_SCRATCH(collide_bus));
    uint32_t physical = PhysicalAddr(ACCU_SCRATCH(collide_bus)) + 4 * pad;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(collide_bus), ACCU_collide_bus_BYTES);

    /* One 1 KiB row from local 0x200 to 0x5ff. Each delay tests
     * a disjoint address, the other bank and a word near the end
     * of the live range. Use the other half of each beat on step 2. */
    for (unsigned a = 0; a < 12; a++) {
        bool write = a & 1, opposite = a % 6 == 2 || a % 6 == 3, inside = a % 6 >= 4;
        unsigned slot = (inside ? 0x580 : SLOT) / 4 + a / 6;
        unsigned port = (bank ^ opposite) * 1024 + slot;
        for (unsigned i = 0; i < 1024; i++)
            local[i] = local_tag(i);
        if (!inside)
            ram[port] = OTHER;
        unsigned reply = inside ? (out ? local_tag(slot) : bus_tag(slot - start + pad)) : OTHER;
        for (unsigned i = 0; i < count + 2 * pad; i++)
            bus[i] = bus_tag(i);

        sp[0] = (bank << 12) | SOURCE;
        sp[1] = physical;
        struct offer o = {sp + (out ? 3 : 2), count * 4 - 1, ram + port, NEW, write, sp + 6,
                          (a / 6) * 4};
        if (!visit(p, a, o, true, reply))
            break;

        /* The CPU store is visible locally but cannot supply outgoing
         * data. An incoming row supplies the corresponding LW reply.
         * Check the complete bank, bus payload and both bus guards. */
        word_expect(p, a, 5, sp[0], (bank << 12) + SOURCE + count * 4);
        word_expect(p, a, 6, sp[1], physical + count * 4);
        word_expect(p, a, 7, ram[port], write ? NEW : reply);
        word_expect(p, a, 8, sp[2], 0xff8);
        word_expect(p, a, 9, sp[3], 0xff8);
        word_mask(p, a, 10, sp[4], SP_STATUS_HALTED, ACTIVE_MASK | SP_STATUS_IO_BUSY);
        for (unsigned i = 0; i < 1024; i++) {
            uint32_t v = local_tag(i);
            if (!out && i >= start && i < start + count)
                v = bus_tag(i - start + pad);
            if (!opposite && i == slot)
                v = write ? NEW : reply;
            word_expect(p, a, 32 + i, local[i], v);
        }
        for (unsigned i = pad - 8; i < count + pad + 8; i++) {
            uint32_t v =
                out && i >= pad && i < pad + count ? local_tag(i - pad + start) : bus_tag(i);
            word_expect(p, a, 1100 + i, bus[i], v);
        }
    }
    word_finish(r, p);
}
static void into_dmem(struct accu_result *r) { transfer(r, 0, false); }
static void from_dmem(struct accu_result *r) { transfer(r, 0, true); }
static void into_imem(struct accu_result *r) { transfer(r, 1, false); }
static void from_imem(struct accu_result *r) { transfer(r, 1, true); }

#define ROW(id, label, fn)                                                                         \
    {id, "sp.collision." label, fn, .flags = ACCU_TEST_QUIET, .emit = word_emit}
ACCU_TEST_TABLE(accu_sp_collision_tests) = {
    ROW(2920, "rsp-load", loads),          ROW(2921, "rsp-store", stores),
    ROW(2922, "rsp-fetch", fetches),       ROW(2923, "dma-into-dmem", into_dmem),
    ROW(2924, "dma-from-dmem", from_dmem), ROW(2925, "dma-into-imem", into_imem),
    ROW(2926, "dma-from-imem", from_imem), {0}};
