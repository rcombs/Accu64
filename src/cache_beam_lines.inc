static BEAM_LATE(prepare) void prepare_lines(uint32_t *line, bool warm, uint32_t mark)
{
    /* A previously resident alias would introduce a dirty-victim
     * writeback in the intended empty-index arm. */
    __asm__ volatile("cache 0x01,0(%0); cache 0x01,16(%0); sync" :: "r"(line) : "memory");
    volatile uint32_t *const backing = UncachedAddr(line);
    for (unsigned i = 0; i < 8; ++i)
        backing[i] = mark + i;
    sync_bus();
    if (warm) {
        volatile const uint32_t *const cached = line;
        (void)cached[0];
        (void)cached[4];
    }
}

static BEAM_LATE(store_audio) bool store_audio_matches(volatile const struct sound *s, bool active)
{
    const uint32_t expected = active ? BUSY : 0;
    return (s->status & (BUSY | FULL)) == expected &&
           (s->confirmed & (BUSY | FULL)) == expected &&
           (active ? s->len && s->len <= PCM_BYTES : s->len == 0 && !(s->mi & MI_AI));
}
