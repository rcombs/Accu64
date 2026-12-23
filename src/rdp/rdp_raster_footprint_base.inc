#include "memory/memory_map.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_raster_service.h"
#include "rdp_test.h"
#include "rdp_vi.h"
#include "scratch_code.h"

#include <rdk.h>
#include <stddef.h>

#define FOOTPRINT_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.raster_footprint")))
#define FOOTPRINT_CONST __attribute__((section(".rodata.accu64.after_scopes.final.3.raster_footprint")))

enum {
    VISITS = 2, WIDTH = 256, HEIGHT = 128, GUARDS = 16, SCAN_WORDS = 320 * 240 / 2,
    X = 16, Y = 9, GROUP_WORDS = 54, SHORT = 16, LONG = 240,
    BG = 0x296b, FAR_Z = 0xfffc, GUARD = 0x38e7, DPC_IDLE_MASK = 0x772,
    H_OPEN = 0x006c02ec, V_WINDOW = 0x002501ff, VI_CONTROL = 0x13016,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_DMA = 4, BAD_IRQ = 8, BAD_RENDER = 16, BAD_PAIR = 32,
    BAD_ORDER = 64, BAD_VISIBILITY = 128, BAD_PLACEMENT = 256, BAD_ACCEPTANCE = 512,
    BAD_FOOTPRINT = 1024, BAD_LENGTH = 2048,
    FOOTPRINT_COLOR = 0x580000, FOOTPRINT_RI = 0xa4700010, FOOTPRINT_FILL_COMMANDS = 24,
    SCAN_OFFSET = 0x5e800, PRIMER_OFFSET = 0x3d000, COMMAND_OFFSET = 0x87800,
    SURFACE_BYTES = (WIDTH * HEIGHT + 2 * GUARDS) * 2,
    VISIBLE = 1 << 0, SPLIT = 1 << 1, REJECT = 1 << 2, INTERPENETRATING = 1 << 3,
    WIDE = 1 << 4, SUSTAINED = 1 << 5, HIGH_COLOR = 1 << 6,
};
struct footprint { uint32_t width, rows; };
#define SCAN ((uint32_t *)(accu_scratch + SCAN_OFFSET))
#define PRIMER ((uint32_t *)(accu_scratch + PRIMER_OFFSET))
#define COMMANDS ((uint32_t *)(accu_scratch + COMMAND_OFFSET))

static volatile uint32_t *const dp = (void *)0xa4100000, *const vi = (void *)0xa4400000;
static volatile const uint32_t *const mi = (void *)0xa4300008, *const sp = (void *)0xa4040010;
static volatile const uint32_t *const ai = (void *)0xa4500000, *const pi = (void *)0xa4600010;
static volatile const uint32_t *const si = (void *)0xa4800018;

static inline void fence(void)
{
    __asm__ volatile("sync" ::: "memory");
}

static inline __attribute__((always_inline)) uint32_t raster_hash(const volatile uint32_t *data, unsigned words)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < words; ++i)
        h = (h ^ data[i]) * 16777619u;
    return h;
}

static FOOTPRINT_CODE uint32_t hash(const volatile uint32_t *data, unsigned words)
{
    return raster_hash(data, words);
}

static inline __attribute__((always_inline)) bool raster_devices_idle(void)
{
    return (*sp & 0xd) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) && !((*pi | *si) & 3);
}

static FOOTPRINT_CODE bool quiet(void)
{
    return raster_devices_idle();
}

static uint16_t *footprint_surface(uint32_t address)
{
    return (uint16_t *)(uintptr_t)(0x80000000u | (address - 2 * GUARDS));
}
