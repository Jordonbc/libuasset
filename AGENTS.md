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

## Interfaces and source
- Keep the public C ABI C11-compatible and internals C++23. Support Linux and Windows,
  static and shared builds. Public headers: `include/libuasset/*.h`; internals:
  `src/` (`.h`, `.cpp`, `.c`). No `.hpp`.
- Pre-release API/ABI breaks are allowed for concrete engineering benefits. Avoid
  gratuitous rewrites, compatibility aliases, wrappers and duplicate APIs. Update tests,
  docs and CLI callers directly; do not expand the CLI or design the library around it.
- Keep `LU_ABI_VERSION` and `LU_PACKAGE_INFO_VERSION` at 1. Only the maintainer may
  authorise library version changes. Manage capability flags centrally, independently
  of versions. Report interface and capability changes to the orchestrator.
- Use `auto` only for lambdas. Name numeric constants, prefix globals with `G`,
  limit source files to 800 lines and use Doxygen without `@brief`.
- Name files, symbols, targets and tests by technical purpose. Keep agent names,
  task IDs, development phases and filler suffixes out of permanent work. Explain
  technical decisions, not development history. Synchronise references, registrations,
  docs and evidence after renames; verify test discovery and coverage.
- Keep `IMPLEMENTATION_STATUS.md` current, below 500 lines and at most 3,500 words.

## Build and verification
- Build only via the root `justfile`. `just build` excludes tests; `just build-all`
  compiles them; `just test` builds and runs normal tests. Append `-r` for Release.
- Only final libraries and the statically linked CLI belong in `bin/{debug,release}/`.
  Keep tests, intermediates and verification outputs in `build/`.
- Use `just verify shared`, `just verify clang`, `just verify extended`,
  `just sanitize [asan|ubsan|both] [default|gcc|clang]` and `just format` as needed.
  `just build-size` reports storage. All cleanup recipes require explicit user approval.
- After `just build-all`, use `./build/debug/libuasset-tests --list` or pass a test
  name. Use CTest for fixture-dependent cases. Direct execution honours `RC_PARAMS`;
  presets override it.
- Ordinary sources and tests are auto-discovered. Follow `tests/<label>/<name>_tests.cpp`
  or `.c`; avoid duplicate names and manual registrations. Keep one test executable
  per configuration. ABI tests belong in `tests/c` and `tests/cpp`; CLI contract
  scripts in `tests/integration` or `tests/regression` require the CLI.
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
