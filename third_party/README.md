# Third-Party Dependencies

All third-party dependency integration lives in this directory. Each dependency
has its own `third_party/<name>/CMakeLists.txt` with pinned acquisition logic;
there are no vendored upstream source trees or Git submodules in this
repository. Downloaded sources and generated build artifacts stay inside the
CMake build directory (`_deps/`).

Production dependencies are configured for every build. Testing-only
dependencies are configured only when `BUILD_TESTING` is enabled: RapidCheck is
resolved at configure time via `find_package` or pinned `FetchContent`, but test
executables and the support library are marked `EXCLUDE_FROM_ALL` and are not
compiled by normal builds. Build tests via the aggregate `build-tests` target,
`just test` or `just build-all`. Production builds with `BUILD_TESTING=OFF`
never download, configure or require RapidCheck. See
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
  repository at the pinned commit. With `BUILD_TESTING=ON` the dependency is
  resolved at configure time, while test executables and
  `libuasset_test_support` are `EXCLUDE_FROM_ALL` and are built only through
  `build-tests`, `just test` or `just build-all`.
- **Build configuration:** upstream tests, examples and external test framework
  adapters (Catch, doctest, Google Mock, GoogleTest, Boost, Boost.Test) are
  disabled via RapidCheck-specific `RC_ENABLE_*` cache options. RapidCheck's
  include directories are appended to `INTERFACE_SYSTEM_INCLUDE_DIRECTORIES` on
  the dependency target only; no global include directories are added.
- **Updating:** update the `GIT_TAG` in
  `third_party/rapidcheck/CMakeLists.txt` to a new immutable upstream commit,
  verify the licence, and run the normal and extended test suites.

## MD5

- **Name:** mackron/md5 (single-header portable C implementation)
- **Purpose:** MD5 digest for Unreal Engine format compatibility (World Partition
  actor package naming derivation and future format helpers); the internal
  wrapper is `src/md5.h` / `src/md5.cpp`, and dependency integration lives in
  `third_party/md5/CMakeLists.txt`.
- **Official upstream repository:** <https://github.com/mackron/md5>
- **Licence:** public domain (Unlicense) or MIT No Attribution (MIT-0), at the
  recipient's option. No upstream licence text is vendored into this repository.
- **Pinned version or revision:** commit
  `ad235f907f1c3e6d29e98c6051778432e4da9b2d` (`LIBUASSET_MD5_TAG` in
  `third_party/md5/CMakeLists.txt`).
- **Required or optional:** required for the library's MD5 helpers.
- **Production or testing dependency:** production dependency.
- **Acquisition method:** no standard CMake package is assumed; CMake
  `FetchContent` fetches the pinned official repository with
  `SOURCE_SUBDIR "no-cmake-subdirectory"`. Only `md5.c` is compiled as a
  private C11 object library whose objects are embedded into `libuasset`.
- **Build configuration:** C11, C extensions off, POSITION_INDEPENDENT_CODE ON.
  No upstream build system, install rules or global compiler options are used;
  include directories are propagated privately to `libuasset`.
- **Verification:** RFC 1321 known-answer vectors (empty, short, multi-block)
  are tested in `tests/unit/algorithm_wrappers_tests.cpp`.
- **Updating:** update `LIBUASSET_MD5_TAG` to a new immutable upstream commit,
  verify the licence and RFC 1321 vectors, and run the normal and extended tests.

## CityHash

- **Name:** Google CityHash (official C++ reference implementation)
- **Purpose:** CityHash64/CityHash64WithSeed for Unreal Engine World Partition
  content-bundle, container and cell identity algorithms; the internal wrapper
  is `src/cityhash64.h` / `src/cityhash64.cpp`, and dependency integration lives
  in `third_party/cityhash/CMakeLists.txt`.
- **Official upstream repository:** <https://github.com/google/cityhash>
- **Licence:** MIT (Copyright (c) 2011 Google, Inc.). No upstream licence text
  is vendored into this repository.
- **Pinned version or revision:** commit
  `f5dc54147fcce12cefd16548c8e760d68ac04226` (`LIBUASSET_CITYHASH_TAG` in
  `third_party/cityhash/CMakeLists.txt`), the post-v1.1 master revision whose
  CityHash64 output matches Unreal Engine's v1.1 backend. Earlier revisions such
  as v1.0.3 produce different 8–16-byte hashes and are incompatible.
- **Required or optional:** required for the library's CityHash helpers.
- **Production or testing dependency:** production dependency.
- **Acquisition method:** pinned `FetchContent` only (with
  `SOURCE_SUBDIR "no-cmake-subdirectory"`); system CityHash packages are not
  accepted because their algorithm revision is not guaranteed compatible. Only
  `src/city.cc` is compiled as a private object library whose objects are
  embedded into `libuasset`; a minimal generated `config.h` supplies
  `HAVE_BUILTIN_EXPECT`/`WORDS_BIGENDIAN` without autotools.
- **Build configuration:** C++17-or-newer (project C++23 standard),
  POSITION_INDEPENDENT_CODE ON. No upstream build system, install rules or
  global compiler options are used; include directories are propagated
  privately to `libuasset`.
- **Verification:** official Google CityHash v1.1 known-answer vectors
  (including the distinguishing 16-byte case) are tested in
  `tests/unit/algorithm_wrappers_tests.cpp`.
- **Updating:** update `LIBUASSET_CITYHASH_TAG` only after verifying output
  compatibility with Unreal Engine vectors, verify the licence, and run the
  normal and extended tests.

## simdutf

- **Name:** simdutf (SIMD-accelerated Unicode/Base64 library)
- **Purpose:** SIMD-accelerated standard Base64 encoding/decoding with strict
  Unreal-facing validation in the internal wrapper `src/base64.h` /
  `src/base64.cpp`; dependency integration lives in
  `third_party/simdutf/CMakeLists.txt`.
- **Official upstream repository:** <https://github.com/simdutf/simdutf>
- **Licence:** MIT or Apache License 2.0, at the recipient's option. No
  upstream licence text is vendored into this repository.
- **Pinned version or revision:** tag `v9.6.0`, commit
  `63c6779587cefaf043442fb248c594b71557336c`
  (`LIBUASSET_SIMDUTF_TAG` in `third_party/simdutf/CMakeLists.txt`).
- **Required or optional:** required for the library's Base64 helpers.
- **Production or testing dependency:** production dependency.
- **Acquisition method:** pinned `FetchContent` with
  `SOURCE_SUBDIR "no-cmake-subdirectory"` so upstream tests, benchmarks, tools,
  examples and install rules are never added. Only `src/simdutf.cpp` is
  compiled as a private object library whose objects are embedded into
  `libuasset`; include directories are private to `libuasset`.
- **Build configuration:** project C++ standard (C++23), POSITION_INDEPENDENT_CODE
  ON, no global compiler flags and no third-party types/headers in the public
  C ABI.
- **Verification:** RFC 4648 known-answer vectors, all-byte round-trip and
  invalid-input/padding/whitespace cases are tested in
  `tests/unit/algorithm_wrappers_tests.cpp`.
- **Updating:** update `LIBUASSET_SIMDUTF_TAG` to a new immutable upstream
  release commit, verify the licence and Base64 vectors, and run the normal and
  extended tests.

## Adding a dependency

Create `third_party/<name>/CMakeLists.txt`, add it from
`third_party/CMakeLists.txt` (guarded by `BUILD_TESTING` if it is
testing-only), and document the metadata required above in this file. Prefer
official upstream implementations and `find_package` before a pinned
`FetchContent` fallback when compatible system packages are available; for
revision-sensitive algorithms that change output across versions (such as
CityHash) use the verified pinned commit only and document why. Avoid global
include directories and compiler flags, disable unnecessary upstream tests,
benchmarks, examples and tools, and keep dependency headers out of the public
`include/` API. Never implement custom hashing, encoding or compression codecs
when a suitable dependency exists.
