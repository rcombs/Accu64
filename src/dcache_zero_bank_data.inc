static ACCU_QUIET_VI_CODE uint32_t ring_value(unsigned word)
{
    const uintptr_t base = (uintptr_t)UncachedAddr(target_ptr);
    return word % (LINE_BYTES / 4) ? OLD_FILL : base + ((word * 4 + LINE_BYTES) % WINDOW_BYTES);
}

static ACCU_QUIET_VI_CODE void seed_ring(void)
{
    volatile uint32_t *const target = UncachedAddr(target_ptr), *const alias = UncachedAddr(alias_ptr);
    data_cache_hit_writeback_invalidate(target_ptr - GUARDS, ACCU_zero_bank_target_BYTES);
    data_cache_hit_writeback_invalidate(alias_ptr, ACCU_zero_bank_alias_BYTES);
    for (unsigned i = 0; i < WORDS; ++i) {
        target[i] = ring_value(i);
        alias[i] = OLD_VICTIM;
    }
    for (unsigned i = 0; i < GUARDS; ++i) {
        target[(int)i - GUARDS] = 0x523d6ac0u + i;
        target[WORDS + i] = 0x4105f8b0u + i;
    }
    fence();
}

static ACCU_QUIET_VI_CODE bool aperture(const struct sample *s, unsigned delay, bool single)
{
    const uint32_t beam = s->end_beam & 0x3feu;
    const uint32_t low = s->start - s->edge_hi, high = s->start - s->edge_lo;
    return s->delay == delay &&
           (s->previous & 0x3feu) == HALF_LINE - 2 && (s->current & 0x3feu) == HALF_LINE &&
           low >= delay && low <= high && high <= delay + 128 &&
           s->first_store - s->start > 0 && s->first_store - s->start < 512 &&
           (single ? s->first_store == s->end
                   : s->first_store - s->start < s->first_eight - s->start &&
                     s->first_eight - s->start < s->end - s->start && s->end - s->start < 5000) &&
           beam >= HALF_LINE && beam <= HALF_LINE + (single ? 0 : 4) &&
           s->end_beam_count - s->end > 0 && s->end_beam_count - s->end < 256;
}
