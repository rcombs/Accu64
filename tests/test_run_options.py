"""Exercise owned parameter schemas and the generic RUN boundary."""
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]


def definition(source, marker):
    start = source.index(marker)
    opening = source.index("= {", start) + 2 if marker.startswith("static const struct") else source.index("{", start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end] + (";\n" if source[end:end + 1] == ";" else "\n")


def run_c(program, modules):
    with TemporaryDirectory() as work:
        path = Path(work)
        (path / "main.c").write_text(program)
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT / "src"), str(path / "main.c"),
                        *[str(ROOT / "src" / m) for m in modules], "-o", str(path / "test")], check=True)
        subprocess.run([path / "test"], check=True)


class RunOptionsTests(unittest.TestCase):
    def test_all_load_variants_through_the_owning_descriptor(self):
        group = (ROOT / "src/rdp/rdp_load_pipe_status.c").read_text()
        running = (ROOT / "src/rdp/rdp_load_pipe_running.inc").read_text()
        program = '#include "test_policy.h"\n#include "run_options.h"\n#include "probe_capture.h"\n#include <assert.h>\n#include <stdio.h>\n#include <string.h>\n'
        program += group[group.index("#define COUNT"):group.index("SHORT_CODE static void profile")]
        program += group[group.index("uint32_t accu_load_pipe_plan"):group.index("ACCU_TEST_TABLE(")]
        program += definition(running, "enum {")
        program += running[running.index("static const struct accu_run_profile running_options"):]
        program += '\nstatic void freeze_profile(struct accu_result *r) { (void)r; }\n'
        program += 'static void running_tmem(struct accu_result *r) { (void)r; }\n'
        program += '#undef ACCU_TEST_TABLE\n#define ACCU_TEST_TABLE(name) const struct accu_test name[]\n'
        program += definition(group, "ACCU_TEST_TABLE(accu_rdp_load_pipe_status_tests)")
        program += r'''
const struct accu_test *const accu_test_registry[] = {
    accu_rdp_load_pipe_status_tests, accu_rdp_load_pipe_status_tests + 1, NULL,
};
const struct accu_test_service *const accu_test_services[] = {NULL};
int main(void)
{
    const struct accu_test *test = accu_test_registry[0];
    const struct accu_run_schema *schema = test->options;
    assert(schema && !accu_rdp_load_pipe_status_tests[2].options);
    assert(accu_test_find(test->id) == test && !accu_test_find(1));
    struct accu_run_form form;
    accu_run_form_init(&form, schema);
    assert(accu_run_form_encode(&form) == 224);
    unsigned count = 0;
    for (unsigned mode = 0; mode < 4; ++mode) {
        form.values[0] = mode;
        for (unsigned phase = 0; phase < 2; ++phase) {
            form.values[1] = phase;
            uint32_t min, max;
            accu_run_form_bounds(&form, 2, &min, &max);
            assert(min == 1 && max == (phase ? 16383 : 383));
            for (unsigned delay = min; delay <= max; ++delay) {
                form.values[2] = delay;
                uint32_t value = accu_run_form_encode(&form);
                assert(value == (mode << 24 | phase << 16 | delay));
                assert(accu_test_select(test, value) && accu_load_pipe_plan == value);
                ++count;
            }
        }
    }
    for (unsigned profile = 1; profile < schema->profile_count; ++profile) {
        form.profile = profile;
        for (unsigned observer = 0; observer < (profile == 3 ? 4u : 1u); ++observer) {
            form.values[3] = observer;
            uint32_t value = accu_run_form_encode(&form);
            assert(value == (profile + 3) * 0x1000000u + observer);
            assert(accu_test_select(test, value) && accu_load_pipe_plan == value);
            ++count;
        }
    }
    assert(count == 67071);
    assert(accu_test_configure(test, "03010380") && accu_load_pipe_plan == 0x03010380);
    assert(!accu_test_configure(test, "03010000"));
    assert(!accu_test_configure(test, "00000000"));
    assert(!accu_test_configure(test, "03010380tail"));
    assert(accu_test_configure(test, "") && accu_load_pipe_plan == 224);
    accu_run_form_init(&form, schema);
    accu_run_form_change(&form, 0, -1); assert(form.values[0] == 3);
    accu_run_form_change(&form, 0, 1); assert(form.values[0] == 0);
    accu_run_form_change(&form, 1, 1);
    accu_run_form_change(&form, 2, 20000); assert(form.values[2] == 16383);
    accu_run_form_change(&form, 1, -1); assert(form.values[2] == 383);
    accu_run_form_change(&form, 2, -20000); assert(form.values[2] == 1);
    accu_run_form_profile(&form, -1); assert(form.profile == schema->profile_count - 1);
    accu_run_form_profile(&form, 1); assert(form.profile == 0);

    const struct accu_test *running_test = accu_test_find(RUNNING_ID);
    assert(running_test && running_test->options);
    accu_run_form_init(&form, running_test->options);
    assert(accu_run_form_encode(&form) == 0);
    accu_run_form_profile(&form, 1);
    assert(accu_run_form_encode(&form) == RUNNING_DENSE);
    assert(accu_test_select(running_test, RUNNING_DENSE));
    assert(accu_test_selected_argument == RUNNING_DENSE);
    assert(!accu_test_select(running_test, RUNNING_DENSE + 1));
    assert(accu_test_configure(running_test, "") && accu_test_selected_argument == 0);

    const struct accu_run_choice choices[] = {{"Three", 3}, {"Nine", 9}};
    const struct accu_run_field fields[] = {
        {.label="Mode", .choices=choices, .choice_count=2, .shift=4, .initial=3},
        {.label="Size", .unit="bytes", .shift=8, .initial=12, .min=5, .max=20},
    };
    const struct accu_run_profile profiles[] = {
        {.label="A", .fields=1}, {.label="B", .fields=3, .base=0x80000000},
    };
    const struct accu_run_schema synthetic = {"Synthetic", fields, 2, profiles, 2};
    accu_run_form_init(&form, &synthetic);
    assert(accu_run_form_encode(&form) == 0x30);
    accu_run_form_change(&form, 0, -1);
    assert(!strcmp(accu_run_form_choice(&form, 0), "Nine"));
    accu_run_form_profile(&form, 1);
    accu_run_form_change(&form, 1, 100);
    assert(accu_run_form_encode(&form) == 0x80001490);
    return 0;
}
'''
        run_c(program, ['run_options.c', 'test_policy.c'])

    def test_generic_parameters_catalogs_and_services(self):
        run_c(r'''
#include "test_policy.h"
#include <assert.h>
#include <string.h>
static enum {MODE_ZERO, MODE_ONE, MODE_TWO} mode;
static unsigned char enabled;
static unsigned catalog;
static const struct accu_catalog_setting setting = {"Catalog", "CATALOG", &catalog, 2};
static const struct accu_parameter_range ranges[] = {{4,12,4,"Size"}};
static const uint32_t addresses[] = {0x80000000,0x80000010};
static const struct accu_parameter_alias aliases[] = {
    {"one",&mode,1,sizeof mode}, {"two",&mode,2,sizeof mode}, {"enable",&enabled,1,sizeof enabled},
};
static bool filter(uint32_t value) { return value != 8; }
static const struct accu_parameters params = {ranges,1,addresses,2,aliases,3,filter,NULL};
static void init_a(void *p) { memset(p,0xaa,8); }
static void init_b(void *p) { memset(p,0xbb,16); }
static const struct accu_test_meta a = {.stack_bytes=8,.stack_init=init_a,.parameters=&params,.catalog=&setting,.catalog_modes=2};
static const struct accu_test_meta b = {.stack_bytes=16,.stack_init=init_b,.catalog=&setting,.catalog_modes=4};
static const struct accu_test tests[] = {{.id=10,.meta=&a},{.id=20,.meta=&b},{.id=30,.meta=&a}};
const struct accu_test *const accu_test_registry[] = {tests,tests+1,tests+2,NULL};
static unsigned sequence, calls;
static bool available_a(void) { sequence=sequence*10+1; return true; }
static bool available_b(void) { sequence=sequence*10+2; return true; }
static void batch(bool enabled) { calls+=enabled?1:2; }
static void cleanup(struct accu_result *r) { r->value+=7; }
static const struct accu_test_service sa = {.order=1,.available=available_a,.batch=batch};
static const struct accu_test_service sb = {.order=2,.available=available_b,.cleanup=cleanup};
const struct accu_test_service *const accu_test_services[] = {&sa,&sb,NULL};
int main(void)
{
    assert(!accu_test_enabled(tests));
    assert(accu_catalog_setting(0)==&setting && !accu_catalog_setting(1));
    accu_test_enable(tests); assert(catalog==1 && accu_test_enabled(tests) && !accu_test_enabled(tests+1));
    accu_test_enable(tests+1); assert(catalog==2 && !accu_test_enabled(tests) && accu_test_enabled(tests+1));
    char parameter[24]; const char *label; unsigned count=0;
    while(accu_test_option(tests,count,parameter,sizeof parameter,&label)) {
        assert(label && *label && accu_test_configure(tests,parameter)); ++count;
    }
    assert(count==7); /* 3 aliases, 2 filtered range values, 2 addresses. */
    assert(accu_test_configure(tests,"one") && mode==1);
    assert(accu_test_configure(tests,"enable") && enabled && mode==0);
    assert(accu_test_configure(tests,"two") && mode==2 && !enabled);
    assert(accu_test_configure(tests,"0x80000010") && accu_test_argument()==0x80000010);
    assert(!accu_test_configure(tests,"00000008"));
    assert(!accu_test_configure(tests,"80000011"));
    assert(!accu_test_configure(tests,"unknown"));
    assert(accu_test_configure(tests,"") && mode==0 && !enabled && !accu_test_argument());
    unsigned char storage[32];memset(storage,0xff,sizeof storage);accu_test_init_stack(storage);
    for(unsigned i=0;i<32;++i)assert(storage[i]==(i<8?0xaa:i<24?0xbb:0xff));
    assert(accu_test_workspaces_available() && sequence==21);
    accu_services_batch(true);accu_services_batch(false);assert(calls==3);
    struct accu_result r={0};accu_services_cleanup(&r);assert(r.value==7);
    return 0;
}
''', ['test_policy.c'])
