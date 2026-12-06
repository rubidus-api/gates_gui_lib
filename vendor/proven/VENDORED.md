# Vendored: proven_c_lib

- Upstream: https://github.com/rubidus-api/proven_c_lib
- Version: proven_c_lib v0.129.0 (its release v0.129.0; `include/`, `src/`, `platform/` identical to that release's source zip)
- Vendored: 2026-12-06, full copy of `include/`, `src/`, `platform/`, `LICENSE`, `THIRD_PARTY_NOTICES.md` from that release (before: v0.113.0 on 2026-11-11, v0.6.0 on 2026-10-01, v0.1.1 on 2026-09-22, and an earlier development snapshot on 2026-07-25)
- License: MIT (see `LICENSE` here); `src/proven/unicode_tables.h` is generated from the Unicode Character Database 18.0 and is also under the Unicode License v3 (its header says so); `THIRD_PARTY_NOTICES.md` holds those notices and the others upstream carries (nob.h, float parse, CORE-MATH, CLDR, ...). gates does not compile `unicode_tables.h` or the modules that include it at v0.129.0 (PROVEN_SRC), but the file ships in the source tree, so keep `THIRD_PARTY_NOTICES.md` with them.

## Rules

- Do not edit vendored sources inside gates_gui_lib. For defects, stop and report them upstream, then re-vendor after the upstream fix.
- Re-vendor as a whole (all three directories from one upstream release); never mix files from different upstream versions.
- Record version changes here and in the project's record of sources and licenses.

## Why

gates_gui_lib builds on proven_c_lib for allocator policy, result/error style, owned/borrowed strings, containers (array/ring/map), formatting/diagnostics, and cooperative task support. `gates_` wrapper types stay cheap to convert to/from proven types.

## What is compiled

Decided per phase in the Makefile (`PROVEN_SRC`). Phase 0 expected set: `memory`, `arena`, `panic`, `u8str`, `array` + `platform/proven_sys_mem`. Keep the compiled set minimal and warning-clean under `-std=c23 -Wall -Wextra`; do not compile modules no gates code includes.
