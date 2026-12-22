struct sustain_trial {
    struct trial trial;
    uint32_t history, lead, gap, prefix_target;
    uint32_t first_issue, first_return, last_issue, last_return, sum;
    struct bracket ordered;
};

struct spacing_trial {
    struct sustain_trial burst;
    uint32_t iterations;
    struct bracket penultimate;
};
