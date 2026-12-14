# Descriptor policy export

`test_policy.json` is generated from the compiled `ACCU_TEST_TABLE`
descriptors by `tools/build_test_registry.py`, as part of the ROM build.
Do not edit it or register IDs here. Keep it checked in so portable host
checks do not require an N64 SDK installation. Changes to test flags belong
in the owning test table; rebuilding refreshes this derived index.

The complete per-build metadata is also written to
`build/test_manifest.json` for validation and archival alongside the ROM.
