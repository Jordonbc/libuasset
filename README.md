# libuasset

C++23 library and small CLI scaffold for working with Unreal Engine assets.
Licensed under GPL-3.0.

This is the initial project scaffold: it provides the `libuasset` library
version API, the `libuasset-cli` executable (`--version`, `--help`), and the
testing infrastructure. No asset parsing or asset manipulation functionality
exists yet.

## Requirements

- CMake 3.25 or newer
- Ninja
- A C++23 compiler (GCC, Clang, or MSVC)
- `just` (optional, for the convenience recipes)
- `clang-format` (for `just format`)

Tests use CTest and RapidCheck in standalone mode (no GoogleTest or Catch2).
RapidCheck is not used by production targets. When tests are enabled, CMake
first tries an existing RapidCheck package (`find_package(rapidcheck CONFIG)`)
and otherwise fetches RapidCheck with `FetchContent` at the pinned commit
`2c3c4365aca21ef4e612768fdc95b1ce8b39a651` from
<https://github.com/emil-e/rapidcheck>. No vcpkg, Conan, or other package
manager is used.

## Layout

- `include/libuasset/`, `src/`, `cmake/version.hpp.in` - `libuasset` library scaffold
- `tools/cli/` - small `libuasset-cli` executable
- `tests/unit/` - conventional deterministic unit tests
- `tests/property/` - RapidCheck property-based tests
- `tests/model/` - RapidCheck model-based/stateful tests
- `tests/extended/` - opt-in extended property/model tests
- `tests/regression/` - CLI contract regression test scripts
- `tests/support/` - test-only generators and synthetic fixtures
- `tests/CMakeLists.txt` - RapidCheck acquisition and CTest registration
  (including the CLI integration tests)

The synthetic record and buffer fixtures under `tests/support/` exist only to
exercise RapidCheck and CTest; they are not production asset code.

## Configure and build

With `just` (uses Ninja through the CMake preset):

```sh
just build
```

Without `just`:

```sh
cmake --preset default
cmake --build --preset default
```

`just format` runs `clang-format -i` over the C++ sources and headers under
`src/`, `tools/`, and `tests/` using `.clang-format`.

Production-only build (tests and RapidCheck are not configured, downloaded, or
compiled):

```sh
cmake -S . -B build-no-tests -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-no-tests
```

## Run tests

`just test` builds the default preset and runs the normal test suite:

```sh
just test
# equivalent to:
ctest --preset normal
```

The `normal` test preset runs fast tests with a fixed RapidCheck configuration
(`seed=123456789 max_success=100`) and excludes the `extended` label.

Run tests in parallel (each test is a separate process with isolated state):

```sh
ctest --preset normal -j 4
```

Run a label:

```sh
ctest --preset normal -L unit
ctest --preset normal -L integration
ctest --preset normal -L regression
ctest --preset normal -L property
ctest --preset normal -L model
```

Run a single test:

```sh
ctest --preset normal -R '^property.synthetic_roundtrip$' -V
ctest --preset normal -R '^model.synthetic_buffer$' -V
```

Or run its executable directly, which is useful for custom RapidCheck
configuration and failure replay:

```sh
./build/tests/libuasset_property_roundtrip_tests
./build/tests/libuasset_model_buffer_tests
```

To run the complete suite without the normal preset's `RC_PARAMS`:

```sh
ctest --test-dir build --output-on-failure
```

## Extended tests

Extended tests are opt-in and are not part of the default build or normal test
preset. They use larger generated test counts and longer model-based command
sequences:

```sh
cmake --preset extended
cmake --build --preset extended
ctest --preset extended
```

The `extended` preset configures `LIBUASSET_ENABLE_EXTENDED_TESTS=ON` and runs
only tests labelled `extended` with
`RC_PARAMS="seed=987654321 max_success=1000 max_size=200"`.

## RapidCheck configuration and failure replay

RapidCheck reads its configuration from the `RC_PARAMS` environment variable.
The supported settings include:

- `seed` - deterministic random seed
- `max_success` - number of successful test cases to run
- `max_size` - maximum generated size (useful for longer command sequences)
- `max_discard_ratio`, `noshrink`, `verbose_progress`, `verbose_shrinking`
- `reproduce` - opaque reproduction string printed after a failure

The `normal` and `extended` CTest presets set `RC_PARAMS` themselves. To use a
different seed or iteration count, run the test executable directly, or use
`ctest --test-dir build` (without a test preset) so your environment is
inherited:

```sh
RC_PARAMS="seed=42 max_success=250" ./build/tests/libuasset_property_roundtrip_tests
RC_PARAMS="seed=42 max_success=250 max_size=200" ./build/tests/libuasset_model_buffer_tests
RC_PARAMS="seed=42 max_success=250" ctest --test-dir build -R '^property.synthetic_roundtrip$' -V
```

On failure, RapidCheck automatically shrinks the input (or command sequence) to
a minimal counterexample, prints the counterexample and shrink count, and
prints an `RC_PARAMS="reproduce=..."` command. Re-run the same test executable
with that environment variable to replay the recorded failure:

```sh
RC_PARAMS="reproduce=<string printed by RapidCheck>" ./build/tests/libuasset_property_roundtrip_tests
```

Reproduce mode is per executable, so each property/model test target contains
one RapidCheck property.

## Test labels

CTest tests are organized with these labels:

- `unit` - conventional deterministic tests for existing library code
- `integration` - CLI executable smoke tests
- `regression` - CLI output/exit-code contract tests
- `property` - RapidCheck property-based tests (round-trip, arbitrary input,
  mutations)
- `model` - RapidCheck model-based/stateful tests
- `extended` - opt-in extended property/model runs

## Future asset test coverage

The infrastructure is ready for asset tests without adding another framework:

- Add `rc::Arbitrary<T>` specializations and `rc::gen` combinators for asset
  types, then add property tests under `tests/property/`.
- Add `rc::state::Command<Model, Sut>` commands and `rc::state::check`
  properties under `tests/model/` for asset creation, manipulation, merging,
  conflict resolution, and semantic round-trips.
- Generate malformed, truncated, and mutated inputs from valid asset corpora
  with RapidCheck generators and project-specific mutation helpers.
- Put deterministic contract/ABI/ownership checks under `tests/unit/` or
  `tests/regression/`, and run them with sanitizers where available.
- Record failures using RapidCheck's `reproduce` string and replay them with
  `RC_PARAMS="reproduce=..."`.

## Sanitizers

Sanitizers are optional and apply to production and test targets:

```sh
cmake -S . -B build-san -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=ON -DLIBUASSET_ENABLE_SANITIZERS=ON
cmake --build build-san
RC_PARAMS="seed=123456789 max_success=100" ctest --test-dir build-san --output-on-failure
```

On GCC/Clang (non-Windows) this adds `-fsanitize=address,undefined`; on MSVC it
adds `/fsanitize=address`. Unsupported compiler/platform combinations produce a
CMake warning and ignore the option. Sanitizer runtime libraries must be
installed with the toolchain.

## Verified environment

The following were verified locally:

- Linux, GCC 16.2.1, CMake 4.3.0, Ninja 1.13.2: Debug, Release, normal tests,
  extended tests, and `BUILD_TESTING=OFF`.
- Linux, Clang 23.1.6, CMake 4.3.0, Ninja 1.13.2: Debug normal tests.
- Existing installed RapidCheck found via `CMAKE_PREFIX_PATH` was preferred over FetchContent.
- RapidCheck fetch, compilation, deterministic fixed-seed runs, shrinking, and
  failure replay using `RC_PARAMS="reproduce=..."`.

Windows/MSVC were not available in this environment and have not been tested.
The sanitizer build compiled here, but linking with GCC ASan was unavailable
because the installed GCC runtime referenced a missing `libasan.so.8.0.0`.
