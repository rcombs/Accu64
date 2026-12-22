    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!setup_live_wrap(result))
        return;

    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, false);
    /* Leave one untouched word at the right edge of each framebuffer row. */
    uint32_t *high = frame_commands + WRAP_HIGH_OFFSET;
    for (unsigned i = 0; i < PACED_FILL_COUNT; ++i) {
        const unsigned index = 10 + 6 * i + (i >= 3 ? 2 * WRAP_PAD : 0);
        high[index] -= 2u << 14;
    }
    /* Leave a real draw beyond the early fetch window at the first yield. */
    uint32_t *third = high + WRAP_HEAD_WORDS - 6;
    uint32_t third_draw[6];
    memcpy(third_draw, third, sizeof third_draw);
    memset(third, 0, 2 * WRAP_PAD * sizeof *third);
    memcpy(third + 2 * WRAP_PAD, third_draw, sizeof third_draw);
    data_cache_hit_writeback(high, (PACED_COMMAND_WORDS + 2 * WRAP_PAD) * sizeof *high);
    if (!accu_vi_start_scanout(PACED_VI_CONTROL, PACED_VI_H, 0x002501ff) ||
        !paced_wait_line(2) || !paced_wait_line(0) || !paced_wait_line(2)) {
        accu_exact(result, WRAP_SETUP, 0);
        return;
    }
