# Getting started

This guide gets you from a checkout to a working consumer program. For
build-system details, see [Building.md](Building.md); for installing and
linking from another project, see [Integration.md](Integration.md).

## 1. Build and test

From the repository root:

```sh
just build       # Debug library and development CLI
just build-all   # also build the test executable
just test        # build and run the normal test suite
```

Final Debug products are placed in `bin/debug/` (`libuasset.a`, `libuasset.so`
and `libuasset-cli`). Use `just build -r` / `just test -r` for Release.
The Debug/Release presets enable `LIBUASSET_BUILD_PRODUCTS`, so the products
also land in `bin/debug/` or `bin/release/`; ordinary intermediates and tests
stay under `build/`.

## 2. Run the examples

Build the standalone examples against a locally staged install:

```sh
just build-examples
```

This installs a local prefix under `build/examples/install/`, builds
`Examples/` against `libuasset::libuasset`, and writes the executables to
`build/examples/bin/`. No system-wide install or prior build is required, and
examples are excluded from the default build and test workflows. See
[Examples/README.md](../Examples/README.md) for build details and purposes.

The examples are C++23 programs plus a representative C11 `validate_package`
example, all consuming the public C ABI. See
[Examples/README.md](../Examples/README.md) for the full program list, exact
CLI usage, purposes and how to run them. The examples do not bundle assets and
never modify their input package; supply a supported uncooked standalone
`.uasset` or `.umap` package. Unsupported, absent or malformed data is reported
explicitly rather than guessed.

## 3. Write a consumer program

Install to a local prefix and consume the exported CMake target:

```sh
just build
cmake --install build/debug --prefix "$PWD/build/local-install"
```

```cmake
cmake_minimum_required(VERSION 3.25)
project(my_consumer LANGUAGES C CXX)
find_package(libuasset CONFIG REQUIRED)
add_executable(my_consumer main.c)
target_link_libraries(my_consumer PRIVATE libuasset::libuasset)
```

The simple header `<libuasset/libuasset.h>` contains a complete strict-C11
workflow: open, read metadata, find an export by canonical path, resolve its
path, read/edit a property or stage changes in a transactional edit session,
validate, save to a separate output and reopen.
The [C11 validation example](../Examples/validate_package.c) opens a package
read-only, prints diagnostics and validates it, with optional `SavedHash`
verification; `Examples/edit_property.cpp` shows a similar standalone workflow.
Advanced feature headers live under
`<libuasset/advanced/<domain>/...>`.

## 4. Choose your next workflow

- **Package scope and versions** — [PackageCompatibility.md](PackageCompatibility.md)
  explains supported `.uasset`/`.umap` targets, version gates and explicit
  rejection boundaries.
- **Properties** — [Properties.md](Properties.md) covers property discovery,
  decoding and safe edits through the simple API and advanced property headers.
- **Serialization** — [Serialization.md](Serialization.md) covers preservation,
  writing, programmatic package creation and validation options.
- **Blueprints and worlds** — [Blueprints.md](Blueprints.md) and
  [Worlds.md](Worlds.md) describe graph and world/World Partition readers and
  their supported limits.
- **Asset families** — [AssetReaders.md](AssetReaders.md) covers specialised
  asset and structure readers.
- **Validation** — [Validation.md](Validation.md) describes diagnostics,
  semantic/strict modes, layered reports and `SavedHash` checks.
- **API rules** — [APIConventions.md](APIConventions.md) documents handles,
  `struct_size`, error handling, ownership, snapshot invalidation, threading
  and version/ABI identifiers.
- **Consumer setup** — [Integration.md](Integration.md) covers local
  installation, static/shared targets and standalone examples.
- **Examples** — [Examples/README.md](../Examples/README.md) lists every
  standalone program and its usage.
