# Vendored: proven_c_lib

- Upstream: https://github.com/rubidus-api/proven_c_lib
- Version: proven_c_lib v0.141.0 (its release v0.141.0; the directories below identical to that release's tag)
- Vendored: 2026-12-18, full copy of the base library `include/`, `src/`, `platform/` and the modules `fmt/`, `float/`, with `LICENSE` and `THIRD_PARTY_NOTICES.md`, from that release (before: v0.129.0 on 2026-12-06, v0.113.0 on 2026-11-11, v0.6.0 on 2026-10-01, v0.1.1 on 2026-09-22, and an earlier development snapshot on 2026-07-25)
- Not vendored: upstream's modules `io/` (it needs `fs/`), `codec/`, `crypto/`, `fs/`, `locale/`, `math/`, `net/`, `regex/`; `include/proven.h` includes their umbrella headers only where present (`__has_include`). A program that needs them links its own proven and builds gates against it (`make PROVEN_DIR=...`, below).
- License: MIT (see `LICENSE` here); `src/proven/unicode_tables.h` is generated from the Unicode Character Database 18.0 and is also under the Unicode License v3 (its header says so); `THIRD_PARTY_NOTICES.md` holds those notices and the others upstream carries (nob.h, float parse, CORE-MATH, CLDR, ...). gates does not compile `unicode_tables.h` or the modules that include it (PROVEN_FILES), but the file ships in the source tree, so keep `THIRD_PARTY_NOTICES.md` with them.

## Rules

- Do not edit vendored sources inside gates_gui_lib. For defects, stop and report them upstream, then re-vendor after the upstream fix.
- Re-vendor as a whole (every directory listed above from one upstream release); never mix files from different upstream versions. Delete the old tree first: files upstream moved or removed must not linger.
- Record version changes here and in the project's record of sources and licenses.

## One proven per program

An executable links exactly one proven_c_lib; two copies give duplicate symbols. A program that already carries proven (for its own use of crypto, net, ...) builds gates against that tree:

    make lib PROVEN_DIR=/path/to/proven_c_lib

`PROVEN_DIR` (default `vendor/proven`) is the root of an upstream proven tree, laid out as upstream's release (`include/`, `src/`, `platform/`, `fmt/`, `float/`). The minimum proven version gates needs is v0.141.0, the one vendored here; gates is tested against that one. gates compiles only `PROVEN_FILES` (below) from that tree into `libproven.a`; a program with its own full proven library links that library with `libgates_core.a` / `libgates.a` and leaves gates' `libproven.a` out (both together give duplicate symbols). `make package-check` builds the libraries from a copy at another path this way.

## Why

gates_gui_lib builds on proven_c_lib for allocator policy, result/error style, owned/borrowed strings, containers (array/ring/map), formatting/diagnostics, and cooperative task support. `gates_` wrapper types stay cheap to convert to/from proven types.

## What is compiled

`PROVEN_FILES` in the Makefile, paths relative to `PROVEN_DIR`. Keep the compiled set minimal and warning-clean under `-std=c23 -Wall -Wextra`; do not compile modules no gates code includes. gates reads counted results only (`proven_fmt_to` returns `written`; no NUL is appended since proven v0.137.0, RFC-0077).
