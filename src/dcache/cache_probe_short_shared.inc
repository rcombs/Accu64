enum {
    MAGIC = 0x43565331,
    LINE = 116, AUDIO_LINE = 104,
    VI_REGS = 14, VI_MODE = 0x13016, H_VISIBLE = 0x006c02ec,
    PCM_BYTES = 512, PCM_GUARD = 16, DACRATE = 1520,
    VISITS = 2, REGIONS = 2, VICTIMS = 2,
    BAD_VIDEO = 1, BAD_AUDIO = 2, BAD_DEVICE = 4, BAD_DATA = 8, BAD_TIMING = 16,
};
enum { AI_ADDR, AI_LEN, AI_CONTROL, AI_STATUS, AI_RATE, AI_BITRATE };
enum { SP, DP, PI, SI, DEVICES };
#define BUSY UINT32_C(0x40000000)
#define FULL UINT32_C(0x80000000)
#define MI_AI UINT32_C(4)
#define GUARD UINT32_C(0x2784b6d1)
#define OLD_WORD UINT32_C(0x76438be0)
#define pcm_buffer ACCU_SCRATCH_ARRAY(cache_probe_pcm, uint32_t)
#define scan_buffer ACCU_SCRATCH_ARRAY(cache_probe_scan, uint16_t)
#define executable ACCU_SCRATCH_ARRAY(cache_probe_code, uint8_t)

static const unsigned bases[REGIONS] = {0x430000, 0x530000};
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile uint32_t *const ai = (void *)0xa4500000u;
static volatile const uint32_t *const mi = (void *)0xa4300008u;

struct bracket { uint32_t lo, hi; };
struct edge { struct bracket count; uint32_t previous, current; };
struct sound { struct bracket count; uint32_t status, len, confirmed, beam, mi; };
struct timing {
    uint32_t old, incoming, demand, trigger, deadline, dirty, hot;
    uint32_t prime_end, issued, primary_return, demand_start, demand_return;
    uint32_t incoming_data, demand_data, primary_before, demand_before, primary_after, demand_after;
    uint32_t backing_before, backing_after;
};
struct trial {
    uint32_t failed;
    struct edge launch, anchor;
    struct bracket submit;
    struct sound before, after;
    struct timing timed;
    uint32_t devices_before[DEVICES], devices_after[DEVICES], byte_errors;
};
struct packet {
    uint32_t magic, version, ready, failed, tv, completed, code, pcm, scan, pcm_errors;
    uint32_t vi[VI_REGS];
    struct trial trials[];
};
#define storage (*(struct packet *)ACCU_SCRATCH(probe_packet))
static void sync_bus(void)
{
    __asm__ volatile("sync" ::: "memory");
}

#include "../../tests/cache_victim_walk/platform.inc"

static uint32_t payload(uintptr_t address, unsigned word)
{
    return GUARD ^ (address & 0x1fffffffu) ^ (word * 0x01010101u);
}

static void seed(uint32_t *line, bool old)
{
    data_cache_hit_writeback_invalidate(line, 16);
    volatile uint32_t *const ram = UncachedAddr(line);
    for (unsigned word = 0; word < 4; ++word)
        ram[word] = old && word == 2 ? OLD_WORD : payload((uintptr_t)line, word);
}

static unsigned verify_words(uint32_t *line, bool old)
{
    unsigned errors = 0;
    volatile const uint32_t *const ram = UncachedAddr(line);
    for (unsigned word = 0; word < 4; ++word)
        errors += ram[word] != (old && word == 2 ? SHORT_MARKER : payload((uintptr_t)line, word));
    return errors;
}

static uint32_t valid_tag(uint32_t address)
{
    return ((address & 0x1ffff000u) >> 4) | 0x80;
}

static bool matches_audio(volatile const struct trial *t)
{
    return (t->before.status & (BUSY | FULL)) == BUSY &&
           (t->after.status & (BUSY | FULL)) == BUSY &&
           (t->before.confirmed & (BUSY | FULL)) == BUSY &&
           (t->after.confirmed & (BUSY | FULL)) == BUSY &&
           (t->before.mi & MI_AI) && (t->after.mi & MI_AI) &&
           t->after.len && t->after.len <= t->before.len && t->before.len <= PCM_BYTES;
}
