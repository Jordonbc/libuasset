# Building and testing

All supported project workflows go through the root `justfile`. Use the
`CMakePresets.json` presets (`default`, `release`, `extended`) or `just`
recipes; see the root [`justfile`](../justfile) and
[`scripts/build_workflows.sh`](../scripts/build_workflows.sh) for exact logic.

## Prerequisites

- CMake 3.25 or newer with Ninja.
- A C++23 compiler and a C11 compiler (GCC, Clang or MSVC).
- [`just`](https://just.systems/) for the repository recipes.
- `clang-format` for `just format`.
- Network access or a populated dependency cache for the first configure; see
  [Dependencies and offline builds](#dependencies-and-offline-builds).

## Common commands

| Command | Result |
| --- | --- |
| `just build` | Configure and build Debug library and CLI; tests excluded. |
| `just build -r` | Same using the Release preset and `bin/release/`. |
| `just build-all` | Build library, CLI and all test executables (Debug). |
| `just build-all -r` | Same for Release. |
| `just test` | Build all targets and tests, then run the normal test preset. |
| `just test -r` | Same for Release. |
| `just build-examples` | Stage a local install under `build/examples/` and build all `Examples/`. |
| `just verify shared` | Build and test a shared-library Debug configuration. |
| `just verify clang` | Build and test with Clang and static linking. |
| `just verify extended` | Build and run the `extended` test preset. |
| `just verify install` | Build a local install and verify a downstream consumer. |
| `just sanitize [asan\|ubsan\|both] [default\|gcc\|clang]` | Configure, build and test with sanitizers. |
| `just format` | Format C/C++ sources and headers with `clang-format`. |
| `just build-size` | Report storage for build configurations and final products. |

Cleanup recipes (`just clean`, `just clean-verify`, `just clean-sanitize`) are
available but require explicit maintainer approval before use. They only remove
recognized generated paths.

## Configurations, products and build directories

- `build/debug/` — default preset working tree, tests and intermediates.
- `build/release/` — Release preset working tree.
- `build/shared/`, `build/clang/`, `build/extended/`, `build/install-consumer/`
  — verification configurations created by `just verify ...`.
- `build/sanitizers/{asan,ubsan,combined,gcc,clang}` and compiler variants —
  sanitizer configurations.
- `build/examples/` — isolated example staging and build outputs:
  `install/` (local prefix), `library-build/` and `build/` (intermediates), and
  `bin/` (example executables). See [Examples/README.md](../Examples/README.md).
- `bin/debug/` and `bin/release/` — final Debug/Release products only:
  `libuasset.a`, `libuasset.so` (or platform equivalents) and the statically
  linked `libuasset-cli`. The CLI is for manual testing and presentation.

Ordinary test executables and intermediates stay under `build/`. For a local
install without system changes:

```sh
just build
cmake --install build/debug --prefix build/local-install
```

Use `-DBUILD_SHARED_LIBS=ON` when configuring to make the shared library the
canonical installed target. `just build-examples` never installs system-wide,
needs no `sudo` or prior build, and does not affect the default build or tests.

## CMake presets and options

The presets in [`CMakePresets.json`](../CMakePresets.json) select Ninja and
these cache values:

- `default` (Debug) and `release` (Release) enable `BUILD_TESTING`,
  `LIBUASSET_BUILD_PRODUCTS` and `LIBUASSET_BUILD_CLI`.
- `extended` (Debug) enables `BUILD_TESTING` and
  `LIBUASSET_ENABLE_EXTENDED_TESTS`, and disables final products.

Relevant CMake options:

- `BUILD_TESTING` — configure and build tests.
- `LIBUASSET_BUILD_CLI` — build the `libuasset-cli` development executable.
- `LIBUASSET_BUILD_PRODUCTS` — emit final static/shared libraries and CLI into
  `LIBUASSET_PRODUCT_OUTPUT_DIR` or `bin/<config>/` (top-level Debug/Release
  single-configuration builds only; incompatible with sanitizers).
- `LIBUASSET_PRODUCT_OUTPUT_DIR` — absolute output directory for final products.
- `LIBUASSET_ENABLE_EXTENDED_TESTS` — register `extended`-labelled tests.
- `LIBUASSET_SANITIZERS` — `address`, `undefined`, or `address,undefined`.
- `BUILD_SHARED_LIBS` — select shared or static as the canonical library variant.

## Tests overview

`just test` builds the single test executable, `build/debug/libuasset-tests`,
and runs CTest with the `normal` preset (fast, deterministic; excludes the
`extended` label). Extended tests run through `just verify extended` or the
`extended` CTest preset. Some fixture-dependent cases and CLI contract scripts
are registered with CTest; use CTest for those. You can list or run individual
tests directly:

```sh
./build/debug/libuasset-tests --list
./build/debug/libuasset-tests <test-name>
```

Direct execution honours `RC_PARAMS`; CTest presets set their own reproducible
RapidCheck seed and iteration parameters. Synthetic fixtures live under
`tests/`, so tests do not require Unreal assets or an Unreal installation.
Sanitizer workflows build with `BUILD_TESTING=ON` and run with leak and
undefined-behaviour checks enabled on supported toolchains. `just verify
install` performs an isolated local install under `build/install-consumer/`
and verifies downstream headers, linking, runtime behavior and an installed
compile/link check of `Examples/validate_package.c`.

## Dependencies and offline builds

Third-party dependencies are managed by [`third_party/CMakeLists.txt`](../third_party/CMakeLists.txt)
and documented in [third_party/README.md](../third_party/README.md). Production
dependencies (BLAKE3, CityHash, simdutf, MD5) are configured for every build;
RapidCheck is configured only when `BUILD_TESTING=ON`. BLAKE3 first accepts a
compatible system CMake package (`find_package(blake3 CONFIG QUIET)`) and
otherwise uses pinned `FetchContent`. The other production dependencies use
pinned `FetchContent` sources because output compatibility depends on the exact
revision. Downloaded sources and build artifacts stay inside the CMake build
directory (`_deps/`), and third-party headers/types are not exposed by the
public ABI.

For offline builds, provide a populated dependency source cache or compatible
system packages before configuring; otherwise configuration fails when
`FetchContent` cannot fetch the pinned sources. Production builds with
`BUILD_TESTING=OFF` do not download or require RapidCheck.
