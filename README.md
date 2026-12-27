# libuasset

![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?style=flat-square)
![C11 API](https://img.shields.io/badge/C-11-555555?style=flat-square)
[![License: MPL 2.0](https://img.shields.io/badge/license-MPL%202.0-brightgreen?style=flat-square)](LICENSE)

`libuasset` is a standalone library for inspecting, validating, editing and
writing uncooked Unreal Engine `.uasset` and `.umap` packages. It exposes a
versioned C11-compatible C ABI backed by a C++23 implementation, with no
Unreal Engine installation, headers or runtime required.

## Features

- **Standalone parsing** — inspect package metadata, object tables, references
  and dependency snapshots without loading external packages.
- **Typed property access** — read immutable property snapshots, decode value
  trees and apply verified edits to supported scalar, string, name and
  reference properties.
- **Validation and diagnostics** — run structural and semantic checks with
  bounded, structured errors, including opt-in `SavedHash` verification.
- **Safe serialization** — rewrite loaded packages with preservation checks,
  or create new packages in a canonical layout; writes fail closed when bytes
  cannot be preserved.
- **Layered API** — use the self-contained simple header for everyday work and
  feature-specific advanced headers for deeper package, Blueprint, world,
  asset and validation readers.

## Build

Requires CMake 3.25+, Ninja, a C++23 compiler, a C11 compiler and `just`.
Dependencies are fetched or discovered by CMake; see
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

## Usage

Start with [Getting started](Docs/GettingStarted.md) for the first open, inspect
and validate workflow. Browse the runnable C11 and C++23 programs in
[Examples/](Examples/) for complete API usage.

## Documentation

| Guide | Contents |
| --- | --- |
| [Getting started](Docs/GettingStarted.md) | First open, inspect and validate workflow |
| [Building](Docs/Building.md) | Presets, options, tests and offline builds |
| [Integration](Docs/Integration.md) | Installation, CMake targets and C/C++ notes |
| [API conventions](Docs/APIConventions.md) | Errors, ownership, lifetimes and threading |
| [Package compatibility](Docs/PackageCompatibility.md) | Supported inputs and rejection boundaries |
| [Properties](Docs/Properties.md) | Property snapshots, decoding and edits |
| [Serialization](Docs/Serialization.md) | Rewriting and creating packages |
| [Blueprints](Docs/Blueprints.md) | Blueprint graph readers |
| [Worlds](Docs/Worlds.md) | World package readers |
| [Asset readers](Docs/AssetReaders.md) | Specialized asset inspection APIs |
| [Validation](Docs/Validation.md) | Structural and semantic checks |
| [Examples](Examples/) | Runnable C11 and C++23 programs |
| [Implementation status](IMPLEMENTATION_STATUS.md) | Coverage and current limitations |

## Compatibility and limits

Only standalone, uncooked editor `.uasset` and `.umap` packages are supported.
Cooked/filtered packages, split segments, containers, text archives and other
out-of-scope layouts are rejected before modification; conversion and Unreal
Editor runtime interoperability are not provided. Verification relies on
synthetic fixtures and known-answer vectors. See
[Package compatibility](Docs/PackageCompatibility.md) and
[implementation status](IMPLEMENTATION_STATUS.md) for details.

## License

Licensed under the [Mozilla Public License 2.0](LICENSE) (MPL-2.0).
