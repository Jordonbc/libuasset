# Integrating and installing

`libuasset` installs as a CMake package with C and C++ public headers and a
C11-compatible C ABI. It does not require Unreal Engine headers, libraries or a
runtime, and it never opens external packages implicitly.

## Build and install to a local prefix

From the repository root:

```sh
just build
cmake --install build/debug --prefix /path/to/prefix
```

This installs headers under `include/libuasset/`, libraries under `lib/` (or
the platform library directory), the CLI under `bin/` when built, and the CMake
package files under `lib/cmake/libuasset/`. `just verify install` exercises the
same flow automatically in an isolated prefix under `build/install-consumer/`.
See [Building.md](Building.md) for presets, options and dependency behavior.

## Consume from CMake

```cmake
cmake_minimum_required(VERSION 3.25)
project(my_consumer LANGUAGES C CXX) # include CXX when a C target links the library

find_package(libuasset CONFIG REQUIRED)
add_executable(my_consumer main.c)
target_link_libraries(my_consumer PRIVATE libuasset::libuasset)
```

Point CMake at the installation with `-DCMAKE_PREFIX_PATH=/path/to/prefix` or a
prefix in the toolchain/environment. The canonical exported target is
`libuasset::libuasset`.

## Static and shared targets

- A normal build/install exports `libuasset::libuasset`, which is static by
  default or shared when configured with `-DBUILD_SHARED_LIBS=ON`.
- A product build (`LIBUASSET_BUILD_PRODUCTS=ON`, used by the Debug/Release
  presets) builds both variants. It exports `libuasset::libuasset` for the
  canonical variant selected at configure time, plus `libuasset::libuasset_static`
  and `libuasset::libuasset_shared` when they are distinct targets.
- On Windows, the shared target exports/imports through `UASSET_API` using the
  `LIBUASSET_BUILD_SHARED`/`LIBUASSET_EXPORTS` definitions propagated by CMake;
  link the CMake target rather than raw library names.
- Install the shared library's runtime location into the consumer's runtime
  search path or deployment when not using CMake's build-tree RPATH handling.

## Package configuration dependency note

The generated package config runs `find_dependency(blake3 CONFIG)` only when
`libuasset` was built against a system BLAKE3 package. When the pinned
`FetchContent` BLAKE3 objects are embedded, consumers do not need BLAKE3
installed. All other third-party implementation details are private to the
library and are not exposed by the public ABI.

## Include the public API

- Simple API: `#include <libuasset/libuasset.h>`. This self-contained header
  uses only standard C headers and covers ordinary package open/metadata/lookup,
  validation, property snapshots/decode/edit, transactional edit sessions with
  object authoring, and serialize workflows. Start with this header.
- Advanced feature headers: `#include <libuasset/advanced/<domain>/<header>.h>`
  for domains `package`, `property`, `schema`, `objects`, `blueprint`, `world`,
  `assets` and `validation`. Each header is self-contained, includes
  `<libuasset/libuasset.h>` directly, and is installed from the public tree.
  Staged package tables, explicit reference remapping and payload authoring are
  in `package/transaction.h`, `package/references.h` and
  `objects/object_authoring.h`; path-addressed property mutation is in
  `property/property_mutation.h`.
- C++ consumers may include the same C headers directly (they contain
  `extern "C"` guards). A generated `<libuasset/version.h>` additionally exposes
  C++ constants in `namespace libuasset` (`project_name`, `version`,
  `version_string()`).
- Private source headers and the development CLI are not consumer interfaces.

See [APIConventions.md](APIConventions.md) for error, ownership, lifetime and
threading rules, and the public headers under `include/libuasset/` for exact
declarations.

## Build the standalone examples

The programs in `Examples/` build as a standalone consumer project against an
installed prefix:

```sh
just build-examples
```

This stages a local Debug install under `build/examples/install/`, configures
`Examples/` with `find_package(libuasset CONFIG REQUIRED)` and the exported
`libuasset::libuasset` target, and writes executables to `build/examples/bin/`.
It needs no `sudo`, system install or prior build, and examples are excluded
from the default build and test workflows. You can also build them against any
installed prefix with CMake; see [Examples/README.md](../Examples/README.md) for
the command and each program's CLI usage.

## C and C++ integration notes

- C11 callers need only `<libuasset/libuasset.h>` plus standard C headers.
  Enable C++ in the CMake project so the C++ runtime/linker is selected.
- C++23 callers can use the same C ABI directly from C++ code with local RAII
  helpers of their own; see the C++23 examples in `Examples/` (for example
  `Examples/edit_property.cpp`).
- The library supports Linux and Windows, static and shared builds. It reads
  and writes explicit file paths or caller-provided memory/streams only; it
  does not load packages referenced by dependencies, resolve asset paths on
  disk, or invoke the Unreal Editor.
