# Third-Party Dependencies

All third-party dependency integration lives in this directory. Each dependency
has its own `third_party/<name>/CMakeLists.txt` with pinned acquisition logic;
there are no vendored upstream source trees or Git submodules in this
repository. Downloaded sources and generated build artifacts stay inside the
CMake build directory (`_deps/`).

Production dependencies are configured for every build. Testing-only
dependencies are configured only when `BUILD_TESTING` is enabled; see
`third_party/CMakeLists.txt`.

## BLAKE3

- **Name:** BLAKE3 (official C implementation)
- **Purpose:** BLAKE3 hashing for package `SavedHash` (20-byte prefix) and the
  internal 32-byte helper; the internal C++ wrapper is `src/blake3.h` /
  `src/blake3.cpp`, and dependency integration lives in
  `third_party/blake3/CMakeLists.txt`.
- **Official upstream repository:** <https://github.com/BLAKE3-team/BLAKE3>
- **Licence:** CC0 1.0 Universal or Apache License 2.0, at the recipient's
  option (upstream retains its licence and attribution notices in the fetched
  distribution). No upstream licence text is vendored into this repository.
- **Pinned version or revision:** tag `1.8.2`, commit
  `df610ddc3b93841ffc59a87e3da659a15910eb46`
  (`LIBUASSET_BLAKE3_TAG` in `third_party/blake3/CMakeLists.txt`).
- **Required or optional:** required for the library's hash implementation.
- **Production or testing dependency:** production dependency.
- **Acquisition method:** `find_package(blake3 CONFIG QUIET)` is tried first; a
  system target named `BLAKE3::blake3` or `blake3` is accepted. If neither is
  available, CMake `FetchContent` fetches the official repository at the pinned
  commit with `SOURCE_SUBDIR "no-cmake-subdirectory"` so the upstream CMake
  project is not added. Only the portable C sources (`c/blake3.c`,
  `c/blake3_dispatch.c`, `c/blake3_portable.c`) are compiled into a private
  object library whose objects are embedded into `libuasset` via
  `$<TARGET_OBJECTS:...>`.
- **Build configuration:** portable C99 configuration with POSITION_INDEPENDENT_CODE
  and SIMD disabled (`BLAKE3_USE_NEON=0`, `BLAKE3_NO_SSE2`, `BLAKE3_NO_SSE41`,
  `BLAKE3_NO_AVX2`, `BLAKE3_NO_AVX512`) for deterministic cross-platform builds.
  No upstream install rules or global compiler options are added. BLAKE3 include
  directories are propagated privately to `libuasset`. When a system CMake
  package is used, `libuasset` links it privately and the installed package config
  records `find_dependency(blake3 CONFIG)`.
- **Updating:** update `LIBUASSET_BLAKE3_TAG` (and the comment/tag) in
  `third_party/blake3/CMakeLists.txt` to a new immutable upstream commit, verify
  the version and licence from upstream, and run the normal and extended tests.
  Do not vendor upstream source trees into the repository.

## RapidCheck

- **Name:** RapidCheck
- **Purpose:** property-based and model-based testing in standalone mode (no
  GoogleTest, Catch2 or other framework). Used only by test targets.
- **Official upstream repository:** <https://github.com/emil-e/rapidcheck>
- **Licence:** BSD 2-Clause (Copyright (c) 2014-2015, Emil Eriksson). No
  upstream licence text is vendored into this repository.
- **Pinned version or revision:** commit
  `2c3c4365aca21ef4e612768fdc95b1ce8b39a651`.
- **Required or optional:** optional; required only when `BUILD_TESTING=ON`.
- **Production or testing dependency:** testing dependency.
- **Acquisition method:** guarded by `BUILD_TESTING` in both
  `third_party/CMakeLists.txt` and `third_party/rapidcheck/CMakeLists.txt`;
  production builds with `BUILD_TESTING=OFF` never download, configure or require
  RapidCheck. `find_package(rapidcheck CONFIG QUIET)` is tried first; if no
  `rapidcheck` target exists, CMake `FetchContent` fetches the official
  repository at the pinned commit.
- **Build configuration:** upstream tests, examples and external test framework
  adapters (Catch, doctest, Google Mock, GoogleTest, Boost, Boost.Test) are
  disabled via RapidCheck-specific `RC_ENABLE_*` cache options. RapidCheck's
  include directories are appended to `INTERFACE_SYSTEM_INCLUDE_DIRECTORIES` on
  the dependency target only; no global include directories are added.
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
