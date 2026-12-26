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
- No Python, Perl or Node. Never bypass restrictions with temporary files, alternate
  justfiles, wrappers or indirect execution. Improve authorised workflows where permitted
  or report the blocker. These restrictions apply to every agent.

## Public API layers
- Keep the public C ABI C11-compatible and internals C++23. Support Linux and Windows,
  static and shared builds, and never expose third-party types.
- The simple API is exactly `include/libuasset/libuasset.h`. It must stay self-contained
  (only standard C headers), expose the complete ordinary semantic package workflow
  without requiring raw table or payload APIs, and remain at most 800 physical lines
  including documentation, comments and whitespace. Do not add another simple header,
  hide documentation in transitive includes, compress formatting, or reduce
  documentation quality to stay within this limit.
- All specialist and low-level APIs live under `include/libuasset/advanced/<domain>/`,
  where domains are `package`, `property`, `schema`, `objects`, `blueprint`, `world`,
  `assets` and `validation`. Each public header is self-contained, includes
  `<libuasset/libuasset.h>` directly, and uses `UASSET_API` declarations with `uasset_*` names.
- Review public declarations for necessity. Keep format details, implementation types,
  internal helpers and Unreal wire concepts out of the simple API. Both public layers
  translate into the same private C++ implementation; never duplicate codec or package
  behaviour in C ABI adapters.
- Pre-release API/ABI breaks are allowed for concrete engineering benefits. Update tests,
  docs and CLI callers directly; do not add compatibility aliases, wrappers or duplicate
  APIs. Keep `UASSET_ABI_VERSION` and `UASSET_PACKAGE_INFO_VERSION` at 1; only the maintainer may
  authorise library version changes.

## Private implementation and naming
- Layout: `src/api/simple/` (simple C API adapters), `src/api/advanced/<domain>/`
  (advanced C API adapters), `src/api/common/` (shared C ABI conversion/error helpers),
  `src/core/` and `src/format/` (shared primitives and binary format), and
  `src/{package,property,schema,objects,blueprint,world,assets,validation}/` (private C++).
- Dependency direction is public API adapter -> private domain -> `core`/`format`.
  `src/api/common/` contains shared C-boundary error/tagged helpers; private domains
  may include it only for public callback/error bridging and never include
  `src/api/simple/` or `src/api/advanced/` implementation headers. Cross-domain
  dependencies use declared private headers, never ad-hoc duplicate logic. Own headers
  alongside their implementation; no `.hpp` files; public headers are installed from
  `include/libuasset/` and private headers never enter the install tree.
- Use `auto` only for lambdas. Name numeric constants and prefix globals with `G`.
  Use Doxygen without `@brief`. Use snake_case files, `uasset_*` C symbols,
  `libuasset::` PascalCase C++ types and `c_api_detail` only for C boundary helpers.
- Name files, symbols, targets and tests by technical purpose. Keep agent names, task IDs,
  phases and filler suffixes out of permanent work. Organise implementation files by
  responsibility rather than arbitrary line targets; consolidate artificial fragments,
  redundant interfaces and trivial wrappers instead of adding another abstraction layer.
- Keep `IMPLEMENTATION_STATUS.md` current, below 500 lines and at most 3,500 words.
  Architecture decisions and subsystem boundaries are documented in `docs/ARCHITECTURE.md`.

## Build and verification
- Build only via the root `justfile`. `just build` excludes tests; `just build-all`
  compiles them; `just test` builds and runs normal tests. Append `-r` for Release.
- Only final libraries and the statically linked CLI belong in `bin/{debug,release}/`.
  Keep tests, intermediates and verification outputs in `build/`.
- Use `just verify shared`, `just verify clang`, `just verify extended`,
`just verify install`,
  `just sanitize [asan|ubsan|both] [default|gcc|clang]` and `just format` as needed.
  `just verify install` runs the managed local install-consumer check under
`build/install-consumer/`; never install system-wide and always use an explicit
local prefix. `just clean-verify` removes the managed verification/install-consumer
dirs; `just build-size` reports storage. All cleanup recipes require explicit user
approval.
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
- Prefer maintained, licence-compatible upstream algorithms behind private wrappers.
  Never expose third-party types in the ABI, modify upstream sources or vendor trees.
- Integrate in `third_party/<name>/CMakeLists.txt`. Prefer compatible system packages,
  then commit-pinned FetchContent. Always pin revision-sensitive algorithms such as
  CityHash. Preserve offline builds with populated dependencies. Disable upstream
  extras and avoid leaking flags or include paths to consumers.
- Verify Unreal-specific semantics with independent known-answer vectors. Record pins,
  licences, exceptions and justification for unavoidable custom algorithms in
  `third_party/README.md`.
