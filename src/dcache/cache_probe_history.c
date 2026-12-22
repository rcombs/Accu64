#define ACCU64_ADMISSION_HISTORY
#define admission_observer history_admission_observer
#define admission_observer_end history_admission_observer_end
#define CACHE_TEST accu_cache_history
#define CACHE_TEST_ID (CACHE_VICTIM_FIRST + 5)
#include "../../tests/cache_victim_walk/admission.c"
