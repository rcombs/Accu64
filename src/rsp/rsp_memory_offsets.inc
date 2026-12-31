/* Does the vector address generator sign-extend the seven encoded offset bits
 * before applying the opcode's scale? An unsigned decoder lands 128*scale
 * bytes away, still inside DMEM after wrapping. Byte routing alone with an
 * immediate of zero cannot distinguish it.
 *
 * SGI RSP Programmer's Guide v1.1, chapter 3, pp.48-55, defines the address
 * fields and item-size scaling. Rasky's RSP Vector Instructions, Loads and
 * stores, records signed offsets and the hardware routing used above:
 * https://emudev.org/2020/03/28/RSP#loads-and-stores
 * No timing assumption is scored. Three independent instructions drain the
 * transfer before readback, as in the existing vector-memory matrix. */
#include "probe_capture.h"

enum { OFFSET_LOAD_ID = 2132, OFFSET_STORE_ID = 2133, OFFSET_ARMS = 12 * 5 };
static const int8_t memory_offsets[] = {-64, -1, 0, 1, 63};
static const uint8_t memory_scales[] = {1, 2, 4, 8, 16, 16, 8, 8, 16, 16, 16, 16};

struct rsp_offset_sample {
    uint32_t instruction, base, address, unsigned_address, done;
    uint32_t mismatches, first_word, actual, expected, reserved;
    uint32_t dmem[1024];
};
struct rsp_offset_report {
    uint32_t magic, version, id, store, count, stride, arms, words;
    struct semantic_log log;
    struct rsp_offset_sample sample[OFFSET_ARMS];
};
_Static_assert(sizeof(struct rsp_offset_sample) == 4136 &&
               offsetof(struct rsp_offset_report, sample) == 96 &&
               sizeof(struct rsp_offset_report) <= ACCU_probe_packet_BYTES,
               "Signed-offset capture fits the shared packet");

/* Explicit big-endian packing also lets native scorer replays consume the
 * exact original-console words without depending on host byte order. */
static uint32_t offset_expected_word(unsigned word)
{
    const uint8_t *p = memory + word * 4;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void offset_grade(struct semantic_log *l, unsigned arm, struct rsp_offset_sample *s)
{
    semantic_check(l, arm, 0, s->done, 1);
    s->first_word = UINT32_MAX;
    s->mismatches = 0;
    for (unsigned word = 0; word < 1024; ++word) {
        uint32_t expected = offset_expected_word(word);
        if (s->dmem[word] != expected) {
            if (!s->mismatches) {
                s->first_word = word;
                s->actual = s->dmem[word];
                s->expected = expected;
            }
            ++s->mismatches;
        }
        semantic_check(l, arm, 4 + word, s->dmem[word], expected);
    }
}

static void signed_offsets(struct accu_result *r, bool store)
{
    struct rsp_offset_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    memset(report, 0, offsetof(struct rsp_offset_report, sample));
    report->magic = 0x52564f31; /* RVO1 */
    report->version = 1;
    report->id = store ? OFFSET_STORE_ID : OFFSET_LOAD_ID;
    report->store = store;
    report->stride = sizeof report->sample[0];
    report->arms = OFFSET_ARMS;
    report->words = 1024;
    struct semantic_log *const l = &report->log;
    semantic_reset(l, report->id);
    if (!rsp_semantic_begin(r))
        return;

    for (unsigned kind = 0; kind < 12; ++kind)
        for (unsigned off = 0; off < 5; ++off) {
            const unsigned arm = report->count++;
            struct rsp_offset_sample *const s = &report->sample[arm];
            memset(s, 0, offsetof(struct rsp_offset_sample, dmem));
            /* Negative minimums underflow DMEM; +1 overflows it. The high-base
             * cases also prove that irrelevant GPR upper bits are ignored. */
            s->base = off & 1 ? 0xdead0fffu : 7;
            const unsigned element = off & 1 ? 2 : 0;
            const unsigned vt = off & 1 ? 31 : 7;
            const int offset = memory_offsets[off];
            s->address = (s->base + (uint32_t)(offset * memory_scales[kind])) & 4095;
            s->unsigned_address = (s->base + (offset & 127) * memory_scales[kind]) & 4095;
            s->instruction = RSP_MEM(store, kind, vt, 1, element, offset);

            /* Unlike the older byte-routing fixture, this pattern distinguishes
             * addresses separated by every possible sign-error distance,
             * including 2048 bytes for the quad/transpose forms. */
            for (unsigned i = 0; i < 4096; ++i)
                memory[i] = (i ^ (i >> 8)) + 0x39;
            for (unsigned v = 0; v < 32; ++v)
                for (unsigned b = 0; b < 16; ++b)
                    vectors[v][b] = 0x80 + v * 19 + b * 13;
            memcpy(memory + 0x800, vectors, sizeof vectors);
            rsp_semantic_write(0, memory, 4096);

            unsigned n = 0;
            rsp_code[n++] = SEM_I(13, 0, 1, 0x800);
            for (unsigned v = 0; v < 32; ++v)
                rsp_code[n++] = RSP_MEM(0, 4, v, 1, 0, v);
            rsp_code[n++] = SEM_I(15, 0, 1, s->base >> 16);
            rsp_code[n++] = SEM_I(13, 1, 1, s->base & 0xffff);
            rsp_code[n++] = s->instruction;
            rsp_code[n++] = 0;
            rsp_code[n++] = 0;
            rsp_code[n++] = 0;
            rsp_code[n++] = SEM_I(13, 0, 1, 0x400);
            for (unsigned v = 0; v < 32; ++v)
                rsp_code[n++] = RSP_MEM(1, 4, v, 1, 0, v);

            /* The oracle starts at the independently calculated signed address.
             * The saved full image includes every vector and DMEM guard. */
            if (store)
                store_model(kind, vt, element, s->address);
            else
                load_model(kind, vt, element, s->address);
            memcpy(memory + 0x400, vectors, sizeof vectors);
            s->done = rsp_semantic_run(n);
            rsp_semantic_read(0, s->dmem, sizeof s->dmem);
            offset_grade(l, arm, s);
            if (!s->done)
                goto finish;
        }
finish:
    semantic_check(l, OFFSET_ARMS, 1, report->count, OFFSET_ARMS);
    rsp_semantic_end();
    semantic_finish(r, l);
    accu_probe_capture(report->id, report, offsetof(struct rsp_offset_report, sample) +
                       report->count * sizeof report->sample[0]);
}

static void offset_loads(struct accu_result *r) { signed_offsets(r, false); }
static void offset_stores(struct accu_result *r) { signed_offsets(r, true); }

void accu_rsp_offset_emit(unsigned id, const struct accu_result *r, struct text_chunk *c,
                          accu_text_line emit)
{
    if (r->kind == ACCU_SKIPPED || r->kind == ACCU_PENDING)
        return;
    size_t bytes = 0;
    const struct rsp_offset_report *p = accu_probe_data(id, &bytes);
    if (!p) {
        const struct accu_saved_trace *saved = accu_saved_trace_latest(id, true);
        if (saved) { p = (const void *)saved->data; bytes = saved->bytes; }
    }
    if (!p || bytes < offsetof(struct rsp_offset_report, sample) || p->magic != 0x52564f31 ||
        p->version != 1 || p->id != id || p->count > OFFSET_ARMS ||
        bytes != offsetof(struct rsp_offset_report, sample) + p->count * sizeof p->sample[0]) {
        emit(c, "ACCU64/1 RSP_OFFSETS_UNAVAILABLE %u\n", id);
        return;
    }
    semantic_emit(id, &p->log, c, emit);
    for (unsigned arm = 0; arm < p->count; ++arm) {
        const struct rsp_offset_sample *s = &p->sample[arm];
        emit(c, "ACCU64/1 RSP_OFFSET %u %u op=%08x base=%08x signed=%03x unsigned=%03x"
                " done=%u mismatches=%u word=%08x actual=%08x expected=%08x\n",
             id, arm, s->instruction, s->base, s->address, s->unsigned_address,
             s->done, s->mismatches, s->first_word, s->actual, s->expected);
    }
}
