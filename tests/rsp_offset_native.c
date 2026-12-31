/* Native execution adapter for the actual ROM builder and scorer. Only the
 * decoded RSP effective-address rule is changed by the unsigned mutant.
 * Byte routing reuses the already qualified production models. */
#include "accu64.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#undef ACCU_TEST_TABLE
#define ACCU_TEST_TABLE(name) const struct accu_test name[]
#define ACCU64_RDRAM_FIXTURES_H
#define ACCU_SCRATCH_BYTES 0x100000
#define ACCU_SCRATCH_BASE 0x801a0000
_Alignas(16) uint8_t accu_scratch[ACCU_SCRATCH_BYTES];
enum { ACCU_semantic_rsp_code_OFFSET = 0x2000, ACCU_semantic_rsp_code_BYTES = 0x400,
       ACCU_probe_packet_OFFSET = 0xc0000, ACCU_probe_packet_BYTES = 0x40000 };
#define ACCU_SCRATCH(slot) (accu_scratch + ACCU_##slot##_OFFSET)
#define ACCU_SCRATCH_ARRAY(slot, type) (*(type (*)[ACCU_##slot##_BYTES / sizeof(type)])ACCU_SCRATCH(slot))
#define ACCU_SCRATCH_CHECK(slot, bytes, align) _Static_assert(ACCU_##slot##_BYTES == (bytes), "scratch size")
#define ACCU_SCRATCH_BEFORE(a, b) _Static_assert(ACCU_##a##_OFFSET + ACCU_##a##_BYTES <= ACCU_##b##_OFFSET, "scratch overlap")
#include "rsp/rsp_memory_semantics.c"

static uint8_t hw_memory[4096], hw_vectors[32][16];
static uint32_t hw_words[1024];
volatile uint32_t *const semantic_dmem = hw_words;
static bool unsigned_offset;
static bool stopped;
static unsigned runs, begins, ends;
static uint8_t *hardware;
static const void *capture;
static size_t capture_bytes;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

bool rsp_semantic_begin(struct accu_result *r) { (void)r; ++begins; return true; }
void rsp_semantic_end(void) { ++ends; }
void rsp_semantic_write(unsigned a, const void *p, unsigned n)
{
    assert(a + n <= 4096);
    memcpy(hw_memory + a, p, n);
}
void rsp_semantic_read(unsigned a, void *p, unsigned n)
{
    assert(a == 0 && n == sizeof hw_words);
    memcpy(p, hw_words, n);
}

static void execute(unsigned words, bool mutant)
{
    uint32_t regs[32] = {0};
    for (unsigned i = 0; i < words; ++i) {
        const uint32_t op = rsp_code[i], fn = op >> 26;
        const unsigned base = op >> 21 & 31, rt = op >> 16 & 31;
        if (!op)
            continue;
        if (fn == 13)
            regs[rt] = regs[base] | (op & 0xffff);
        else if (fn == 15)
            regs[rt] = (op & 0xffff) << 16;
        else {
            assert(fn == 0x32 || fn == 0x3a);
            const unsigned kind = op >> 11 & 31, e = op >> 7 & 15;
            const unsigned encoded = op & 127;
            int displacement = (int)encoded;
            if (!mutant && (encoded & 64))
                displacement -= 128;
            /* An independent decode table: bv/sv/lv/dv, quad/rest,
             * packed, unsigned-packed, half/fraction/word/transpose. */
            const unsigned scale = kind <= 3 ? 1u << kind : kind == 6 || kind == 7 ? 8 : 16;
            const uint32_t address = regs[base] + displacement * scale;
            if (fn == 0x3a)
                store_model(kind, rt, e, address);
            else
                load_model(kind, rt, e, address);
        }
        regs[0] = 0;
    }
}

bool rsp_semantic_run(unsigned words)
{
    uint8_t expected_memory[4096], expected_vectors[32][16];
    memcpy(expected_memory, memory, sizeof memory);
    memcpy(expected_vectors, vectors, sizeof vectors);
    for (unsigned phase = 0; phase < (unsigned_offset && hardware ? 2u : 1u); ++phase) {
        memcpy(memory, hw_memory, sizeof memory);
        memcpy(vectors, hw_vectors, sizeof vectors);
        execute(words, unsigned_offset && (!hardware || phase == 1));
        for (unsigned i = 0; i < 1024; ++i)
            hw_words[i] = be32(memory + 4 * i);
        if (hardware && !phase) {
            const uint8_t *sample = hardware + 96 + runs * sizeof(struct rsp_offset_sample);
            assert(be32(sample + 16) == 1);
            for (unsigned i = 0; i < 1024; ++i)
                assert(hw_words[i] == be32(sample + 40 + 4 * i));
        }
    }
    memcpy(memory, expected_memory, sizeof memory);
    memcpy(vectors, expected_vectors, sizeof vectors);
    ++runs;
    return !stopped || runs != 3;
}

void semantic_reset(struct semantic_log *l, unsigned id) { *l = (struct semantic_log){.id = id}; }
void semantic_check(struct semantic_log *l, unsigned arm, unsigned field, uint64_t a, uint64_t e)
{
    ++l->checks;
    if (a == e) return;
    if (!l->failures) { l->arm = arm; l->field = field; l->actual = a; l->expected = e; }
    ++l->failures;
}
void semantic_finish(struct accu_result *r, struct semantic_log *l)
{
    r->kind = l->failures ? ACCU_DIFFERENT : ACCU_EQUAL;
    r->value = l->failures;
}
void semantic_emit(unsigned id, const struct semantic_log *l, struct text_chunk *c, accu_text_line line)
{ (void)id; (void)l; (void)c; (void)line; }
void accu_probe_capture(unsigned id, const void *p, size_t n) { (void)id; capture = p; capture_bytes = n; }
const void *accu_probe_data(unsigned id, size_t *n) { (void)id; *n = capture_bytes; return capture; }
const struct accu_saved_trace *accu_saved_trace_latest(unsigned id, bool raw)
{ (void)id; (void)raw; return NULL; }

int main(int argc, char **argv)
{
    assert(argc == 3 || argc == 4);
    const bool store = !strcmp(argv[1], "store");
    unsigned_offset = !strcmp(argv[2], "unsigned");
    stopped = !strcmp(argv[2], "timeout");
    if (argc == 4) {
        FILE *f = fopen(argv[3], "rb");
        assert(f);
        hardware = malloc(sizeof(struct rsp_offset_report));
        assert(hardware && fread(hardware, 1, sizeof(struct rsp_offset_report), f) == sizeof(struct rsp_offset_report));
        assert(fgetc(f) == EOF);
        fclose(f);
        assert(be32(hardware) == 0x52564f31 && be32(hardware + 8) == (store ? 2133u : 2132u));
        assert(be32(hardware + 16) == OFFSET_ARMS && be32(hardware + 20) == sizeof(struct rsp_offset_sample));
    }
    struct accu_result result = {0};
    signed_offsets(&result, store);
    const struct rsp_offset_report *p = capture;
    assert(begins == 1 && ends == 1 && runs == (stopped ? 3u : OFFSET_ARMS));
    assert(capture_bytes == 96 + runs * sizeof p->sample[0]);
    printf("{\"kind\":%u,\"failures\":%u,\"checks\":%u,\"arms\":%u,\"samples\":[",
           result.kind, result.value, p->log.checks, p->count);
    for (unsigned i = 0; i < p->count; ++i) {
        const struct rsp_offset_sample *s = &p->sample[i];
        printf("%s[%u,%u,%u,%u,%u]", i ? "," : "", s->instruction, s->base,
               s->address, s->unsigned_address, s->mismatches);
    }
    puts("]}");
    free(hardware);
}
