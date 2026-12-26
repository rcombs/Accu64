/* Locate the first extra wait after the midpoint's posted stores.
 * The local pad moves the terminal window across the VI edge without
 * changing the first half or the midpoint successor. The cut takes
 * its final allocating SW at the same PC as the longer control. */
static DSV_CODE void dph_collect(struct dpx_report *p, uint32_t *code)
{
    for (unsigned order = 0; order < 2; ++order)
        for (unsigned mode = 0; mode < 2; ++mode) {
            const unsigned passing = mode ^ order;
            const uint32_t vertical = passing ? DSV_PASS : DSV_EMPTY;
            if (!dsv_vertical_window(vertical) ||
                (!order && !dvt_survey(p->survey[passing], DWS_ANCHOR_LINE, 6))) {
                p->flags |= BAD_VIDEO;
                return;
            }
            for (unsigned visit = 0; visit < DPH_CELLS; ++visit) {
                const unsigned cell = order ? DPH_CELLS - 1 - visit : visit;
                struct dph_row *const row = &p->rows.hold[p->complete++];
                *row = (struct dph_row){
                    .sample.train = {.order = order, .arm = cell & DPT_POST,
                                     .run.store = {.visible = passing, .dense = 1}},
                    .sample.tap = {.prefix = DPH_FIRST + cell / 2 % DPH_CUTS, .age = DPH_AGE},
                    .cut.shift = cell / (2 * DPH_CUTS),
                };
                dpt_measure(&row->sample.train, code, p->origin, vertical, p->clock_origin,
                            &row->sample.tap, &row->cut, NULL, NULL, NULL);
                p->flags |= row->sample.train.run.store.flags;
                if (p->flags & (BAD_DEVICE | BAD_VIDEO | BAD_EDGE | DWS_PHASE_ERROR))
                    return;
            }
        }
}

/* These separated pad settings put the long return at different
 * allocations. Entries are the long SW for sham and posted in each
 * V window. Empty V uses +6 instead of zero at its early endpoint:
 * with zero pad, the sham offer can miss the long return at 164.
 * See the DPH1 original-console receipt. */
static const uint8_t dph_long_store[2][2][2] DSV_DATA = {
    {{164, 164}, {163, 162}},
    {{164, 163}, {162, 162}},
};

static DSV_CODE void dph_score(struct dpx_report *p)
{
    for (unsigned i = 0; i < p->complete; i += 2) {
        const struct dph_row *const first = &p->rows.hold[i];
        const struct dph_row *const second = first + 1;
        const struct dph_row *const sham = first->sample.train.arm ? second : first;
        const struct dph_row *const post = first->sample.train.arm ? first : second;
        const struct dws_sample *const a = &sham->sample.train.run.store.sample;
        const struct dws_sample *const b = &post->sample.train.run.store.sample;
        if (a->open - a->edge_hi > b->open - b->edge_lo ||
            b->open - b->edge_hi > a->open - a->edge_lo) {
            p->flags |= DWS_PHASE_ERROR;
            continue;
        }
        const unsigned shift = sham->cut.shift, prefix = sham->sample.tap.prefix;
        const bool passing = sham->sample.train.run.store.visible;
        const bool late = shift == DPH_SHIFT_STEPS - 1;
        const bool separated = shift == (passing ? 0u : 1u) || late;
        const struct dph_row *const arms[] = {sham, post};
        int32_t duration[2];
        for (unsigned arm = 0; arm < 2; ++arm) {
            const struct dph_row *const row = arms[arm];
            const struct dpx_observation *const tap = &row->sample.tap;
            const struct dsv_tail *const t = &row->sample.train.run.tail;
            const struct dws_sample *const c = &row->sample.train.run.store.sample;
            const uint32_t pad = shift * (DPH_SHIFT_CLOCKS / 2);
            duration[arm] = tap->close - tap->open;
            accu_timing_in_range(row->cut.pad_close - row->cut.pad_open, pad, pad + 1);
            accu_timing_in_range(c->close - tap->close, 3, 6);
            accu_timing_in_range(t->last_close - t->last_open, arm ? 46 : 22, arm ? 55 : 29);
            if (prefix >= 166) {
                accu_timing_in_range(duration[arm], 29, 36);
            } else if (separated && prefix <= 164) {
                const bool long_return = prefix == dph_long_store[late][passing][arm];
                accu_timing_in_range(duration[arm], long_return ? (passing ? 74 : 55) : 29,
                                     long_return ? (passing ? 102 : 81) : 36);
            }
        }
        /* Isolate the cost of the allocating SW from the preexisting
           midpoint lead. In the shifted empty window it appears first
           in the posted arm, then one allocation later in sham. */
        const int32_t contrast = duration[1] - duration[0];
        if (!shift && passing && prefix == 162)
            accu_timing_in_range(contrast, 50, 69);
        if (!shift && passing && prefix == 163)
            accu_timing_in_range(contrast, -60, -41);
        if (late && !passing && prefix == 163)
            accu_timing_in_range(contrast, 31, 48);
        if (late && !passing && prefix == 164)
            accu_timing_in_range(contrast, -42, -22);
    }
}
