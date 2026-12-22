"""Generate source links from small examples of preprocessed test tables."""

import unittest

from tools.test_index import collect, render, scan


class TestSourceIndex(unittest.TestCase):
    def test_macro_and_fixture_have_different_locations(self):
        unit = scan('''# 20 "src/example/example.c"
static void measure(struct accu_result *r, unsigned arm) {
}
# 7 "src/example/cases.inc" 1
static void run(struct accu_result *r) { measure(r, 2); }
# 47 "src/example/example.c" 2
const struct accu_test rows[] __attribute__((section("table"))) = {
    {BASE + 2, "test." "two", run, .flags = QUIET},
    {0}
};''')
        tests = [dict(id=107, name="test.two", table="rows")]
        index = render(tests, dict(collect([unit])))
        self.assertIn("107 | test.two", index)
        self.assertIn("[`run`](../src/example/cases.inc#L7)", index)
        self.assertIn("[`measure`](../src/example/example.c#L20)", index)
        self.assertIn("[`example.c`](../src/example/example.c#L48)", index)

    def test_local_definition_wins(self):
        row = {("table", "case"): ("registration", "run")}
        units = [({"run": "here"}, row), ({"run": "elsewhere"}, {})]
        self.assertEqual(dict(collect(units)), {("table", "case"): ("registration", "here")})

    def test_missing_or_ambiguous_callback(self):
        row = {("table", "case"): ("registration", "run")}
        with self.assertRaisesRegex(ValueError, "Cannot resolve"):
            dict(collect([({}, row)]))
        other = ({"run": "other"}, {})
        self.assertEqual(dict(collect([({}, row), other]))[("table", "case")][1], "other")
        with self.assertRaisesRegex(ValueError, "Cannot resolve"):
            dict(collect([({}, row), other, ({"run": "third"}, {})]))

    def test_manifest_disagreement(self):
        with self.assertRaisesRegex(ValueError, "No source for #107"):
            render([dict(id=107, name="test.two", table="rows")], {})
        with self.assertRaisesRegex(ValueError, "Unregistered source"):
            render([], {("old_table", "old_name"): ("row", "callback")})
