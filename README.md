# libuasset

C++23 library with a small C ABI and a development CLI for working with
uncooked Unreal Engine package files. Licensed under GPL-3.0.

`libuasset` reads and reserializes uncooked, editor-authored `.uasset`/`.umap`
packages, exposes raw export payload access and selected package mutations, and
recognizes and rejects unsupported inputs (cooked/filtered packages, split
segments, containers, text packages and unversioned package or property
streams). The implementation is derived from the read-only, static-analysis
specifications in `UnrealPackageFormat/Specifications/`. During development it
was also exercised read-only against a corpus of editor-authored Unreal Engine
template packages; repository tests remain self-contained synthetic fixtures
and do not require external assets. See "Verification and limitations" below.

## Supported inputs and rejection boundary

Supported targets are single, self-contained, uncooked editor packages:
`.uasset` (asset) and `.umap` (map). The package file tag may be little-endian
(`0x9E2A83C1`) or byte-swapped (`0xC1832A9E`). Version checks accept
`LegacyFileVersion` in `-9..-1` (with the `0x000000F7` repair), UE4 versions
`214..522`, UE5 versions `0`/absent or `1000..1018`, and licensee version `0`,
subject to the gates implemented in `src/` (the current writer target is UE 5.9:
Legacy `-9`, UE4 `522`, UE5 `1018`, Licensee `0`).

Rejected inputs are classified before any modification:

- Cooked/filtered packages: `PKG_Cooked`, `PKG_FilterEditorOnly`,
  `PKG_LoadUncooked`, `PKG_CookGenerated`, or a positive `DataResourceOffset`
  -> `unsupported-cooked`. Both `-1` and `0` are treated as an absent
  data-resource table and preserved when rewriting source-loaded packages.
- Unversioned property serialization (`PKG_UnversionedProperties`) or all three
  stored global versions zero (unversioned-native) -> `unsupported-unversioned`.
- Split cooked segments `.uexp`, `.ubulk`, `.uptnl`, `.m.ubulk`, including a
  sibling split segment next to a package being opened from a file path ->
  `unsupported-segment`.
- Packaged-game containers `.pak`, `.utoc`, `.ucas`, invalid leading magic, and
  a standalone `.upayload` sidecar -> `unsupported-container`.
- Text structured-archive packages `.utxt` and `.utxtmap` ->
  `unsupported-text-format`.
- Legacy package-level compression fields (`CompressionFlags` nonzero or a
  non-empty `CompressedChunks` array) -> `unsupported-compression`.
- Out-of-range global versions, negative/unsupported known custom-version
  values, and newer known custom-version values -> `unsupported-version`.
  Unknown custom-version GUIDs are preserved with a warning.
- Non-empty Verse cell tables, world tile info on UE4 versions below 522, and
  package trailer version 0 are rejected as `unsupported-operation` rather
  than guessed.

Conversion from unsupported formats is out of scope. For corrupt in-scope
packages, malformed causes are reported separately from unsupported formats.

## Implemented capabilities

### Binary parsing and package coverage

The library implements binary primitives (byte-swapped/little-endian scalars,
`FString`/`FUtf8String`/`FAnsiString`, names, GUIDs, versions) and parses:

- Package summary: file tag, legacy version unpacking/repair, global and custom
  versions, `SavedHash` (UE5 >= 1016) or legacy GUID, `TotalHeaderSize`,
  package name/flags, table/section counts and offsets, generations, engine
  versions, `PackageSource`, chunk ids, preload dependencies, `PayloadTocOffset`
  and `DataResourceOffset`.
- Name, import and export tables, including version-gated entry fields, name
  hash words preserved as stored, script serialization offsets, and basic
  object-graph validation (index bounds, outer chains, duplicate-name
  diagnostics).
- Soft object path table, depends map, soft package reference list, searchable
  names, gatherable text/LocMetadata, package metadata, thumbnails (opaque
  JPEG/PNG payload bytes preserved, not decoded), embedded asset registry data
  including dependency bitsets/extra dependencies, world tile info (UE4=522
  layout), import type hierarchies, preload dependencies, optional offset table
  parsing, and package trailers v1/v2 lookup metadata.
- Indexed package-metadata object keys resolve through the soft-object-path
  table for UE5 >= 1008 (preserving the table index for rewrites). Pre-FMB-192
  modern soft-object-path subpaths use compatibility ANSI/UTF-16 decoding with
  trailing-NUL trimming and preserve the raw subpath wire bytes so legacy
  rewrites remain byte-identical.
- Tagged property streams internally (`src/properties.{h,cpp}`): modern and
  legacy property tags, type-name trees, flags, extensions/root class control,
  value regions, skipped/bool cases, unknown-tag preservation and a
  value-replacement helper. The public C header `<libuasset/libuasset_numeric.h>`
  exposes signed 8/16/32/64-bit integers, unsigned 16/32/64-bit integers and
  IEEE-754 float/double properties. Read/write direct values with
  `lu_numeric_decode` / `lu_numeric_encode`, or edit an existing numeric tag
  in an export with `lu_package_get_numeric_property` /
  `lu_package_set_numeric_property`. Supply the exact tagged-stream range and
  zero-based ordinal; do not guess offsets inside native object data. Writes
  preserve the tag and all unrelated bytes. There is no type conversion,
  container traversal or native object layout discovery.

- To find a top-level property in an already known tagged stream, include
  `<libuasset/libuasset_tagged.h>` and call `lu_package_read_tagged_properties`.
  It validates the whole range once. Use `lu_tagged_property_list_count` and
  `lu_tagged_property_list_get` to get each ordinal, name, root type, array
  index, flags and export-relative byte offsets. Resolve name references with
  `lu_package_resolve_name`, or compare both stored FName components against
  an existing reference. Select a unique match before passing its ordinal to
  the numeric setters; multiple tags can share a name or even the same name
  and array index. Unsupported values are listed, not decoded. Release the
  immutable list with `lu_tagged_property_list_release` and rediscover after
  changing the export layout. Malformed/truncated streams and streams above
  65,536 tags fail without returning a partial list.


- `<libuasset/libuasset_array.h>` reads and writes standard arrays of the
  nine supported numeric scalar types. For a standalone value, the caller
  supplies the element kind and byte order. For a tagged export the library
  requires an explicit scalar inner type in the stored tag, and supports
  modern and non-struct legacy layouts with that type information. An array
  can be queried for count/kind before filling a caller-provided buffer.
  Truncated values, trailing bytes, negative or oversized counts, and
  unsupported tag encodings are rejected. A tagged-array edit can replace
  elements in place, but not change count or kind, so unrelated bytes and
  script offsets stay unchanged. Override records, nested and nonnumeric
  arrays are outside this scope; no type guessing is performed.

Structurally, export payloads are treated as opaque bytes unless the caller
explicitly replaces them or selects a numeric property edit. Object/struct-specific native blocks and Blueprint
bytecode are not decoded.

### Writing and preservation rules

- Packages loaded from memory or a file retain their original bytes and parsed
  sections. A no-op reserialize reproduces the original layout and bytes where
  the parsed sections, offsets, unknown header/tail gaps and hash are
  reproducible; returned results report whether the output was byte-identical
  to the source.
- To declare version streams required by opaque payloads, include
  `<libuasset/libuasset_custom_versions.h>` and call
  `lu_package_declare_custom_version` on a new package before adding its first
  export. Use `lu_package_find_custom_version` to distinguish a missing GUID
  from a stored zero on any package. The declarations do not register a codec,
  change the package target, or make a loaded package's opaque data editable.
- For an unmodified loaded package, the writer first tries to preserve the
  original header layout and tail positions. Same-length export payload edits
  keep sections, offsets and tail placement stable and update the stored
  `SavedHash` (the F6 Modification A test vector).
- Size-changing edits are supported where the layout can be reconstructed
  safely: the test suite covers the single-export F6 Modification B vector.
  Relocation is refused when an offset table is present, when uninterpreted
  nonzero header or tail gap bytes would be dropped, when an unmodified
  opaque export would have to move, or when nonempty opaque pre-bulk/bulk tail
  regions would shift because absolute offsets inside them cannot be rewritten;
  the internal `WriteOptions::allow_opaque_export_relocation` escape hatch is
  false by default, permits both opaque export and opaque tail relocation at
  caller risk, and is not exposed by the C ABI or CLI.
- Loaded packages do not support adding names, imports or exports
  (`unsupported-operation`): index changes cannot be proven safe with opaque
  payloads. Programmatic packages created with `lu_package_create()` can add
  names, imports and exports, are validated against write-time graph/dependency
  invariants even when optional post-write reparse is disabled, and are written
  in a canonical layout.
- `SavedHash` is a 20-byte prefix of the BLAKE3 digest over package bytes from
  offset 0 up to `PayloadTocOffset` (if present) or file size, computed with
  the 20 hash bytes treated as zero. Verification is opt-in on open
  (`verify_saved_hash` / CLI `--verify-hash`); an all-zero stored hash loads
  with a diagnostic warning when not verifying. On write, the hash field is
  zeroed and recomputed over the final output. BLAKE3 is supplied by the
  official C implementation pinned in `third_party/blake3`.
- `lu_package_write_file` writes to a uniquely named, exclusively created
  temporary sibling file (never a fixed predictable name) and atomically
  replaces the destination only after serialization, writing, and close succeed.

### Public C ABI

`include/libuasset/libuasset.h` is the installed C API (usable from C11 and
C++), with `LU_API` visibility/export macros and opaque `lu_package` handles.
It includes `libuasset_metadata.h` and `libuasset_metadata_sections.h`. The API
includes:

- Version/error helpers, struct-size-tagged options and error records:
  `lu_project_name`, `lu_version_string`, `lu_status_name`, `lu_error_clear`,
  `lu_string_release`, `lu_buffer_release`, `lu_open_options_init`,
  `lu_write_options_init` (write verification defaults to on).
- Open/create/release: `lu_package_open_file`, `lu_package_open_memory`,
  `lu_package_create`, `lu_package_release`.
- Summary and table queries: `lu_package_get_info`, name/import/export counts,
  name resolution, import/export entries, raw export payload pointers.
- References, dependencies, soft references/soft object paths, diagnostics and
  validation: `lu_package_classify_reference`,
  `lu_package_resolve_reference`, depends and soft-reference queries,
  `lu_package_diagnostic_count`/`lu_package_get_diagnostic`,
  `lu_package_validate`.
- Extended read-only metadata: `lu_package_get_details`, named section ranges,
  flags decoding, engine versions, GUIDs, generations, custom versions, chunk
  IDs, additional packages, asset registry objects/tags/extra dependencies and
  bitset words, package metadata objects/roots, searchable names, gatherable
  text entries/contexts and path-addressed LocMetadata nodes, thumbnails, world
  tile info/LODs, import type hierarchies/resources, preload dependencies,
  offset-table rows/nested offsets, trailer info/entries, derived export
  `ParentClass`/`GeneratedClass`, and diagnostic details.
- Thumbnail extraction: include `<libuasset/libuasset_thumbnail.h>`. Use
  `lu_package_get_thumbnail_payload` with the same index as
  `lu_package_get_thumbnail` to borrow the encoded bytes (not pixels). A valid
  empty entry succeeds with `NULL, 0`; an absent index is an error. Copy the
  bytes before mutating or releasing the package. There is no image decoder or
  thumbnail replacement API.
- Mutations: `lu_package_set_export_payload` (with script-offset validation),
  `lu_package_set_package_flags` (cooked/unversioned bits rejected), and
  programmatic table additions `lu_package_add_name`, `lu_package_add_import`,
  `lu_package_add_export`.
- Serialization: `lu_package_write_memory` (caller releases via
  `lu_buffer_release`) and `lu_package_write_file`.

Returned `lu_string` values own library-allocated memory and must be released
with `lu_string_release`. Export payload pointers point into package storage
and are invalidated by mutation or release. Failure diagnostics map to the
`lu_status` taxonomy (`unsupported-*`, `malformed-*`, `hash-mismatch`,
`preservation-error`, `unsupported-operation`, etc.).

### CLI

`libuasset-cli` is a development and integration-testing utility exercising
the public C API:

```text
libuasset-cli [options] <package>
libuasset-cli <command> [options] <arguments>

Commands:
  info <package>              Show package metadata (default dashboard)
  names <package>             List name table entries
  imports <package>           List import table entries
  exports <package>           List export table entries
  dependencies <package>      Show dependencies and soft references
  validate <package>          Validate package and show diagnostics
  roundtrip <input> <output>  Reserialize to output and verify reopening

Options:
  --json, -j                  Complete machine-readable JSON output where supported
  --verbose                   Comprehensive metadata details (info/direct path)
  --verify-hash               Verify stored SavedHash when present
  --require-identical         roundtrip: fail if output bytes differ from input
  -h, --help                  Show help
  -V, --version               Show version
```

Supplying a package path directly is equivalent to `info <package>` and emits
the same output. The default `info`/direct view is a compact read-only dashboard
designed for about 80x24: on an interactive terminal it uses restrained ANSI
colour and Unicode box drawing, honours `NO_COLOR`/`TERM=dumb`, adapts to narrow
`COLUMNS`/terminal widths, and omits exhaustive low-level lists. Redirected
output falls back to plain ASCII with no decoration. `--verbose` prints
comprehensive text (all tables, section ranges, metadata objects/tags, registry
bitsets/tags, gatherable text and LocMetadata trees, hierarchies, offset-table
rows, preload dependencies, thumbnails, world tile, trailer, and validation
diagnostics). `--json` emits complete structured metadata with the same
information in machine-readable form.
`names`/`imports`/`exports`/`dependencies` emit arrays/objects in JSON mode.
`validate` prints diagnostics and exits 1 on validation failure (JSON reports
`status`, `verify_hash`, `diagnostics` and optional `error`). `roundtrip`
reserializes with write-time verification, reopens the output with SavedHash
verification, compares input/output bytes, and reports `read`, `write`,
`reopen`, `byte_identical` and `verify_hash`. Input/output paths that alias are
rejected as a usage error.

Exit codes: `0` success (and help/version/no-command usage output), `1`
operation/validation error, `2` usage error (unknown command/option, bad
argument count, aliased roundtrip paths), `3` roundtrip output differed from
input under `--require-identical`. Errors are printed to stderr as
`error [category] section at offset N: message` when available.

## Build, install and test

Requirements: CMake 3.25+, Ninja, a C++23/C11 compiler (GCC, Clang or MSVC),
`clang-format` for `just format`, and optionally `just`. Tests use CTest and
RapidCheck in standalone mode (no GoogleTest, Catch2, vcpkg or Conan).

```sh
just build                      # cmake --preset default && cmake --build --preset default
just build -r                   # Release configure/build via the release presets
just test                       # build, then ctest --preset normal
just format                     # clang-format include/ src/ tools/ tests/
```

Presets: `default` configures Ninja + Debug + `BUILD_TESTING=ON` in `build/`;
`release` configures Ninja + Release + `BUILD_TESTING=ON` in `build-release/`;
`extended` configures `LIBUASSET_ENABLE_EXTENDED_TESTS=ON` in
`build-extended/`. CMake options include `LIBUASSET_BUILD_CLI` (default `ON`),
`LIBUASSET_ENABLE_SANITIZERS` (default `OFF`), `LIBUASSET_ENABLE_EXTENDED_TESTS`
(default `OFF`), `BUILD_SHARED_LIBS` (default `OFF`), and `BUILD_TESTING`.

Production-only build (no test or RapidCheck configuration):

```sh
cmake -S . -B build-no-tests -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-no-tests
```

System packages are used when available: `find_package(blake3 CONFIG QUIET)`
accepts `BLAKE3::blake3` or `blake3` before the pinned FetchContent fallback;
with `BUILD_TESTING=ON`, `find_package(rapidcheck CONFIG QUIET)` is tried before
the pinned RapidCheck FetchContent. Point `CMAKE_PREFIX_PATH` at local installs
when needed. Disable the CLI with `-DLIBUASSET_BUILD_CLI=OFF` (CLI-dependent
integration/regression script tests are then not registered).

Install and consume the CMake package:

```sh
cmake --preset default
cmake --build --preset default
cmake --install build --prefix /tmp/opencode/libuasset-install
# Downstream: find_package(libuasset CONFIG REQUIRED),
# link libuasset::libuasset, set CMAKE_PREFIX_PATH to the install prefix.
```

The install exports `libuasset::libuasset`, public headers (including generated
`version.h`), package config/version files, and the CLI when built. When the
system BLAKE3 target was used, the installed config records
`find_dependency(blake3 CONFIG)`; with the FetchContent path the portable C
objects are embedded and no extra link dependency is required. Build a shared
library with `-DBUILD_SHARED_LIBS=ON` (Windows export macros use
`LIBUASSET_BUILD_SHARED`/`LIBUASSET_EXPORTS`).

### Test suites and labels

CTest labels are `unit`, `integration`, `regression`, `property`, `model` and
opt-in `extended`. Integration includes the C and C++ ABI consumer tests under
`tests/c/` and `tests/cpp/` plus `.cmake` CLI scripts under
`tests/integration/`. Regression covers CLI contract scripts under
`tests/regression/`. Property/model tests use RapidCheck (including synthetic
buffer/record fixtures and package round-trip/mutation/model tests).
The `unit.golden_packages` test also writes the F1/F5/F6 fixture files used by
the CLI regression scripts.

```sh
ctest --preset normal                    # seed=123456789 max_success=100, excludes extended
ctest --preset normal -j 4
ctest --preset normal -L unit            # also integration, regression, property, model
ctest --preset normal -R '^unit.golden_packages$' -V

cmake --preset extended && cmake --build --preset extended && ctest --preset extended
```

RapidCheck reads `RC_PARAMS`. Presets set their own `RC_PARAMS`; to override or
replay, run executables directly or use `ctest --test-dir build` (which inherits
the environment):

```sh
RC_PARAMS="seed=42 max_success=250" ./build/tests/libuasset_property_roundtrip_tests
RC_PARAMS="reproduce=<string printed by RapidCheck>" ./build/tests/libuasset_property_roundtrip_tests
```

Sanitizers: add `-DLIBUASSET_ENABLE_SANITIZERS=ON` when configuring (ASan+UBSan
on GCC/Clang non-Windows, ASan on MSVC; unsupported toolchains warn and ignore
it). Sanitizer runtime libraries must be installed with the toolchain.

## Verification and limitations

- **Synthetic repository tests; real-asset validation was separate.** All
  committed package tests use synthetic fixtures manually built from the
  specification's test vectors (F1, F5, F6, F6 Modification A/B, metadata-rich
  fixtures) and programmatically generated packages; the repository does not
  require or reference any external asset corpus. During development the
  implementation was also exercised read-only against real editor-authored
  Unreal Engine `.uasset`/`.umap` template packages, which exposed the
  implementation discrepancies recorded below. The format specifications
  themselves are static-analysis-only claims for UE 5.9 (repository snapshot
  `57158df66100894d30bfab1ef1050c8ca62b4707`). Do not overclaim full
  compatibility with arbitrary real Unreal assets: semantic export/object
  schemas and proprietary payloads remain opaque.
- **Implementation/specification notes.**
  - `DataResourceOffset`: the specifications describe `-1` as absent and
    rejection of non-negative values. Real UE5 editor packages were observed
    writing `0` for an absent data-resource table. The library treats both
    `-1` and `0` as absent and preserves the raw value on source-loaded
    rewrites (`0` cannot locate a valid table because it is the package summary
    offset); only positive offsets are rejected as `unsupported-cooked`.
    Programmatic packages still write `-1`.
  - Package metadata object keys for UE5 >= 1008 are 4-byte indices into the
    soft-object-path table when that table is non-empty; the writer preserves
    indexed form when the table exists and direct form otherwise.
  - Pre-FMB-192 modern soft-object-path subpaths are decoded with compatibility
    ANSI/UTF-16 rules and raw wire bytes are preserved for byte-identical
    legacy rewrites.
- Synthetic fixtures intentionally leave some evidence missing (for example
  placeholder/zero `SavedHash`, name-hash words, GUIDs and engine versions).
- **Unsupported or intentionally undecoded metadata.** Export payloads are
  opaque bytes (object/struct-specific native blocks, Blueprint bytecode,
  property values beyond the derived `ParentClass`/`GeneratedClass` fields and
  arbitrary semantic property decoding are not exposed); thumbnail image
  payloads and trailer payload bytes are preserved as opaque bytes; legacy
  compressed chunk bodies cannot appear in accepted packages because package
  compression is rejected; cell tables, cooked data-resource tables, split
  segments, containers, encrypted/runtime formats, unversioned serialization
  and text packages are rejected rather than partially decoded; and unknown
  custom-version GUIDs/names are preserved without semantic interpretation.
  Thumbnail image decoding, payload decompression, semantic comparison/merge
  and asset-specific schemas are out of scope.
- **Known format limitations and open research** (see specifications 30 and
  31): cooked packages, split segments, containers, encrypted/runtime formats,
  unversioned properties/packages and text packages are rejection-only.
  Codec decompression (`FCompressedBuffer` Oodle/LZ4/Zlib blocks and legacy
  compressed bulk) is out of scope; trailer payload bytes remain opaque.
  Asset-specific native blocks, `FStaticMeshRenderData` per-LOD details,
  `BasePropertyOverrides` ordering, skeletal mesh/animation/Enhanced Input
  layouts, Blueprint bytecode opcodes/regeneration, legacy pre-`FProperties`
  `UProperty` layouts, pre-324/pre-optimized pin layouts and older World
  Partition descriptor branches are unsupported/preserved opaque or rejected.
  `FText` named-format keys and dynamic delegate payload schemas, registry
  pre-dependency compatibility, some legacy gate ordinals, and World
  Partition MD5/GUID/Base36/cell-hash fixtures remain unresolved. Merge policy
  defaults and semantic comparison/merge tooling are not implemented.
- **Robustness/security:** validation bounds are implemented and property/
  mutation fuzzing exists at the RapidCheck level, but no full adversarial or
  fuzz campaign has been run. `SavedHash` is an integrity check, not an
  authenticity signature. The library is not thread-safe; performance is not
  specified.
- **Platforms/toolchains:** Linux GCC/Clang builds and normal/extended tests
  were exercised during development; Windows/MSVC has not been tested. A
  sanitizer build compiled but GCC ASan runtime linking was unavailable in this
  environment because `libasan.so.8.0.0` was missing, so sanitizer runtime
  execution is unverified.
- **Testing dependencies** are confined to `tests/` and never linked by
  production targets; see `third_party/README.md` for BLAKE3 and RapidCheck
  pins and acquisition policy.

## Layout

- `include/libuasset/` - public C ABI header and generated `version.h`
- `src/` - library implementation (binary I/O, versioning, summary, tables,
  sections, properties, validation, writer, C ABI modules, BLAKE3 wrapper)
- `tools/cli/` - `libuasset-cli`
- `cmake/` - version/config templates
- `third_party/` - dependency integration and policy (`blake3`, `rapidcheck`)
- `tests/` - unit, ABI (C/C++), integration/regression scripts, property,
  model, extended tests and synthetic support fixtures
- `UnrealPackageFormat/` - read-only format specifications (not modified by
  this project)
