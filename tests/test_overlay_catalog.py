"""Resident catalogs retain test-owned schemas and their dependency graphs."""
from collections import defaultdict
import struct
import unittest

from tools.link_overlays import (ACCU_TEST_RESIDENT, DESCRIPTOR_SIZE, Section, Symbol,
                                 catalog_symbols, generate)
from tools.build_test_registry import metadata_manifest


class FixtureObject:
    path = "fixture.o"

    def __init__(self):
        self.names = ["", ".rodata.accu64.tests.fixture_tests", ".rodata.test_name",
                      ".text.measure", ".rodata.schema", ".rodata.choices",
                      ".rodata.field_label", ".text.report"]
        descriptor = struct.pack(">H2xII4BIIII", 42, 0, 0, 0, 1, 0, 0, 0, 0, 7, 0)
        self.data = [b"", descriptor + bytes(DESCRIPTOR_SIZE), b"Fixture\0",
                     bytes(4), bytes(20), bytes(8), b"Choice\0", bytes(4)]
        self.sections = [Section(0, 1, 2 if data else 0, 0, 0, len(data), 0, 0, 4, 0)
                         for data in self.data]
        self.symbols = [Symbol("", 0, 0, 0, 0),
                        Symbol("fixture_tests", 0, len(self.data[1]), 0x11, 1),
                        Symbol("test_name", 0, len(self.data[2]), 1, 2),
                        Symbol("measure", 0, 4, 0x12, 3),
                        Symbol("fixture_options", 0, 20, 0x11, 4),
                        Symbol("choices", 0, 8, 1, 5),
                        Symbol("field_label", 0, len(self.data[6]), 1, 6),
                        Symbol("report", 0, 4, 0x12, 7)]
        self.relocations = defaultdict(dict, {
            1: {4: (2, 2), 8: (3, 2), 16: (7, 2), 20: (4, 2)},
            4: {0: (6, 2), 4: (5, 2)},
            5: {0: (6, 2)},
        })

    def contents(self, index):
        return self.data[index]


class OverlayCatalogTests(unittest.TestCase):
    def test_unassigned_table_cannot_become_resident_by_omission(self):
        with self.assertRaisesRegex(ValueError, "fixture_tests #42: no overlay assigned"):
            generate([FixtureObject()], {})

    def test_residency_requires_opt_in_on_every_row(self):
        resident = dict(id=42, table="fixture_tests", flags=ACCU_TEST_RESIDENT | 7)
        self.assertEqual(catalog_symbols([resident], {}), {"fixture_tests": "fixture_tests"})
        with self.assertRaisesRegex(ValueError, "fixture_tests #43: no overlay assigned"):
            catalog_symbols([resident, dict(resident, id=43, flags=7)], {})
        with self.assertRaisesRegex(ValueError, "ACCU_TEST_RESIDENT conflicts with overlay sample"):
            catalog_symbols([resident], {"sample": ["fixture_tests"]})

    def test_optional_tables_have_one_owner_when_present(self):
        rows = metadata_manifest([FixtureObject()])["tests"]
        groups = {"sample": ["?absent", "?fixture_tests"]}
        self.assertEqual(catalog_symbols(rows, groups), {"fixture_tests": "accu_catalog_fixture_tests"})
        with self.assertRaisesRegex(ValueError, "fixture_tests: duplicate overlay assignment"):
            catalog_symbols(rows, dict(groups, other=["fixture_tests"]))

    def test_overlay_ids_leave_zero_for_resident_rows(self):
        groups = {f"group{i}": [f"table{i}"] for i in range(255)}
        self.assertEqual(catalog_symbols([], groups), {})
        with self.assertRaisesRegex(ValueError, "overlay IDs"):
            catalog_symbols([], dict(groups, extra=["overflow"]))

    def test_only_imported_catalogs_keep_terminators(self):
        obj = FixtureObject()
        groups = {"sample": ["fixture_tests"]}
        _, catalog = generate([obj], groups)
        self.assertNotIn("    {0},", catalog)
        obj.symbols.append(Symbol("accu_catalog_fixture_tests", 0, 0, 0x10, 0))
        _, catalog = generate([obj], groups)
        self.assertIn("    {0},", catalog)

    def with_metadata(self):
        obj = FixtureObject()
        obj.names.extend([".rodata.metadata", ".rodata.service"])
        obj.data.extend([struct.pack(">I", 8) + bytes(56), struct.pack(">I", 3) + bytes(32)])
        obj.sections.extend([Section(0,1,2,0,0,60,0,0,4,0), Section(0,1,2,0,0,36,0,0,4,0)])
        obj.symbols.extend([Symbol("fixture_meta",0,60,0x11,8), Symbol("fixture_service",0,36,0x11,9)])
        obj.relocations[1][28] = (8,2)
        obj.relocations[8][4] = (7,2)
        obj.relocations[8][8] = (9,2)
        return obj

    def test_metadata_and_services_remain_resident_without_schema(self):
        obj = self.with_metadata()
        del obj.relocations[1][20]
        linker, catalog = generate([obj], {"sample": ["fixture_tests"]})
        self.assertNotIn("fixture.o(.rodata.metadata)", linker)
        self.assertNotIn("fixture.o(.rodata.service)", linker)
        self.assertIn("extern const struct accu_test_meta fixture_meta;", catalog)
        self.assertIn("NULL, 7u | ACCU_TEST_OVERLAY_EMIT, &fixture_meta}", catalog)

    def test_generated_stack_and_service_index_deduplicates_table_metadata(self):
        obj = self.with_metadata()
        original = obj.data[1][:DESCRIPTOR_SIZE]
        second = struct.pack(">H", 43) + original[2:]
        obj.data[1] = original + second + bytes(DESCRIPTOR_SIZE)
        obj.sections[1] = obj.sections[1]._replace(size=len(obj.data[1]))
        obj.symbols[1] = obj.symbols[1]._replace(size=len(obj.data[1]))
        obj.relocations[1].update({k+DESCRIPTOR_SIZE:v for k,v in list(obj.relocations[1].items())})
        result = metadata_manifest([obj])
        self.assertEqual(result["stack_bytes"], 8)
        self.assertEqual(result["services"], ["fixture_service"])
        self.assertEqual([r["id"] for r in result["tests"]], [42,43])
        self.assertEqual([r["flags"] for r in result["tests"]], [7,7])

    def test_placement_rules_come_from_owning_table_metadata(self):
        obj = self.with_metadata()
        del obj.relocations[1][20]
        obj.names.extend([".rodata.placement", ".rodata.placement_names"])
        names = b"fixture.o\0boundary_end\0boundary_start\0"
        obj.data.extend([struct.pack(">12I", 0,0,47,0,0,0, 0,0,47,64,10,23), names])
        obj.sections.extend([Section(0,1,2,0,0,48,0,0,4,0), Section(0,1,2,0,0,len(names),0,0,1,0)])
        obj.symbols.extend([Symbol("placement",0,48,1,10), Symbol("placement_names",0,len(names),1,11)])
        obj.relocations[8][44] = (10,2)
        obj.data[8] = obj.data[8][:48] + struct.pack(">I",2) + obj.data[8][52:]
        obj.relocations[10] = {0:(11,2), 40:(11,2), 44:(11,2)}
        # The fixture's executable section deliberately has only byte alignment.
        obj.sections[3] = obj.sections[3]._replace(flags=6, alignment=1)
        linker, _ = generate([obj], {"sample":["fixture_tests"]})
        self.assertIn("boundary_end = .;\n        . = ALIGN(64);\n        boundary_start = .;", linker)
        self.assertIn(". = ALIGN(4);\n        fixture.o(.text.measure)", linker)
        self.assertEqual(len(metadata_manifest([obj])["tests"][0]["placements"]), 2)
        obj.data[10] = obj.data[10][:36] + struct.pack(">I",3) + obj.data[10][40:]
        with self.assertRaisesRegex(ValueError, "power of two"):
            generate([obj], {"sample":["fixture_tests"]})

    def test_prefill_contract_checks_complete_body_and_outlined_helpers(self):
        obj = self.with_metadata()
        labels = ["fixture.o", "measure", "span", "measure.*", "outlined"]
        offsets, strings = {}, b""
        for label in labels:
            offsets[label] = len(strings)
            strings += label.encode() + b"\0"
        obj.names.extend([".rodata.prefill", ".rodata.prefill_names", ".rodata.forbidden"])
        obj.data.extend([struct.pack(">7I", offsets["fixture.o"], offsets["measure"], offsets["span"],
                                     0, 2, 32, 128), strings,
                         struct.pack(">2I", offsets["measure.*"], offsets["outlined"])])
        obj.sections.extend([Section(0,1,2,0,0,len(data),0,0,4,0) for data in obj.data[10:]])
        obj.symbols.extend([Symbol("span",64,0,0x10,0xfff1), Symbol("prefill",0,28,1,10),
                            Symbol("prefill_names",0,len(strings),1,11), Symbol("forbidden",0,8,1,12)])
        obj.data[8] = obj.data[8][:56] + struct.pack(">I",1)
        obj.relocations[8][52] = (11,2)
        obj.relocations[10] = {0:(12,2), 4:(12,2), 8:(12,2), 12:(13,2)}
        obj.relocations[12] = {0:(12,2), 4:(12,2)}
        generate([obj], {"sample":["fixture_tests"]})
        obj.symbols[3] = obj.symbols[3]._replace(size=96)
        with self.assertRaisesRegex(ValueError, "prefill contract"):
            generate([obj], {"sample":["fixture_tests"]})
        obj.symbols[3] = obj.symbols[3]._replace(size=4)
        for name in ["measure.constprop.0", "outlined"]:
            obj.symbols.append(Symbol(name,0,4,0x12,3))
            with self.assertRaisesRegex(ValueError, "prefill contract"):
                generate([obj], {"sample":["fixture_tests"]})
            obj.symbols.pop()

    def test_reporter_moves_into_overlay_after_the_test_body(self):
        linker, catalog = generate([FixtureObject()], {"sample": ["fixture_tests"]})
        self.assertIn("fixture.o(.text.measure)", linker)
        self.assertIn("KEEP(fixture.o(.rodata.accu64.tests.fixture_tests))", linker)
        for name in ("schema", "choices", "field_label"):
            self.assertNotIn(f"fixture.o(.rodata.{name})", linker)
        self.assertIn("fixture.o(.text.report)", linker)
        self.assertLess(linker.index("fixture.o(.text.measure)"), linker.index("fixture.o(.text.report)"))
        self.assertIn("extern const struct accu_run_schema fixture_options;", catalog)
        self.assertIn("1, NULL, &fixture_options, 7u | ACCU_TEST_OVERLAY_EMIT, NULL}", catalog)

    def test_optional_schema_does_not_need_a_parallel_registry(self):
        obj = FixtureObject()
        del obj.relocations[1][20]
        _, catalog = generate([obj], {"sample": ["fixture_tests"]})
        self.assertNotIn("fixture_options", catalog)
        self.assertIn("1, NULL, NULL, 7u | ACCU_TEST_OVERLAY_EMIT, NULL}", catalog)

    def test_schema_must_be_linkable_from_the_resident_catalog(self):
        for info in (1, 0x12): # A private object or a global function is invalid.
            with self.subTest(info=info):
                obj = FixtureObject()
                obj.symbols[4] = obj.symbols[4]._replace(info=info)
                with self.assertRaisesRegex(ValueError, "global schema object"):
                    generate([obj], {"sample": ["fixture_tests"]})
