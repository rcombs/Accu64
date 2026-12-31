#include "rsp_semantic.h"
#include "rsp_memory_layout.h"
#include <string.h>

enum { FIRST = 2100, STORE_FIRST = 2120, ROWS = 32 };
static struct semantic_log logs[ROWS];
#define memory ACCU_SCRATCH_ARRAY(rsp_memory_image, uint8_t)
#define vectors (*(uint8_t (*)[32][16])ACCU_SCRATCH(rsp_memory_vectors))
ACCU_SCRATCH_CHECK(rsp_memory_image, 4096, 16);
ACCU_SCRATCH_CHECK(rsp_memory_vectors, 512, 16);
ACCU_SCRATCH_BEFORE(semantic_rsp_code, rsp_memory_image);
ACCU_SCRATCH_BEFORE(rsp_memory_image, rsp_memory_vectors);
ACCU_SCRATCH_BEFORE(rsp_memory_vectors, probe_packet);
static uint16_t lane(unsigned v, unsigned n)
{
    return (uint16_t)vectors[v][n * 2] << 8 | vectors[v][n * 2 + 1];
}

static uint8_t get(unsigned a) { return memory[a & 4095]; }
static void set(unsigned a, uint8_t v) { memory[a & 4095] = v; }

/* Model byte routing directly. Loads preserve bytes outside their footprint;
   stores rotate their element selection. Transpose uses a bank of eight VRs. */
static void load_model(unsigned kind, unsigned vt, unsigned e, unsigned address)
{
    if (kind <= 4) {
        unsigned count = kind == 4 ? 16 - (address & 15) : 1u << kind;
        if (count > 16 - e)
            count = 16 - e;
        for (unsigned i = 0; i < count; ++i)
            vectors[vt][e + i] = get(address + i);
    } else if (kind == 5) {
        int count = (int)(address & 15) - (int)e;

        for (int i = 0; i < count; ++i)
            vectors[vt][16 - count + i] = get((address & ~15u) + i);
    } else if (kind >= 6 && kind <= 9) {
        uint8_t temp[16];
        unsigned base = address & ~7u, shift = kind == 6 ? 8 : 7;
        for (unsigned i = 0; i < 8; ++i) {
            unsigned offset = kind == 8 ? i * 2 : kind == 9 ? (i & 3) * 4 + (i >= 4 ? 8 : 0) : i;
            uint16_t value = (unsigned)get(base + (((address & 7) - e + offset) & 15)) << shift;
            temp[i * 2] = value >> 8;
            temp[i * 2 + 1] = value;
        }

        if (kind == 9) {
            for (unsigned i = e; i < e + 8 && i < 16; ++i)
                vectors[vt][i] = temp[i];
        } else
            memcpy(vectors[vt], temp, 16);
    } else if (kind == 11) {
        unsigned base = address & ~7u, start = (e + (address & 8)) & 15;
        for (unsigned i = 0; i < 8; ++i) {
            unsigned v = (vt & ~7u) | (((e >> 1) + i) & 7);
            vectors[v][i * 2] = get(base + ((start + 2 * i) & 15));
            vectors[v][i * 2 + 1] = get(base + ((start + 2 * i + 1) & 15));
        }
    }
    /* LWV is an opcode no-op on the referenced hardware, unlike SWV. */
}

/* Model the bytes touched by the store, including wrapping in DMEM. Unselected
 * bytes must retain their original pattern. */
static void store_model(unsigned kind, unsigned vt, unsigned e, unsigned address)
{
    if (kind <= 4) {
        unsigned count = kind == 4 ? 16 - (address & 15) : 1u << kind;
        for (unsigned i = 0; i < count; ++i)
            set(address + i, vectors[vt][(e + i) & 15]);
    } else if (kind == 5) {
        unsigned count = address & 15;
        for (unsigned i = 0; i < count; ++i)
            set((address & ~15u) + i, vectors[vt][(e + i + 16 - count) & 15]);
    } else if (kind == 6 || kind == 7) {
        for (unsigned i = 0; i < 8; ++i) {
            unsigned k = (e + i) & 15, n = k & 7;
            set(address + i, (k < 8) == (kind == 6) ? lane(vt, n) >> 8 : lane(vt, n) >> 7);
        }
    } else if (kind == 8) {
        for (unsigned i = 0; i < 8; ++i) {
            unsigned k = (e + 2 * i) & 15;
            set((address & ~7u) + (((address & 7) + i * 2) & 15),
                ((unsigned)vectors[vt][k] << 1) | (k == 15 ? 0 : vectors[vt][k + 1] >> 7));
        }
    } else if (kind == 9) {
        static const int8_t starts[16] = {0, 6, -1, -1, 1, 7, -1, -1, 4, -1, -1, 3, 5, -1, -1, 0};
        int first = starts[e];

        for (unsigned i = 0; i < 4; ++i) {
            unsigned n = first < 0 ? 0 : ((first & 4) | ((first + i) & 3));
            set((address & ~7u) + (((address & 7) + i * 4) & 15), first < 0 ? 0 : lane(vt, n) >> 7);
        }
    } else if (kind == 10) {
        for (unsigned i = 0; i < 16; ++i)
            set((address & ~7u) + (((address & 7) + i) & 15), vectors[vt][(e + i) & 15]);
    } else {
        unsigned element = 16 - (e & ~1u), base = (address & 7) - (e & ~1u);

        for (unsigned i = 0; i < 8; ++i)
            for (unsigned b = 0; b < 2; ++b)
                set((address & ~7u) + ((base + i * 2 + b) & 15),
                    vectors[(vt & ~7u) + i][(element + i * 2 + b) & 15]);
    }
}

/* Execute one vector transfer against a byte pattern both inside DMEM
 * and at its 4 KiB wrap. The CPU model applies the same element selection
 * and address to a private copy. Spilling all 32 vectors into the image
 * lets one full DMEM comparison catch changes to unrelated lanes or bytes. */
static void test(struct accu_result *r, unsigned kind, bool store)
{
    unsigned row = kind + (store ? 20 : 0);
    struct semantic_log *l = &logs[row];
    semantic_reset(l, FIRST + (row));
    if (!rsp_semantic_begin(r))
        return;
    const unsigned alignments[] = {0, 1, 7, 8, 15};
    unsigned arm = 0;

    for (unsigned edge = 0; edge < 2; ++edge)
        for (unsigned a = 0; a < (kind == 11 ? 5 : 16); ++a)
            for (unsigned e = 0; e < 16; ++e)
                for (unsigned seed = 0; seed < (store && kind == 8 ? 2 : 1); ++seed)
                    for (unsigned variant = 0; variant < (kind == 11 ? 32 : 1); ++variant, ++arm) {
                        unsigned align = kind == 11 ? alignments[a] : a;
                        unsigned address = (edge ? 0xff0 : 0x100) + align;
                        unsigned vt = kind == 11 ? variant : (a + e * 3) & 31;
                        for (unsigned i = 0; i < 4096; ++i)
                            memory[i] = (i * 37u) ^ (i >> 3) ^ 0x5a;
                        for (unsigned v = 0; v < 32; ++v)
                            for (unsigned b = 0; b < 16; ++b)
                                vectors[v][b] = 0x80 + v * 19 + b * 13;
                        if (store && kind == 8)
                            for (unsigned v = 0; v < 32; ++v) {
                                /* SHV's byte after element 15 is zero. Toggle
                                   every byte-0 high bit to distinguish a wrap;
                                   byte 14 supplies a positive non-wrap control. */
                                vectors[v][0] = (vectors[v][0] & 127) | (seed << 7);
                                vectors[v][14] |= 0x80;
                            }
                        memcpy(memory + 0x800, vectors, sizeof vectors);
                        rsp_semantic_write(0, memory, 4096);
                        unsigned n = 0;
                        rsp_code[n++] = SEM_I(13, 0, 1, 0x800);
                        for (unsigned v = 0; v < 32; ++v)
                            rsp_code[n++] = RSP_MEM(0, 4, v, 1, 0, v);
                        rsp_code[n++] = SEM_I(13, 0, 1, address);
                        rsp_code[n++] = RSP_MEM(store, kind, vt, 1, e, 0);
                        rsp_code[n++] = 0;
                        rsp_code[n++] = 0;
                        rsp_code[n++] = 0;
                        rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
                        for (unsigned v = 0; v < 32; ++v)
                            rsp_code[n++] = RSP_MEM(1, 4, v, 1, 0, v);
                        if (store)
                            store_model(kind, vt, e, address);
                        else
                            load_model(kind, vt, e, address);
                        memcpy(memory + 0x400, vectors, sizeof vectors);
                        bool done = rsp_semantic_run(n);
                        semantic_check(l, arm, 0, done, 1);
                        if (!done) {
                            semantic_finish(r, l);
                            return;
                        }
                        /* Includes the complete vector file, prefix/suffix guards,
                           both sides of a DMEM wrap and untouched input storage. */
                        const uint32_t *expected = (const void *)memory;
                        for (unsigned i = 0; i < 1024; ++i)
                            semantic_check(l, arm, 4 + i, semantic_dmem[i], expected[i]);
                    }
    rsp_semantic_end();
    semantic_finish(r, l);
}

#include "rsp_memory_offsets.inc"

void accu_rsp_memory_semantic_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                                   accu_text_line emit)
{
    if (r->kind != ACCU_SKIPPED && r->kind != ACCU_PENDING && id >= FIRST && id < FIRST + ROWS)
        semantic_emit(id, &logs[id - FIRST], c, emit);
}

#define OPS(X)                                                                                     \
    X(0, bv)                                                                                       \
    X(1, sv)                                                                                       \
    X(2, lv)                                                                                       \
    X(3, dv)                                                                                       \
    X(4, qv)                                                                                       \
    X(5, rv)                                                                                       \
    X(6, pv)                                                                                       \
    X(7, uv)                                                                                       \
    X(8, hv)                                                                                       \
    X(9, fv)                                                                                       \
    X(10, wv)                                                                                      \
    X(11, tv)
#define WRAP(kind, name)                                                                           \
    static void l##name(struct accu_result *r) { test(r, kind, false); }                           \
    static void s##name(struct accu_result *r) { test(r, kind, true); }
OPS(WRAP)
#define LOAD(kind, name)                                                                           \
    {FIRST + kind, "rsp.memory.l" #name, l##name, .emit = accu_rsp_memory_semantic_emit, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
#define STORE(kind, name)                                                                          \
    {STORE_FIRST + kind, "rsp.memory.s" #name, s##name, .emit = accu_rsp_memory_semantic_emit, .flags = ACCU_TEST_QUIET | ACCU_TEST_SLOW},
ACCU_TEST_TABLE(accu_rsp_memory_semantic_tests) = {
    OPS(LOAD) OPS(STORE)
    {2132, "rsp.memory.load-signed-offsets", offset_loads,
     .emit = accu_rsp_offset_emit, .flags = ACCU_TEST_QUIET},
    {2133, "rsp.memory.store-signed-offsets", offset_stores,
     .emit = accu_rsp_offset_emit, .flags = ACCU_TEST_QUIET},
    {0},
};
