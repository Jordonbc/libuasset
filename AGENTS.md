# AGENTS.md

## C++ constraints
- Never use `auto` in C++ code, with the sole exception of lambdas.
- A source file should never exceed 800 lines, for readability.
- Do not use magic numbers; use named constants instead.
- All global variables should be prefixed with `G`.

## Code search
- Always search code using CodeGraph (`codegraph_explore` MCP tool or
  `codegraph explore` CLI) before grep/find or reading files.

## Documentation
- Always use Doxygen documentation for source code.
- Do not use `@brief` tags.
- Always keep `IMPLEMENTATION_STATUS.md` up to date.
- Keep `IMPLEMENTATION_STATUS.md` below 500 lines and no more than 3500 words.

## Naming and documentation hygiene
- Never name files, directories, functions, classes, structures, variables,
  namespaces, macros, build targets, test targets or other identifiers after
  agents, subagents, implementation waves, development sessions or temporary
  task assignments.
- Do not include temporary development terminology in identifiers, comments,
  diagnostics, tests or documentation, including agent/worker numbers, wave,
  phase or batch numbers used as development phases, temporary task
  identifiers, AI model names, or delegation/orchestration references.
- Name every file, symbol and test according to its actual technical
  responsibility, following existing repository conventions. Avoid meaningless
  suffixes such as `_extra`, `_more`, `_additional`, `_new`, `_extended2` or
  `_part2`; consolidate overlapping test suites where appropriate without losing
  coverage or creating excessively large files.
- Permanent comments and documentation must explain technical behaviour, design
  decisions, invariants, compatibility requirements and non-obvious reasoning,
  not development history or who implemented/collaborated on a change.
- Do not modify vendored third-party source code or rewrite Git history when
  correcting naming.
- Keep all include paths, build/test registrations, references, documentation
  and `IMPLEMENTATION_STATUS.md` evidence synchronized with renames, and verify
  that every test remains registered, discoverable and passing.

## File and encoding conventions
- Use LF line endings and UTF-8 for all source files.
- Public headers live under `include/libuasset/` as `.h` extension; internal
  headers and sources live under `src/` as `.h`/`.cpp` (and `.c` where
  appropriate). Do not introduce `.hpp` headers.

## Pre-release API and ABI policy
- `libuasset` is in active pre-release development. There are no external
  consumers; the only existing consumer is the internal `libuasset-cli` manual
  testing utility. Breaking API and ABI changes are explicitly permitted.
- Prioritise architectural correctness, performance, maintainability,
  consistency and long-term extensibility over backwards compatibility with
  previous versions of `libuasset`.
- Agents are authorised to change existing public and internal function
  signatures; rename, consolidate or remove redundant functions; change public
  and internal structure layouts; redesign ownership and lifetime semantics;
  refactor existing abstractions; replace inferior implementations; consolidate
  overlapping APIs; remove obsolete interfaces; reorganise public and internal
  headers; and redesign the public API where this yields a cleaner, more coherent
  architecture.
- Do NOT introduce unnecessary backwards-compatibility layers, deprecated
  interfaces, legacy API wrappers, duplicate implementations, versioned copies
  of existing functions or structures solely for compatibility, transitional
  abstractions or compatibility aliases.
- Update the existing CLI testing utility, automated tests and documentation to
  accommodate API changes as necessary. Do not expand the CLI's functionality or
  let its implementation dictate library architecture.
- Keep `LU_ABI_VERSION` and `LU_PACKAGE_INFO_VERSION` at 1. Breaking API and
  ABI changes require no version increment. Only the maintainer controls
  library version identifiers, including the semantic version. Never change
  any of them without explicit maintainer authorisation. Do not add version
  identifiers for compatibility or preserve prior development interfaces.
  Update the internal CLI and tests directly when interfaces change.
- Coordinate capability flags centrally and maintain them independently of
  version numbers. Report interface and capability changes to the orchestrator.
  These restrictions do not apply to Unreal Engine binary format versions,
  custom versions, serialization gates or historical package compatibility.
- The public interface must remain C11-compatible, with modern C++23 internally,
  supporting Linux and Windows and both static and shared builds.
- This permission applies exclusively to `libuasset`'s own API, ABI and internal
  architecture. It does NOT relax Unreal Engine binary format compatibility,
  historical package version support, serialization correctness, data
  preservation or byte-identical round-trip requirements.
- Do not perform gratuitous rewrites. Make breaking changes where they provide
  genuine architectural or engineering benefits.

## Git
- Agents must never commit or push. Leave all changes uncommitted in the
  working tree for the user to review.

## Repository restrictions and build workflows
- Do not use Python, Perl or Node.
- Repository restrictions must never be bypassed through temporary files,
  temporary justfiles, wrapper scripts, alternative build entry points or
  indirect command execution.
- Reusable build, testing and development workflows belong in the repository's
  primary build infrastructure (`justfile`, CMake options/presets, scripts and
  tests).
- If an existing restriction prevents a legitimate operation, improve the
  authorised workflow where permitted or report the blocker rather than
  circumventing it.
- These rules apply equally to the orchestrator and every subagent.

## Principles
All agents must obey these principles.
- **KISS** (Keep It Simple, Stupid): simple over clever.
- **DRY** (Don't Repeat Yourself): avoid duplicating logic; extract shared code.
- **SOLID**: single responsibility, open/closed, Liskov substitution, interface
  segregation and dependency inversion.
- **SoC** (Separation of Concerns): keep distinct responsibilities in separate
  modules.
- **SRP** (Single Responsibility Principle): each unit should have one reason to change.
- **Law of Demeter**: talk only to immediate neighbors; avoid chained access.

## Project status
- `libuasset` is a C++23 library with a public C ABI (`include/libuasset/libuasset.h`)
  and a `libuasset-cli` development executable, licensed under GPL-3.0.
- Implemented: uncooked `.uasset`/`.umap` package parsing and reserialization;
  summary, tables, supported sections (soft object paths, depends, soft package
  references, searchable names, gatherable text, metadata, thumbnails,
  asset registry, world tile info for UE4=522, import type hierarchies,
  preload dependencies, offset table parsing, trailer v1/v2 lookup metadata);
  raw export payload access and replacement; package flag changes; programmatic
  package creation with table additions; SavedHash/BLAKE3 verification and
  recomputation; structural preservation/byte-identical round-trips; rejection
  of cooked/filtered, unversioned, split-segment, container and text inputs.
- Public metadata inspection is exposed through the C ABI
  (`include/libuasset/libuasset_metadata.h` and
  `libuasset_metadata_sections.h`) and the CLI (`info`/direct path default
  dashboard, `--verbose` comprehensive text, `--json` complete structured
  metadata). Metadata inspection is read-only; presentation stays in the CLI
  and all parsing/validation stays in the library.
- Tagged-property framing stays internal. Public top-level tag discovery takes
  a caller-verified range and returns a metadata snapshot; it does not search
  native data or inspect nested schemas. The public numeric-property C API
  supports exact-width integer/IEEE scalar values and same-size tagged edits;
  general property enumeration and arbitrary asset/object serialization remain
  unimplemented. Loaded packages cannot add/remove/reindex names, imports or
  exports; opaque export relocation is refused by default. Do not overclaim
  compatibility with real Unreal assets: repository tests use synthetic
  fixtures and the format specs are static-analysis-only, though development
  validation against real editor-authored template packages is recorded in
  README implementation notes.
- Read-only reference specifications are in `UnrealPackageFormat/`; never modify
  that directory. Asset functionality must follow the documented rejection
  boundaries and known limitations in specifications 22, 28, 30 and 31.
- Build system: CMake 3.25+ with Ninja presets in `CMakePresets.json`;
  convenience recipes are in `justfile`.

## Build options and packaging
- Options: `LIBUASSET_BUILD_CLI` (default `ON`), `LIBUASSET_SANITIZERS`
  (default empty; supports `address`, `undefined` and `address,undefined`),
  `LIBUASSET_ENABLE_EXTENDED_TESTS` (default `OFF`), plus standard
  `BUILD_TESTING` and `BUILD_SHARED_LIBS`.
- All generated configuration directories live under repo-root `build/`:
  `build/debug`, `build/release`, `build/shared`, `build/clang`,
  `build/extended`, and `build/sanitizers/` with `asan`, `ubsan`, `combined`,
  `gcc`, `clang`, `asan-gcc`, `asan-clang`, `ubsan-gcc` and `ubsan-clang`.
- Sanitizers are opt-in: `just sanitize [asan|ubsan|both] [default|gcc|clang]`
  configures, builds and runs the normal tests in a dedicated directory under
  `build/sanitizers/`; `LIBUASSET_SANITIZERS` can also be set directly.
  Instrumentation applies to compilation and linking of the library, CLI and
  tests. Unsupported toolchain/runtime combinations fail configuration with a
  clear diagnostic (MSVC supports `address` only; GCC or Clang sanitizer
  runtimes must be installed).
- Production build always configures `third_party/blake3`; `third_party/rapidcheck`
  is configured only when `BUILD_TESTING=ON`. Fetched RapidCheck is added with
  `add_subdirectory(... EXCLUDE_FROM_ALL)`, and the single first-party
  `libuasset-tests` executable is likewise `EXCLUDE_FROM_ALL`; normal builds
  therefore compile neither RapidCheck nor test-only targets even though
  `BUILD_TESTING=ON` registers them.
- System packages are preferred when found: `find_package(blake3 CONFIG QUIET)`
  accepts `BLAKE3::blake3`/`blake3` before pinned FetchContent; RapidCheck tries
  `find_package(rapidcheck CONFIG QUIET)` before pinned FetchContent. Use
  `CMAKE_PREFIX_PATH` for local prefix installs.
- Install/export support: `cmake --install build/debug --prefix <prefix>`
  installs public headers, generated `version.h`, the `libuasset::libuasset`
  export, package config/version files and (if built) the CLI. When a system
  BLAKE3 target is used the package config records
  `find_dependency(blake3 CONFIG)`; otherwise the pinned portable C objects are
  embedded into `libuasset`.
- Shared builds use `-DBUILD_SHARED_LIBS=ON` and define
  `LIBUASSET_BUILD_SHARED`/`LIBUASSET_EXPORTS`.

## Automatic source and test discovery
- Root `CMakeLists.txt` uses `file(GLOB_RECURSE ... CONFIGURE_DEPENDS)` for
  `src/*.cpp`, `src/*.c`, `src/*.h`, `include/libuasset/*.h` and (when
  `LIBUASSET_BUILD_CLI`) `tools/cli/*.{cpp,c,h}`. Adding, moving or renaming
  files under these directories does not require editing CMake files.
- `tests/CMakeLists.txt` uses `CONFIGURE_DEPENDS` for `tests/support/*.{cpp,c,h}`
  and each registered test directory. Convention:
  `tests/<label>/<test_name>_tests.cpp` (or nested directories / `.c`) yields
  CTest test `<label>[.<subdir>].<test_name>` labelled `<label>` and a matching
  test name in the single `libuasset-tests` executable. The `_tests`/`_test`
  suffix is stripped from the test name. Duplicate test names are fatal.
- Registered directories: `unit` (label `unit`, sources do not use RapidCheck
  although the consolidated executable links it), `property`,
  `model`, `extended` (only when `LIBUASSET_ENABLE_EXTENDED_TESTS=ON`; link
  RapidCheck), and `c`, `cpp`, `integration` (all labelled `integration`; `c`
  and `cpp` add `_c`/`_cpp` test names and `.c`/`.cpp` test prefixes). `.c`
  test sources are linked with the C++ linker into `libuasset-tests`.
- The consolidated executable links RapidCheck; property/model/extended tests
must contain exactly one
  `rc::check` property (reproduce mode is per test). Every test execution
  receives one argv argument: a unique output path under
  `<build>/tests/test-output/<test_name>.out`. Tests also receive the
  `LIBUASSET_EXPECTED_VERSION` compile definition and environment variables
  `LIBUASSET_TEST_OUTPUT_DIR`, plus `LIBUASSET_CLI_PATH` when the CLI target
  exists.
- `.cmake` scripts under `tests/regression/` and `tests/integration/` are
  discovered automatically and registered only when the CLI target exists.
  Scripts run as `cmake -DCLI=<cli> -DBINARY_DIR=<test-output>
  -DINPUT_PACKAGE=<f1.uasset> -DPACKAGE_INPUT=<f1.uasset>
  -DOUTPUT_PACKAGE=<test-output>/<script-test-name>.uasset -P <script>`.
  Supported script variables are `CLI`, `BINARY_DIR`, `INPUT_PACKAGE`,
  `PACKAGE_INPUT` and `OUTPUT_PACKAGE`.
  `tests/regression/*.cmake` register with label `regression`;
  `tests/integration/*.cmake` (and subdirectories) with label `integration`.
  The test derived from `tests/unit/golden_packages_tests.cpp` (CTest name
  `unit.golden_packages`) is a fixture setup (`golden_package_fixture`) and CLI
  scripts depend on it when that test exists.
- Each test-enabled configuration produces one first-party test executable
  `libuasset-tests` alongside `libuasset-cli` in the configuration root
  (static configurations also contain `libuasset.a`; shared configurations
  retain their shared library). `tests/support/` sources are compiled into
  `libuasset-tests` rather than a separate `libuasset_test_support` library.
  The dispatcher accepts `libuasset-tests --list`, `libuasset-tests --all` and
  `libuasset-tests <test-name>`; individual tests remain separate CTest
  registrations. `libuasset-tests` is marked `EXCLUDE_FROM_ALL`, and
  `tests/CMakeLists.txt` defines the aggregate `build-tests` target adding it
  plus `libuasset_cli` whenever that target exists. Build tests with
  `cmake --build build/debug --target build-tests`, `just test` or
  `just build-all`.
- CTest labels: `unit`, `integration`, `regression`, `property`, `model`,
  `extended`.

## Third-party dependencies
- Third-party software dependencies are explicitly permitted and preferred over
  maintaining custom implementations of established hashing, encoding,
  compression and other standard algorithms where suitable implementations
  exist. The prohibition on downloading, searching for or finding any Unreal
  Engine source code, assets, example projects or repositories remains
  absolute.
- Dependency policy for every new or replaced algorithm/dependency:
  - Use reputable, maintained upstream implementations and verify licence
    compatibility before adoption.
  - Pin dependencies to immutable commit hashes (never floating branches/tags
    without a commit pin) and follow the existing BLAKE3 dependency-management
    approach: try `find_package`/system discovery first when a compatible
    system package is known, then pinned `FetchContent`; keep dependency
    configuration in `third_party/<name>/CMakeLists.txt`; never vendor upstream
    source trees or submodules. Revision-sensitive algorithms (for example
    CityHash v1.1 vs v1.0.x, whose outputs differ) must always use the verified
    pinned commit rather than an arbitrary system package; document that
    exception in `third_party/README.md`.
  - Support Linux and Windows, static and shared builds, and preserve offline
    builds when dependencies are already available locally
    (`FETCHCONTENT_FULLY_DISCONNECTED` / populated `_deps`).
  - Keep third-party types and headers out of the public C ABI (`include/` and
    `LU_API` signatures); retain thin internal wrappers in `src/` where useful.
  - Disable unnecessary upstream tests, benchmarks, examples, tools and
    applications; avoid global compiler flag modifications and avoid adding
    dependency include directories/global options to consumers.
  - Verify compatibility using independent known-answer test vectors and never
    silently substitute an incompatible algorithm or revision (for example
    different CityHash revisions or Base64 validation semantics).
  - If no suitable implementation can be found for a format-critical algorithm,
    document the technical justification in `third_party/README.md` before
    retaining a custom implementation.
  - Apply this policy to compression/decompression and all future algorithm
    integrations, not only hashing/encoding.
  - Tests must use independent known-answer vectors, not only the library's own
    encoder output; licence and pinned-revision metadata belong in
    `third_party/README.md`.
- `third_party/CMakeLists.txt` always adds production dependencies and adds
  `rapidcheck` only when `BUILD_TESTING=ON`. Per-dependency integration lives in
  `third_party/<name>/CMakeLists.txt`; no upstream sources or submodules are
  vendored in this repository (FetchContent sources live under the build
  directory's `_deps/`). See `third_party/README.md` for the required metadata
  (name, purpose, upstream repository, licence, pinned revision, required or
  optional, production or testing, acquisition method, build configuration,
  update procedure).
- BLAKE3: official C implementation `https://github.com/BLAKE3-team/BLAKE3`,
  pinned tag `1.8.2` / commit `df610ddc3b93841ffc59a87e3da659a15910eb46`.
  Fallback compiles only `c/blake3.c`, `c/blake3_dispatch.c` and
  `c/blake3_portable.c` as a private object library with C99, PIC and SIMD
  disabled (`BLAKE3_USE_NEON=0`, `BLAKE3_NO_SSE2`, `BLAKE3_NO_SSE41`,
  `BLAKE3_NO_AVX2`, `BLAKE3_NO_AVX512`); objects are embedded in `libuasset`.
  The internal wrapper is `src/blake3.h` / `src/blake3.cpp`. No production
  target uses upstream CMake install/global flags.
- RapidCheck: testing-only, standalone mode (no GoogleTest/Catch2/vcpkg/Conan),
  pinned commit `2c3c4365aca21ef4e612768fdc95b1ce8b39a651`; `RC_ENABLE_TESTS`,
  `RC_ENABLE_EXAMPLES` and framework adapters are forced off; its include dirs
  are marked system on the dependency target only. Production builds with
  `BUILD_TESTING=OFF` never download, configure or require RapidCheck.
- Testing dependencies and synthetic fixtures under `tests/support/` are not
  production asset code and must stay separate from production targets.
- Never implement custom MD5, CityHash, Base64, BLAKE3, compression codecs or
  other standard algorithms in `src/` when a suitable third-party
  implementation can be integrated under this policy. Existing thin wrappers
  (`src/md5.*`, `src/cityhash64.*`, `src/base64.*`, `src/blake3.*`) must
  delegate to the pinned dependency and preserve documented Unreal
  Engine-specific semantics.

## Verified commands
- All compiles/builds must be done using the `just` command recipes
  (for example `just build`); do not invoke compiler or build tools directly.
- Configure and build library + CLI only (Ninja, Debug; tests configured but
  excluded from ALL): `just build` or
  `cmake --preset default && cmake --build --preset default`
  (`build/debug/`).
- Configure and build library + CLI only (Ninja, Release; tests excluded from
  ALL): `just build -r` or
  `cmake --preset release && cmake --build --preset release` (`build/release/`).
- Configure and build everything including all tests: `just build-all` (Debug)
  or `just build-all -r` (Release); equivalent to building the `all` and
  `build-tests` targets.
- Format C++ sources/headers: `just format` (uses `clang-format` and
  `.clang-format`).
- Normal tests (fast, deterministic, excludes `extended`): `just test` builds
  all test targets via `build-tests` then runs `ctest --preset normal`; it works
  from a fresh checkout. `just test -r` is the Release equivalent using
  `ctest --preset release`. Direct `ctest --preset normal` requires test targets
  to be built first, e.g. `cmake --build --preset default --target build-tests`.
- Run one CTest test: `ctest --preset normal -R '^property.synthetic_roundtrip$' -V`
  or `ctest --preset normal -R '^unit.golden_packages$' -V`.
- Run a label: `ctest --preset normal -L property` (also `unit`, `integration`,
  `regression`, `model`).
- Run in parallel: `ctest --preset normal -j 4`.
- Extended tests (opt-in, not in the default build/test preset):
  `cmake --preset extended && cmake --build --preset extended
  --target all build-tests && ctest --preset extended`.
- Run the single test executable directly: `./build/debug/libuasset-tests --list`,
  `./build/debug/libuasset-tests --all` or
  `./build/debug/libuasset-tests property.roundtrip`.
- Custom RapidCheck seed/iteration count or failure replay: run the test
  executable directly with `RC_PARAMS`, e.g.
  `RC_PARAMS="seed=42 max_success=250" ./build/debug/libuasset-tests property.roundtrip`
  or `RC_PARAMS="reproduce=<string>" ./build/debug/libuasset-tests property.roundtrip`.
  Plain `ctest --test-dir build/debug` inherits `RC_PARAMS`; the CTest presets
  set their own `RC_PARAMS`.
- Production-only build (no RapidCheck acquisition/build; `build/no-tests` is a
manual unmanaged directory excluded from cleanup/reporting):
  `cmake -S . -B build/no-tests -G Ninja -DCMAKE_BUILD_TYPE=Release
-DBUILD_TESTING=OFF && cmake --build build/no-tests`.
- Sanitizers (opt-in, dedicated directories under `build/sanitizers/`, library
  and tests instrumented): `just sanitize` (ASan+UBSan with the default
  compiler in `build/sanitizers/combined/`), `just sanitize asan`,
  `just sanitize ubsan`, `just sanitize both gcc` or
  `just sanitize both clang`. Direct CMake:
  `-DLIBUASSET_SANITIZERS=address`, `=undefined` or `=address,undefined`.
  Unsupported toolchain/runtime combinations fail configuration with an
  explicit diagnostic.
- Cleanup and storage report: `just clean` removes all recognized generated
configuration directories under `build/`; `just clean-verify` removes shared,
clang, extended and sanitizer configurations while retaining debug/release;
`just clean-sanitize` removes only sanitizer configurations; `just build-size`
reports per-configuration and total build storage. Cleanup recipes operate only
on recognized configuration paths and require explicit user approval before
execution.
- Install/export check:
  `cmake --install build/debug --prefix /tmp/opencode/libuasset-install` and
  configure a consumer with
  `CMAKE_PREFIX_PATH`/`find_package(libuasset CONFIG REQUIRED)`.

## When adding tests
- Use standard C++ checks for conventional deterministic tests; do not use
  `assert` because `NDEBUG` disables it in Release builds.
- Use RapidCheck standalone directly (`rc::check`, `rc::gen`, `rc::state::check`,
  `RC_ASSERT`, `RC_PRE`) rather than wrapping it in another framework. Keep one
  RapidCheck property per property/model/extended test.
- Keep tests fast and deterministic for the normal preset; put larger/longer
  runs behind `LIBUASSET_ENABLE_EXTENDED_TESTS=ON` and the `extended` label.
- Keep testing dependencies and fixtures separate from production targets.
- Follow the automatic naming/layout conventions above; do not add manual CMake
  registration for ordinary test files. Keep ABI tests in `tests/c`/`tests/cpp`
  and CLI contract scripts as `.cmake` files under `tests/integration` or
  `tests/regression`.
- No real Unreal assets are available in the repository; use synthetic or
  manually constructed fixtures and say so when reporting validation.
