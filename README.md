<p align="center">
  <img src="Docs/Logos/libuasset.svg" alt="libuasset" width="440">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/C%2B%2B-23-00599C?style=flat-square" alt="C++23">
  <img src="https://img.shields.io/badge/C-11-A8B9CC?style=flat-square" alt="C11">
  <a href="LICENSE">
    <img src="https://img.shields.io/badge/license-MPL%202.0-brightgreen?style=flat-square" alt="License: MPL 2.0">
  </a>
  <a href="Docs/PackageCompatibility.md">
    <img src="https://img.shields.io/badge/Unreal%20Engine-4%20%7C%205-D94B35?style=flat-square" alt="Unreal Engine 4 and 5">
  </a>
</p>

A standalone C++23 library for reading, inspecting and modifying Unreal Engine
`.uasset` and `.umap` packages, with a C11-compatible public API and no
dependency on Unreal Engine.

Start with [Getting started](Docs/GettingStarted.md), browse the
[documentation](Docs/), or run the programs in [Examples/](Examples/).

## Features

- Read and write Unreal Engine packages.
- Inspect package metadata, objects, references and dependencies.
- Read and modify supported property values.
- Inspect Blueprint graphs, worlds and specialised asset types.
- Create new packages and safely rewrite supported existing packages.
- Perform structural and semantic validation.
- Integrate with C and C++ applications through a public C API.

## Build

Requirements: CMake 3.25+, Ninja, a C++23 compiler, a C11 compiler and `just`.
Dependencies are handled by CMake; see
[third_party/README.md](third_party/README.md).

```sh
just build          # Debug library and CLI in bin/debug/
just test           # build and run the normal test suite
just build-examples # build standalone examples under build/examples/
```

## CMake integration

Install to a local prefix with
`cmake --install build/debug --prefix /path/to/prefix`, then consume the
exported target:

```cmake
find_package(libuasset CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE libuasset::libuasset)
```

Include `<libuasset/libuasset.h>` for the simple API or headers under
`<libuasset/advanced/>` for specialized workflows. See
[Docs/Integration.md](Docs/Integration.md) for static/shared targets and
prefix configuration.

## Documentation

| Guide                                                 | Contents                                       |
| ----------------------------------------------------- | ---------------------------------------------- |
| [Getting started](Docs/GettingStarted.md)             | Open, inspect and validate a package           |
| [Building](Docs/Building.md)                          | Presets, options, tests and offline builds     |
| [Integration](Docs/Integration.md)                    | Installation, CMake targets and C/C++ notes    |
| [API conventions](Docs/APIConventions.md)             | Errors, ownership, lifetimes and threading     |
| [Package compatibility](Docs/PackageCompatibility.md) | Supported inputs and rejection boundaries      |
| [Properties](Docs/Properties.md)                      | Property snapshots, decoding and edits         |
| [Serialization](Docs/Serialization.md)                | Rewriting and creating packages                |
| [Blueprints](Docs/Blueprints.md)                      | Blueprint graph readers                        |
| [Worlds](Docs/Worlds.md)                              | World package readers                          |
| [Asset readers](Docs/AssetReaders.md)                 | Specialized asset inspection APIs              |
| [Validation](Docs/Validation.md)                      | Structural and semantic checks                 |
| [Examples](Examples/)                                 | C11 and C++23 programs using the installed API |

## Compatibility and limits

Supports standalone, uncooked Unreal Engine packages. Cooked assets, split packages and container formats are not supported. See [Package compatibility](Docs/PackageCompatibility.md) for supported versions and limitations.

## License

Licensed under the [Mozilla Public License 2.0](LICENSE) (MPL-2.0).
