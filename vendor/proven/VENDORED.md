# Vendored: proven_c_lib

- Upstream: `../proven_c_lib` (sibling local checkout; reference homepage: https://github.com/rubidus-api/proven_c_lib)
- Version: `proven_c_lib-v0.129.0` (release commit `67a477b3`; copied from `e9627e68`, identical in `include/`, `src/`, `platform/` to the published v0.129.0 source zip)
- Vendored: 2026-12-06, full copy of `include/`, `src/`, `platform/`, `LICENSE`, `THIRD_PARTY_NOTICES.md` from `git archive e9627e68`, checked equal to the v0.129.0 release zip (was v0.113.0 / `4927aa4d` / 2026-11-11; before that v0.6.0 / `e62cee2` / 2026-10-01; before that v0.1.1 / `22f964e` / 2026-09-22 - an old hash: upstream rewrote its public history on 2026-10-01, and v0.1.1 is now `ba486f1`; before that v26.07.23d / `c0e4d09` / 2026-07-25)
- License: MIT (see `LICENSE` here); `src/proven/unicode_tables.h` is generated from the Unicode Character Database 18.0 and is also under the Unicode License v3 (its header says so); `THIRD_PARTY_NOTICES.md` holds those notices and the others upstream carries (nob.h, float parse, CORE-MATH, CLDR, ...). gates does not compile `unicode_tables.h` or the modules that include it at v0.129.0 (PROVEN_SRC), but the file ships in the source tree, so keep `THIRD_PARTY_NOTICES.md` with them.

## Rules

- Do not edit vendored sources inside gates_gui_lib. For defects, halt and report upstream (`../proven_c_lib/docs/REPORT.md` procedure), then re-vendor after the upstream fix.
- Re-vendor as a whole (all three directories from one upstream commit); never mix files from different upstream versions.
- Record version changes here and in `docs/resources/sources-and-licenses.md` (R001).

## Why

RFC-0001 §5: gates_gui_lib builds on proven_c_lib for allocator policy, result/error style, owned/borrowed strings, containers (array/ring/map), formatting/diagnostics, and cooperative task support. `gates_` wrapper types stay cheap to convert to/from proven types.

## What is compiled

Decided per phase in the Makefile (`PROVEN_SRC`). Phase 0 expected set: `memory`, `arena`, `panic`, `u8str`, `array` + `platform/proven_sys_mem`. Keep the compiled set minimal and warning-clean under `-std=c23 -Wall -Wextra`; do not compile modules no gates code includes.
