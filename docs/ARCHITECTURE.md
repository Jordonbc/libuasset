# libuasset architecture

## Baseline audit

Historical pre-refactor tree: 129 flat public headers under `include/libuasset/`
and 392 implementation files directly under `src/`. Historical HEAD snapshot
(historical only, not current counts): 129 public headers, 111 private headers,
281 translation units, 1,040 public functions and 114,941 physical `src/`
lines. These are structural measurements of that baseline tree, not capability
coverage.

`libuasset.h` was 793 lines but was not self-contained: it included `libuasset_validation_policy.h` and
pulled `libuasset_metadata.h` and `libuasset_metadata_sections.h` through
trailing includes. The C ABI implementation mixed simple and advanced entry
points in the same `c_api*.cpp` flat namespace, private C++ headers were
co-located with C ABI adapters, and tests were flat within each CTest label
directory. Several trivial translation units and thin wrappers only existed
because of a generic 800-line source-file rule rather than responsibility
boundaries.

## Target layering

```
include/libuasset/
  libuasset.h                         simple public C API (self-contained, <=800 lines)
  advanced/<domain>/<feature>.h       advanced public C API
src/
  api/simple/                         simple C API adapters
  api/advanced/<domain>/              advanced C API adapters
  api/common/                         shared C-boundary conversion and error helpers
  core/                               shared primitives and algorithm wrappers
  format/                             binary I/O, versioned wire primitives, hashing storage
  package/                            package model, sections, tables, writer, validation
  property/                           property streams, values, containers, text, tagged data
  schema/                             type/schema matching, registries and resolution
  objects/                            native object, object payload and object graph models
  blueprint/                          Blueprint/Kismet wire decoding and encoding
  world/                              world, level, partition and composition support
  assets/                             asset-specific extension readers and writers
  validation/                         layered semantic, dependency and alignment validation
tests/
  <label>/<domain>/                   unit, property, model, extended tests
  c/<domain>/                         C ABI tests
  cpp/<domain>/                       C++ ABI and contract tests
  c/<public_headers>/<domain>/        one C11 self-containment check per public header
  support/<domain>/                   shared fixtures
  integration/, regression/           CTest CLI contract scripts
tools/cli/                            development CLI linked against the static library
```

## Public API rules

- `include/libuasset/libuasset.h` is the complete simple API. It includes only
  `<stddef.h>` and `<stdint.h>`, declares the core types, option structures and
  package workflow, and remains at most 800 physical lines including all
  documentation, comments and whitespace. No extra simple headers, macro
  hiding, compressed formatting or documentation reduction are permitted.
- Advanced headers live under `include/libuasset/advanced/<domain>/` and are
  self-contained: every header directly includes `<libuasset/libuasset.h>`,
  declares its `LU_API` symbols, and includes any sibling advanced type it
  needs. Header guards follow
  `LIBUASSET_ADVANCED_<DOMAIN>_<FEATURE>_H`.
- Public declarations are reviewed for necessity. Simple usage avoids Unreal
  binary-format terms; wire-level codecs, metadata sections, schema registries
  and low-level readers remain in the advanced layer.
- Both API layers translate into the same private `libuasset::` implementation.
  Adapters contain validation, output publication and error conversion only;
  package parsing, codec and writer behavior is never duplicated there.
- The simple typed property queries in `src/api/simple/c_api_properties.cpp` use
private typed-property lookup helpers and the same authoritative export framing
as advanced property discovery; they support only plain inline Bool and exact
Int32 same-size edits.
- C ABI naming is `lu_<subject>_<action>`; C++ types use PascalCase in
  `libuasset::`; internal constants use `G` for file-scope globals and clear
  value names for local constants. `LU_ABI_VERSION` and
  `LU_PACKAGE_INFO_VERSION` remain `1`.

## Dependency direction

```
public C headers
      |
C API adapters (src/api/{simple,advanced,common})
      |
private domain implementation (package/property/schema/objects/blueprint/world/assets/validation)
      |
shared core and format primitives (src/core, src/format)
```

Adapters depend on private domain headers through source-root-qualified paths
(`"package/package.h"`, `"format/binary_io.h"`). Domains own their headers
beside implementation files; cross-domain use relies on declared private
headers rather than duplicated codec logic. Private headers are never
installed and never included by public headers. Third-party types and includes
remain private behind `src/core/` wrappers.

## Organization and ownership

- Files are organized by responsibility, not arbitrary line targets. Small
  artificial fragments and pass-through wrappers are consolidated into their
  owning subsystem (for example the package table reader wrapper was folded
  into `make_header_reader`, the one-line `version_string` definition moved
  into the generated header, the text leaf decoder joined the property value
  leaves unit, and the raw package query joined the stream/package I/O unit).
- New files follow `snake_case` technical-purpose names in the appropriate
  domain directory; tests follow `<name>_tests.cpp` or `.c` so automatic
  discovery and the single dispatcher registry remain authoritative.
- Public header changes are mirrored by matching adapter placement in
  `src/api/`, tests under `tests/c/public_headers/<domain>/`, manifest updates
  when exports change, and documentation updates.
