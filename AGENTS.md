# AGENTS.md

## C++ constraints
- Never use `auto` in C++ code, with the sole exception of lambdas.
- A source file should never exceed 800 lines, for readability.

## Documentation
- Always use Doxygen documentation for source code.
- Do not use `@brief` tags.

## Principles
All agents must obey these principles.
- **DRY** (Don't Repeat Yourself): avoid duplicating logic; extract shared code.
- **SoC** (Separation of Concerns): keep distinct responsibilities in separate modules.
- **SRP** (Single Responsibility Principle): each unit should have one reason to change.

## Project status
- `libuasset` is a C++23 library with a small `libuasset-cli` executable, licensed under GPL-3.0.
- Only the version API and CLI scaffold (`--version`, `--help`) exist so far. Do not implement asset functionality prematurely.
- Build system: CMake 3.25+ with Ninja presets in `CMakePresets.json`; convenience recipes are in `justfile`.
- Tests use CTest and RapidCheck in standalone mode (no GoogleTest, Catch2, vcpkg, or Conan). Testing dependencies are confined to `tests/` and only configured when `BUILD_TESTING=ON`.
- RapidCheck acquisition prefers an existing `find_package(rapidcheck CONFIG)` installation; otherwise CMake FetchContent uses the pinned commit `2c3c4365aca21ef4e612768fdc95b1ce8b39a651`.
- CTest labels: `unit`, `integration`, `regression`, `property`, `model`, `extended`.
- Test-only synthetic fixtures under `tests/support/` are not production asset code.

## Verified commands
- Configure and build (Ninja, Debug, tests enabled): `just build` or `cmake --preset default && cmake --build --preset default`.
- Format C++ sources/headers: `just format` (uses `clang-format` and `.clang-format`).
- Normal tests (fast, deterministic, excludes `extended`): `just test` or `ctest --preset normal`.
- Run one CTest test: `ctest --preset normal -R '^property.synthetic_roundtrip$' -V`.
- Run a label: `ctest --preset normal -L property` (also `unit`, `integration`, `regression`, `model`).
- Run in parallel: `ctest --preset normal -j 4`.
- Extended tests (opt-in, not in the default build/test preset): `cmake --preset extended && cmake --build --preset extended && ctest --preset extended`.
- Custom RapidCheck seed/iteration count or failure replay: run the test executable directly with `RC_PARAMS`, e.g. `RC_PARAMS="seed=42 max_success=250" ./build/tests/libuasset_property_roundtrip_tests` or `RC_PARAMS="reproduce=<string>" ./build/tests/libuasset_property_roundtrip_tests`. Plain `ctest --test-dir build` inherits `RC_PARAMS`; the CTest presets set their own `RC_PARAMS`.
- Production-only build (no RapidCheck acquisition/build): `cmake -S . -B build-no-tests -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF && cmake --build build-no-tests`.
- Sanitizers (optional): add `-DLIBUASSET_ENABLE_SANITIZERS=ON` when configuring. On this machine GCC ASan linking was unavailable because `libasan.so.8.0.0` was missing, so sanitizer runtime execution has not been verified here.

## When adding tests
- Use standard C++ checks for conventional deterministic tests; do not use `assert` because `NDEBUG` disables it in Release builds.
- Use RapidCheck standalone directly (`rc::check`, `rc::gen`, `rc::state::check`, `RC_ASSERT`, `RC_PRE`) rather than wrapping it in another framework.
- Keep tests fast and deterministic for the normal preset; put larger/longer runs behind `LIBUASSET_ENABLE_EXTENDED_TESTS=ON` and the `extended` label.
- Keep testing dependencies and fixtures separate from production targets.
