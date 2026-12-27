# libuasset

## Boundaries
- Work on standalone, uncooked editor `.uasset` and `.umap` packages only.
  Keep parsing and validation in the library; the CLI is for manual testing and presentation.
- Never seek, download or inspect Unreal Engine source. Do not search for Unreal assets,
  example projects or repositories. Leave `UE_Examples/` untouched; exclude it from code,
  tests, builds and documentation. Use synthetic fixtures and report validation limits.
- Treat `UnrealPackageFormat/` as read-only. Respect rejection boundaries in specs 22,
  28, 30 and 31. Preserve historical version gates, unknown bytes and byte-identical
  unchanged round trips. Reject unsupported layouts rather than guessing.
- Never commit, push or rewrite history. Leave changes for maintainer review.
- Every non-third-party source file must begin with `// SPDX-License-Identifier: MPL-2.0` (third_party/ excluded).
- No Python, Perl or Node. Never bypass restrictions with temporary files, alternate
  justfiles, wrappers or indirect execution. Improve authorised workflows where permitted
  or report the blocker. These restrictions apply to every agent.

## Public API layers
- Keep the public C ABI C11-compatible and internals C++23. Support Linux and Windows,
  static and shared builds, and never expose third-party types.
- `include/libuasset/libuasset.h` is the sole simple API: self-contained (only
  standard C headers), <=800 physical lines including comments/whitespace, full
  ordinary semantic workflow without raw table/payload APIs. No second simple
  header, transitive documentation hiding, formatting compression or quality cuts.
- All specialist and low-level APIs live under `include/libuasset/advanced/<domain>/`,
  where domains are `package`, `property`, `schema`, `objects`, `blueprint`, `world`,
  `assets` and `validation`. Each public header is self-contained, includes
  `<libuasset/libuasset.h>` directly, and uses `UASSET_API` declarations with `uasset_*` names.
- Review declarations for necessity: no format details, implementation types,
  internal helpers or Unreal wire concepts in the simple API. Both public layers
  call one private C++ implementation; never duplicate codec/package behaviour.
- Pre-release API/ABI breaks need concrete engineering benefit; update tests, docs
  and CLI callers directly, with no compatibility aliases or duplicate APIs. Only
  the maintainer may change `UASSET_ABI_VERSION`/`UASSET_PACKAGE_INFO_VERSION` (1).

## Private implementation and naming
- Layout: `src/api/simple/` (simple C API adapters), `src/api/advanced/<domain>/`
  (advanced C API adapters), `src/api/common/` (shared C ABI conversion/error helpers),
  `src/core/` and `src/format/` (shared primitives and binary format), and
  `src/{package,property,schema,objects,blueprint,world,assets,validation}/` (private C++).
- Direction: public API adapter -> private domain -> `core`/`format`. Private
  domains may include `src/api/common/` only for callback/error bridging, never
  `src/api/simple/` or `src/api/advanced/` headers; cross-domain dependencies use
  declared private headers. Own headers beside implementations, no `.hpp`; install
  only `include/libuasset/`, never private headers.
- Use `auto` only for lambdas; name numeric constants; prefix globals with `G`.
  Doxygen without `@brief`. snake_case files, `uasset_*` C symbols, `libuasset::`
  PascalCase C++ types, `c_api_detail` only for C boundary helpers.
- Name by technical purpose; no agent names, task IDs, phases or filler suffixes.
  Organise by responsibility, not line targets; consolidate fragments, redundant
  interfaces and trivial wrappers instead of adding abstraction layers.
- Keep `IMPLEMENTATION_STATUS.md` current (<500 lines, <=3,500 words) as a measured
  snapshot: recorded verification checkpoints, ongoing work and totals from verified
  recounts only. Architecture lives in the `Architecture`, `Implemented capabilities`
  and `Layout` sections of `README.md`; keep its seams and `third_party/README.md`
  dependency snapshot current. Do not create `docs/ARCHITECTURE.md`.
- Keep `README.md` to no more than 250 lines and 1,500 words.

## Build and verification
- Build only via the root `justfile`. `just build` excludes tests; `just build-all`
  compiles them; `just test` builds and runs normal tests. Append `-r` for Release.
- Only final libraries and the statically linked CLI belong in `bin/{debug,release}/`.
  Keep tests, intermediates and verification outputs in `build/`.
- Use `just verify shared|clang|extended|install`,
  `just sanitize [asan|ubsan|both] [default|gcc|clang]` and `just format`.
  `just verify install` uses a local prefix under `build/install-consumer/`;
  never install system-wide. Cleanup recipes require explicit user approval;
  `just clean-verify` removes verification dirs, `just build-size` reports storage.
- After `just build-all`, use `./build/debug/libuasset-tests --list` or pass a test
  name. Use CTest for fixture-dependent cases. Direct execution honours `RC_PARAMS`;
  presets override it.
- Ordinary sources and tests are auto-discovered. Follow
  `tests/<label>/<domain>/<name>_tests.cpp` or `.c`; avoid duplicate names and manual
  registrations. Keep one test executable per configuration. ABI tests belong in
  `tests/c/<domain>/` and `tests/cpp/<domain>/`; C public-header checks in
  `tests/c/public_headers/<domain>/`; CLI contract scripts in `tests/integration` or
  `tests/regression` require the CLI. Keep support fixtures under
  `tests/support/<domain>/`.
- Avoid `assert` (disabled in Release). Use one standalone RapidCheck `rc::check` per
  property/model/extended test. Keep normal tests fast and deterministic; label slow
  cases `extended`. Keep fixtures and test dependencies out of production targets.

## Dependencies
- Prefer maintained, licence-compatible upstream algorithms behind private wrappers;
  never expose third-party types in the ABI, modify upstream sources or vendor trees.
  Integrate in `third_party/<name>/CMakeLists.txt`, preferring compatible system
  packages then commit-pinned FetchContent; always pin revision-sensitive algorithms
  such as CityHash. Preserve offline builds with populated dependencies, disable
  upstream extras and avoid leaking flags or include paths. Verify Unreal semantics
  with independent known-answer vectors; record pins, licences, exceptions and
  custom-algorithm justification in `third_party/README.md`.
