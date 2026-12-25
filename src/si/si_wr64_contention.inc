/* Compare separate dependent register reads at one opening. The same
   register-only clock witness applies to both endpoints of a launch arm. */
enum { WRC_MAGIC = 0x57524331 }; /* WRC1 */

static inline int wrc_stamp(volatile const struct wrf_row *r)
{
    return wrf_since(r->trace.sample, r->trace.offer) - 7;
}

static WRF_TEXT void wrc_grade(volatile struct wrf_report *p, volatile struct wrf_row *group,
                               unsigned count, unsigned quiet_phase)
{
    /* CPU clocks of excess over the same endpoint's no-store return.
       Each row starts at +1 and ends with the last delayed opening. */
    static const uint8_t excess[3][15] WRF_DATA = {
        {9, 8, 6, 6, 5, 3, 3, 3, 3, 3, 5, 3, 3, 2},
        {7, 7, 6, 4, 4, 3, 3, 3, 3, 4, 4, 3, 1, 1},
        {9, 7, 7, 6, 4, 4, 3, 3, 3, 3, 4, 4, 3, 1, 1},
    };
    const bool compact = p->profile == WRC_COMPACT;
    unsigned compact_phase = 0;
    for (unsigned first = 0; first < count;) {
        const int opening = group[first].tap + 1;
        unsigned end = first;
        volatile const struct wrf_row *offer = NULL, *sham_clock = NULL, *post = NULL;
        volatile const struct wrf_row *sham_si = NULL, *sham_vi = NULL;
        /* Reciprocal traversal reverses the rows within each opening too. */
        for (; end < count && group[end].tap + 1 == opening; ++end) {
            volatile const struct wrf_row *const r = &group[end];
            switch (r->kind) {
                case WRF_RETURN_CLOCK: offer = r; break;
                case WRF_RETURN_SHAM_CLOCK: sham_clock = r; break;
                case WRC_POST_CLOCK: post = r; break;
                case WRF_RETURN_SHAM: sham_si = r; break;
                case WRC_VI_SHAM: sham_vi = r; break;
            }
        }
        /* Compact checks both launch anchors at +1. Its later loads
           follow directly from the fixed offer PC and the NOP runway.
           Full scopes retain independent opening witnesses at each cut. */
        const bool need_clocks = !compact || first == 0;
        if (!sham_si || quiet_phase == WRF_UNQUALIFIED ||
            (need_clocks && (!offer || !sham_clock ||
                             wrc_stamp(offer) != opening || wrc_stamp(sham_clock) != opening)) ||
            (post && wrc_stamp(post) != opening)) {
            p->flags |= WRF_OPEN_BAD;
            return;
        }
        if (compact && first == 0)
            compact_phase = wrf_return_phase(&sham_clock->trace, p->origin);
        const unsigned phase = compact ? compact_phase : wrf_return_phase(&sham_clock->trace, p->origin);
        for (unsigned i = first; i < end; ++i) {
            volatile struct wrf_row *const r = &group[i];
            if (wrf_return_phase(&r->trace, p->origin) != phase)
                r->flags |= WRF_OPEN_BAD;
            if (r != offer && r != sham_clock && r != post) {
                const bool vi = wrc_vi(r->kind);
                const volatile struct wrf_row *const idle = vi ? sham_vi : sham_si;
                if (!idle || (wrc_post(r->kind) && !post)) {
                    r->flags |= WRF_OPEN_BAD;
                } else {
                    const int base = wrc_stamp(idle) - opening;
                    const int penalty = wrc_stamp(r) - wrc_stamp(idle);
                    const int idle_clocks = opening % 3 == quiet_phase ? 25 : 24;
                    int expected_penalty = 0;
                    if (r->trace.active && opening <= 15)
                        expected_penalty = excess[quiet_phase][opening - 1];
                    if (wrc_post(r->kind) && opening == 1)
                        expected_penalty = quiet_phase == 1 ? 4 : 6;
                    if (base != idle_clocks || penalty != expected_penalty)
                        r->flags |= WRF_TIMING_BAD;
                    if (!vi) {
                        const uint32_t sticky = r->pre_status & SI_ERROR;
                        const uint32_t expected = r->trace.active ? (opening <= 28 ? 0x561 : 0x681) : 0;
                        if (r->trace.value != (sticky | expected))
                            r->flags |= WRF_STATE_BAD;
                    }
                }
            }
            p->flags |= r->flags;
        }
        first = end;
    }
}
