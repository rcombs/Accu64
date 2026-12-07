#include "test_overlay.h"

#include <libdragon.h>

enum {
    DIRECTORY_MAGIC = 0x4136344f, /* A64O */
    ROM_ADDRESS = 0x10001000 + ACCU_OVERLAY_ROM_OFFSET,
    ROM_BYTES = 0x100000,
    PI_BUSY = 3, PI_ERROR = 4, PI_INTERRUPT = 8, PI_ACK = 2,
};

struct overlay_rom_file { uint32_t offset, size; };
struct overlay_directory {
    uint32_t magic, size, groups, reserved;
    struct overlay_rom_file files[ACCU_OVERLAY_GROUPS];
} __attribute__((aligned(16)));

struct overlay_table { uint32_t offset, count; };
struct overlay_image {
    uint32_t group, count;
    struct overlay_table tables[];
};

_Static_assert(sizeof(struct accu_test) == 16, "Test descriptor must match the linker catalog");
_Static_assert(sizeof(struct overlay_table) == 8, "Overlay table must match the linker layout");
_Static_assert(offsetof(struct overlay_directory, files) == 16, "Overlay ROM directory layout");

static struct overlay_directory directory;
static bool directory_ready;
static unsigned loaded_group;
static const struct overlay_image *const image = (void *)ACCU_OVERLAY_BASE;

static const struct accu_test *overlay_table(const struct overlay_table *table)
{
    return (const void *)((const uint8_t *)image + table->offset);
}

static bool valid_image(unsigned group, uint32_t size)
{
    if (image->group != group || !image->count ||
        image->count > (size - sizeof *image) / sizeof image->tables[0])
        return false;
    const uint32_t header_end = sizeof *image + image->count * sizeof image->tables[0];
    uint32_t code_start = header_end;
    for (unsigned i = 0; i < image->count; ++i) {
        const struct overlay_table *const table = &image->tables[i];
        if ((table->offset & 3u) || table->offset < header_end || table->offset > size ||
            !table->count || table->count >= (size - table->offset) / sizeof(struct accu_test))
            return false;
        const uint32_t table_end = table->offset + (table->count + 1) * sizeof(struct accu_test);
        if (table_end > code_start)
            code_start = table_end;
    }
    for (unsigned i = 0; i < image->count; ++i) {
        const struct overlay_table *const table = &image->tables[i];
        const struct accu_test *const tests = overlay_table(table);
        for (unsigned j = 0; j < table->count; ++j) {
            const uintptr_t run = (uintptr_t)tests[j].run;
            if (!tests[j].id || (run & 3u) || run < ACCU_OVERLAY_BASE + code_start ||
                run >= ACCU_OVERLAY_BASE + size)
                return false;
        }
    }
    return true;
}

static bool pi_idle(void)
{
    const uint32_t start = TICKS_READ();
    do {
        if (!(*PI_STATUS & PI_BUSY))
            return true;
    } while (TICKS_READ() - start < TICKS_FROM_MS(100));
    return false;
}

static bool read_rom(void *destination, uint32_t source, uint32_t size)
{
    disable_interrupts();
    if (!pi_idle() || (*PI_STATUS & PI_ERROR)) {
        enable_interrupts();
        return false;
    }
    const uint32_t saved_dram = *PI_DRAM_ADDR;
    const uint32_t saved_cart = *PI_CART_ADDR;
    const bool pending = (*PI_STATUS & PI_INTERRUPT) || (*(volatile uint32_t *)0xa4300008 & 0x10);

    data_cache_hit_writeback_invalidate(destination, size);
    *PI_DRAM_ADDR = (uintptr_t)destination & 0x1fffffffu;
    *PI_CART_ADDR = source;
    *PI_WR_LEN = size - 1;
    __asm__ volatile("sync" ::: "memory");

    const bool idle = pi_idle();
    const bool success = idle && !(*PI_STATUS & PI_ERROR);
    if (idle) {
        if (!pending)
            *PI_STATUS = PI_ACK;
        *PI_DRAM_ADDR = saved_dram;
        *PI_CART_ADDR = saved_cart;
    }
    __asm__ volatile("sync" ::: "memory");
    enable_interrupts();
    return success;
}

static bool load_overlay(unsigned group)
{
    if (!directory_ready) {
        if (!read_rom(&directory, ROM_ADDRESS, sizeof directory) ||
            directory.magic != DIRECTORY_MAGIC || directory.groups != ACCU_OVERLAY_GROUPS ||
            directory.size < sizeof directory || directory.size > ROM_BYTES)
            return false;
        directory_ready = true;
    }
    const struct overlay_rom_file *const file = &directory.files[group - 1];
    if ((file->offset | file->size) & 15u ||
        file->offset < sizeof directory || file->offset > directory.size ||
        file->size < sizeof *image || file->size > ACCU_OVERLAY_BYTES ||
        file->size > directory.size - file->offset)
        return false;

    /* The old code can no longer be dispatched once this DMA starts. */
    loaded_group = 0;
    void *const slot = (void *)ACCU_OVERLAY_BASE;
    if (!read_rom(slot, ROM_ADDRESS + file->offset, file->size))
        return false;
    inst_cache_hit_invalidate(slot, file->size);
    if (!valid_image(group, file->size))
        return false;

    loaded_group = group;
    return true;
}

accu_test_fn accu_overlay_test(const struct accu_test *test)
{
    const unsigned group = test->overlay;
    if (!group || group > ACCU_OVERLAY_GROUPS || (group != loaded_group && !load_overlay(group)))
        return NULL;
    for (unsigned i = 0; i < image->count; ++i) {
        const struct overlay_table *const table = &image->tables[i];
        const struct accu_test *const tests = overlay_table(table);
        for (unsigned j = 0; j < table->count; ++j)
            if (tests[j].id == test->id)
                return tests[j].run;
    }
    return NULL;
}
