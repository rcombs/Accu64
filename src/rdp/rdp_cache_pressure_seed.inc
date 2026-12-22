static PRESSURE_CODE void pressure_seed_line(uint32_t address)
{
    uint32_t *const line = pressure_ram(address);
    data_cache_hit_writeback_invalidate(line, 16);
    volatile uint32_t *const ram = UncachedAddr(line);
    ram[0] = PRESS_DATA;
    ram[1] = PRESS_BACKING;
    ram[2] = PRESS_D_GUARD_0;
    ram[3] = PRESS_D_GUARD_1;
}
