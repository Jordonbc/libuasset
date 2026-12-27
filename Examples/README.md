# libuasset examples

Standalone C++23 and C11 programs that use only the installed public API
(`#include <libuasset/libuasset.h>` or the headers under
`include/libuasset/advanced/`). They are not part of the default library build
or test suite.

Most examples are C++23 programs that consume the public C ABI directly and use
idiomatic local RAII helpers for their own ownership; the library ships no
wrappers, so no separate RAII library is needed. `validate_package.c` stays pure
C11 to demonstrate that the same public headers and ABI work from strict C.
Each program is a runnable workflow showcase (open, inspect, edit, create,
validate), not merely an ABI test.

The examples do not bundle assets. They expect supported, uncooked standalone
`.uasset`/`.umap` packages supplied by the user, for example synthetic test
fixtures. They do not provide Unreal Editor interoperability. See
[Package compatibility](../Docs/PackageCompatibility.md) for the supported
input and rejection boundary. Every example leaves its input package unchanged.

## Build with just

From the repository root:

```sh
just build-examples
```

This stages a local Debug library install under `build/examples/install/` (no
system-wide install, `sudo` or prior build required), configures `Examples/`
against that prefix with the exported `libuasset::libuasset` target, and emits
the example executables under `build/examples/bin/`. Intermediates live under
`build/examples/library-build/` and `build/examples/build/`. All generated
files stay under `build/examples/`; the library default build/test workflows
are unaffected.

Run an example from the repository root, for example:

```sh
./build/examples/bin/open_metadata path/to/package.uasset
```

## Build against an installed prefix

Configure and build the examples as a standalone consumer project after
installing libuasset to a prefix of your choice:

```sh
cmake -S Examples -B <build-dir> -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH=<install-prefix> \
  -DCMAKE_RUNTIME_OUTPUT_DIRECTORY=<output-dir>
cmake --build <build-dir>
```

The build enables both C11 and C++23. `find_package(libuasset CONFIG REQUIRED)`
resolves the package only through `CMAKE_PREFIX_PATH`; the examples link
`libuasset::libuasset` privately and use no repository-internal paths. See
[Building](../Docs/Building.md),
[Integration](../Docs/Integration.md) and the public headers in
`include/libuasset/` for installation and API details.

## Examples

| Executable | Source | Usage | Purpose |
| --- | --- | --- | --- |
| `open_metadata` | C++23 | `open_metadata <package>` | Open a package and print its summary metadata (version, package flags, table counts and names), using local RAII ownership. |
| `inspect_references` | C++23 | `inspect_references <package>` | List import/export relationships and report reference targets, distinguishing absent references from unsupported ones. |
| `inspect_properties` | C++23 | `inspect_properties <package> <export-index>` | Print the properties of one export, reporting unsupported or absent data explicitly. |
| `edit_property` | C++23 | `edit_property <input-package> <output-package> <export-index> <property-name> <new-string>` | Copy a package, replace one string property on an export, and save the result to a new output package. Refuses to overwrite an existing output path; the input is not modified. |
| `create_package` | C++23 | `create_package <output-package>` | Create a minimal new package at the requested output path. Refuses to overwrite an existing output path. |
| `inspect_blueprint_graph` | C++23 | `inspect_blueprint_graph <package>` | Inspect Blueprint graph objects and report supported graphs as well as absent or unsupported graph data. |
| `inspect_world` | C++23 | `inspect_world <package>` | Inspect world package data and report supported world contents as well as absent or unsupported data. |
| `validate_package` | C11 | `validate_package <package> [--verify-saved-hash]` | Pure-C11 example validating package integrity; with `--verify-saved-hash`, also verify the stored package hash where supported. |

All programs print their findings to standard output and return a non-zero exit
status on invalid arguments, unreadable packages or failed operations.
Reports distinguish absent or unsupported data rather than guessing at
unsupported layouts.
