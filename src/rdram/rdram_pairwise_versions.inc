/* Both readers and PI retain RVO1's guarded Count and BANK opening. The
   RSP's annulled RD_LEN and the empty DPC END preserve launch slots without
   a memory read. The DPC END NOP isolates the empty register write itself. */
enum { RVP_ID = 4131, RVP_MAGIC = 0x52565031 }; /* RVP1 */

static const struct {
    uint16_t clock;
    uint8_t last_new_dp;
} rvp_age_cuts[] = {
    {2731, 198}, {2732, 199}, {2737, 201}, {2740, 203},
};

static unsigned rvp_lone_sp(unsigned pi_age, unsigned clock, enum rvo_mode mode)
{
    /* An empty END changes the observable at three +200 cuts. With END
       annulled, all the checked phases have the isolated +199/+200 split. */
    const unsigned last_new = mode != RVO_END_SHAM && clock >= 2738 && clock <= 2740 ? 200 : 199;
    return pi_age <= last_new ? RVO_NEW : RVO_OLD;
}

static unsigned rvp_lone_dp(unsigned pi_age, unsigned clock)
{
    for (unsigned i = 0; i < COUNT(rvp_age_cuts); ++i)
        if (clock == rvp_age_cuts[i].clock)
            return pi_age <= rvp_age_cuts[i].last_new_dp ? RVO_NEW : RVO_OLD;
    /* The other clocks in the grid have only the three qualified PI ages.
       The earlier side of this issue-clock cut is old at all three ages. */
    return pi_age == 200 && clock >= 2734 ? RVO_NEW : RVO_OLD;
}

static void rvp_cut(struct rvo_packet *p, unsigned swap, unsigned placement,
                    unsigned pi_age, unsigned clock, unsigned clients, enum rvo_mode mode)
{
    unsigned sp_version = RVO_OLD, dp_version = RVO_OLD;
    if (clients == (SP | TC_PI_CLIENT)) {
        sp_version = rvp_lone_sp(pi_age, clock, mode);
    } else if (clients == (DP | TC_PI_CLIENT)) {
        dp_version = rvp_lone_dp(pi_age, clock);
    } else if (clients == (SP | DP | TC_PI_CLIENT)) {
        if (pi_age == 200) {
            if (clock <= 2731 || (clock >= 2738 && clock <= 2740))
                sp_version = RVO_NEW;
            if (clock >= 2732)
                dp_version = RVO_NEW;
        } else if (pi_age == 213 && clock == 2740) {
            dp_version = RVO_NEW;
        }
    }
    /* The third mfc0 is five CPU clocks after the first Count value,
       with the first-half arm opening one CPU clock earlier. */
    const unsigned dp_age = (clock - 4) / 2;
    rvo_add(p, RVO_SHARED, swap, clients, pi_age, dp_age, clock & 1 ? 0 : -1,
            dp_age + 40, mode, sp_version, dp_version, placement);
}

static void rvp_controls(struct rvo_packet *p, unsigned swap, unsigned placement)
{
    static const unsigned clients[] = {SP, DP, SP | DP};
    for (unsigned i = 0; i < COUNT(clients); ++i) {
        /* Wide controls require both versions with either peer absent. */
        rvo_add(p, RVO_SHARED, swap, clients[i] | TC_PI_CLIENT, 100, 1400, 0,
                1440, RVO_CALIBRATION, RVO_NEW, RVO_NEW, placement);
        rvo_add(p, RVO_SHARED, swap, clients[i] | TC_PI_CLIENT, 270, 1300, 0,
                1340, RVO_CALIBRATION, RVO_OLD, RVO_OLD, placement);
    }
    struct rvo_key *const old_word = rvo_add(p, RVO_SHARED, swap, TC_PI_CLIENT, 178, 1240, 0,
                                            1344, RVO_PI_WORD, RVO_PARKED, RVO_PARKED, placement);
    struct rvo_key *const new_word = rvo_add(p, RVO_SHARED, swap, TC_PI_CLIENT, 178, 1240, 0,
                                            1360, RVO_PI_WORD, RVO_PARKED, RVO_PARKED, placement);
    if (old_word && new_word) {
        old_word->expect_cpu = RVO_OLD;
        new_word->expect_cpu = RVO_NEW;
    }
}

static void rvp_peers(struct rvo_packet *p, unsigned swap, unsigned placement,
                      unsigned age, unsigned clock, unsigned pi)
{
    rvp_cut(p, swap, placement, age, clock, SP | pi, RVO_CROSSOVER);
    rvp_cut(p, swap, placement, age, clock, DP | pi, RVO_CROSSOVER);
    rvp_cut(p, swap, placement, age, clock, SP | DP | pi, RVO_CROSSOVER);
    rvp_cut(p, swap, placement, age, clock, SP | pi, RVO_END_SHAM);
}

static void rvp_compact(struct rvo_packet *p, unsigned swap, unsigned placement)
{
    static const unsigned clocks[] = {2731, 2732, 2733, 2734, 2738, 2740, 2741};
    for (unsigned i = 0; i < COUNT(clocks); ++i)
        rvp_peers(p, swap, placement, 200, clocks[i], TC_PI_CLIENT);
    rvp_peers(p, swap, placement, 213, 2734, TC_PI_CLIENT);
    for (unsigned age = 213; age <= 214; ++age) {
        rvp_peers(p, swap, placement, age, 2740, TC_PI_CLIENT);
        rvp_peers(p, swap, placement, age, 2741, TC_PI_CLIENT);
    }
    rvp_peers(p, swap, placement, 200, 2738, 0);
    rvp_cut(p, swap, placement, 199, 2731, SP | TC_PI_CLIENT, RVO_CROSSOVER);
    rvp_cut(p, swap, placement, 199, 2731, SP | TC_PI_CLIENT, RVO_END_SHAM);
    rvp_cut(p, swap, placement, 198, 2731, DP | TC_PI_CLIENT, RVO_CROSSOVER);
    rvp_cut(p, swap, placement, 199, 2731, DP | TC_PI_CLIENT, RVO_CROSSOVER);
}

static void rvp_schedule(struct rvo_packet *p)
{
    static const unsigned pi_ages[] = {200, 213, 214};
    for (unsigned swap = 0; swap < COUNT(rvo_colors); ++swap) {
        for (unsigned placement = 0; placement < 2; ++placement) {
            rvp_controls(p, swap, placement);
            if (!p->profile) {
                rvp_compact(p, swap, placement);
            } else if (p->profile <= 2) {
                for (unsigned clock = 2730; clock <= 2741; ++clock) {
                    for (unsigned a = 0; a < COUNT(pi_ages); ++a)
                        rvp_peers(p, swap, placement, pi_ages[a], clock, TC_PI_CLIENT);
                    rvp_peers(p, swap, placement, 200, clock, 0);
                }
            } else {
                const bool end_sham = p->profile >= 5;
                for (unsigned i = 0; i < COUNT(rvp_age_cuts); ++i) {
                    const unsigned clock = rvp_age_cuts[i].clock;
                    for (unsigned age = 190; age <= 222; ++age) {
                        rvp_cut(p, swap, placement, age, clock, SP | TC_PI_CLIENT,
                                end_sham ? RVO_END_SHAM : RVO_CROSSOVER);
                        if (!end_sham)
                            rvp_cut(p, swap, placement, age, clock, DP | TC_PI_CLIENT, RVO_CROSSOVER);
                    }
                }
            }
        }
    }
}

static void pairwise_versions(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    rvo_scope(result, RVP_ID, RVP_MAGIC, 6, profile && !(profile & 1), rvp_schedule);
}

static const struct accu_parameter_range rvp_ranges[] = {
    {1, 2, 1, "Matched SP, DPC and two-reader cuts, forward and reverse"},
    {3, 4, 1, "Isolated PI age sweep, forward and reverse"},
    {5, 6, 1, "Isolated SP PI age sweep with END annulled, forward and reverse"},
};
static const struct accu_parameters rvp_parameters = {.ranges = rvp_ranges, .range_count = COUNT(rvp_ranges)};
const struct accu_test_meta accu_meta_4131 = {.parameters = &rvp_parameters};
