# Third-Party Dependencies

All third-party dependency integration lives in this directory. Each dependency
has its own directory with its own CMake configuration, pinned revision, target
normalisation and acquisition logic. Downloaded sources and generated build
artifacts stay inside the CMake build directory (`_deps/`); this directory does
not contain vendored upstream source trees or Git submodules.

Production dependencies are configured for every build. Testing-only
dependencies are configured only when `BUILD_TESTING` is enabled.

## BLAKE3

- **Name:** BLAKE3 (official C implementation)
- **Purpose:** BLAKE3 hashing for package `SavedHash` coverage (20-byte prefix)
  and `FIoHash` payload identifiers. The internal C++ wrapper lives in
  `src/blake3.hpp` / `src/blake3.cpp`; dependency integration lives in
  `third_party/blake3/`.
- **Official upstream repository:** <https://github.com/BLAKE3-team/BLAKE3>
- **Licence:** CC0 1.0 Universal, or Apache License 2.0 (at the recipient's
  option; upstream also offers Apache 2.0 with LLVM exceptions). Attribution
  and licence notices are retained in the upstream distribution fetched into
  the build directory when the dependency is built from source.
- **Pinned version or revision:** tag `1.8.2`, commit
  `df610ddc3b93841ffc59a87e3da659a15910eb46`.
- **Required or optional:** required for the library's hash implementation.
- **Production or testing dependency:** production dependency.
- **Acquisition method:** `find_package(blake3 CONFIG QUIET)` is tried first.
  If no `BLAKE3::blake3` or `blake3` CMake target is available, CMake
  `FetchContent` fetches the official repository at the pinned commit. Only the
  portable C sources (`blake3.c`, `blake3_dispatch.c`, `blake3_portable.c`)
  are compiled into a private object library whose objects are embedded in
  `libuasset`.
- **Build configuration:** portable C99 configuration with SIMD disabled
  (`BLAKE3_NO_SSE2`, `BLAKE3_NO_SSE41`, `BLAKE3_NO_AVX2`, `BLAKE3_NO_AVX512`,
  `BLAKE3_USE_NEON=0`) for deterministic cross-platform builds. No upstream
  CMake project, tests, examples, install rules or global compiler options are
  added. When a system CMake package is used, libuasset links to it privately;
  the installed libuasset CMake package records the dependency through
  `find_dependency(blake3 CONFIG)`.
- **Updating:** update `LIBUASSET_BLAKE3_TAG` in
  `third_party/blake3/CMakeLists.txt` to a new immutable upstream commit,
  verify the version and licence in upstream, and run the normal and extended
  tests. Do not vendor upstream source trees into the repository.

## RapidCheck

- **Name:** RapidCheck
- **Purpose:** property-based and model-based testing (standalone mode, no
  GoogleTest, Catch2 or other test framework). Used only by test targets.
- **Official upstream repository:** <https://github.com/emil-e/rapidcheck>
- **Licence:** BSD 2-Clause (Copyright (c) 2014-2015, Emil Eriksson).
- **Pinned version or revision:** commit
  `2c3c4365aca21ef4e612768fdc95b1ce8b39a651`.
- **Required or optional:** optional; required only when `BUILD_TESTING=ON`.
- **Production or testing dependency:** testing dependency.
- **Acquisition method:** `find_package(rapidcheck CONFIG QUIET)` is tried
  first. If no `rapidcheck` target is available, CMake `FetchContent` fetches
  the official repository at the pinned commit. Configuration is guarded by
  `BUILD_TESTING` in both `third_party/CMakeLists.txt` and
  `third_party/rapidcheck/CMakeLists.txt`; production library builds with
  `BUILD_TESTING=OFF` never download, configure or require RapidCheck.
- **Build configuration:** upstream tests, examples and external test framework
  adapters (Catch, doctest, Google Mock, GoogleTest, Boost, Boost.Test) are
  disabled via RapidCheck-specific `RC_ENABLE_*` cache options. RapidCheck's
  include directories are marked as system include directories on the
  dependency target only.
- **Updating:** update the `GIT_TAG` in
  `third_party/rapidcheck/CMakeLists.txt` to a new immutable upstream commit,
  verify the licence, and run the normal and extended test suites.

## Adding a dependency

Create `third_party/<name>/CMakeLists.txt`, add it from
`third_party/CMakeLists.txt` (guarded by `BUILD_TESTING` if it is
testing-only), and document the metadata required above in this file. Prefer
official upstream implementations and `find_package` before a pinned
`FetchContent` fallback, avoid global include directories and compiler flags,
and keep dependency headers out of the public `include/` API.
