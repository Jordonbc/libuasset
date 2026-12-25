# libuasset

Standalone C++23 library for uncooked Unreal Engine package files. Its supported
consumer interface is the installed C ABI, callable from C11 and C++. The
development CLI exercises that API. Licensed under GPL-3.0.

`libuasset` reads and reserializes uncooked, editor-authored `.uasset`/`.umap`
packages, exposes raw export payload access and selected package mutations, and
recognizes and rejects unsupported inputs (cooked/filtered packages, split
segments, containers, text packages and unversioned package or property
streams). [Implementation status](IMPLEMENTATION_STATUS.md) maps supported
operations to source and tests. The private format reference set is not bundled
with the repository, and the tests use only self-contained synthetic fixtures.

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
  names, gatherable text/LocMetadata (with `PKG_FilterEditorOnly`/dev-notes
  gating), package metadata, thumbnails (opaque JPEG/PNG payload bytes
  preserved, not decoded), embedded asset registry data including dependency
  bitsets/extra dependencies, world tile info (UE4=522 layout), import type
  hierarchies, preload dependencies, optional offset table parsing (including
  public primary/overflow block-range accessors), and package trailers v1/v2
  lookup metadata with version-specific v1 header-capacity validation and v0
  decline.
- Indexed package-metadata object keys resolve through the soft-object-path
  table for UE5 >= 1008 (preserving the table index for rewrites). Pre-FMB-192
  modern soft-object-path subpaths use compatibility ANSI/UTF-16 decoding with
  trailing-NUL trimming and preserve the raw subpath wire bytes so legacy
  rewrites remain byte-identical.
- Tagged property streams internally (`src/property/properties.{h,cpp}`): modern and
  legacy property tags, type-name trees, flags, extensions/root class control,
  value regions, skipped/bool cases, unknown-tag preservation and a
  value-replacement helper. The public C header `<libuasset/advanced/property/numeric.h>`
  exposes signed 8/16/32/64-bit integers, unsigned 16/32/64-bit integers and
  IEEE-754 float/double properties. Read/write direct values with
  `lu_numeric_decode` / `lu_numeric_encode`, or edit an existing numeric tag
  in an export with `lu_package_get_numeric_property` /
  `lu_package_set_numeric_property`. These APIs take an exact tagged-stream
  range and zero-based ordinal; they can use the frame returned by export
  discovery below. Writes preserve the tag and all unrelated bytes. There
  is no type conversion or arbitrary native layout discovery.

- To find a top-level property in an already known tagged stream, include
  `<libuasset/advanced/property/tagged.h>` and call `lu_package_read_tagged_properties`.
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

- `<libuasset/advanced/property/bool.h>` reads and writes direct one-byte booleans and
  existing modern or legacy tagged `BoolProperty` values. A same-size edit
  changes just `BoolTrue` or the legacy `BoolVal`; a skipped tag is not false.
- `<libuasset/advanced/property/name_property.h>` reads and writes exact eight-byte
  `NameProperty` values through the existing package name table. `None` and
  the signed instance number are preserved; edits never insert or reindex
  names or resize the value.
- `<libuasset/advanced/property/enum_property.h>` distinguishes a plain one-byte
  `ByteProperty`, an enum-backed `ByteProperty` FName and a strong
  `EnumProperty` FName in supported modern/legacy tags. The paired
  `lu_package_get_byte_property` / `lu_package_set_byte_property` and
  `lu_package_get_enum_property` / `lu_package_set_enum_property` functions
  preserve the tag, neighboring bytes and name table. Stored names are not
  enum-membership or numeric-resolution results.
- `<libuasset/advanced/property/fstring.h>` decodes and encodes a single exact
  FString value without character set conversion. It preserves ANSI bytes,
  UTF-16 code units and legacy empty forms; new empty values are canonical.
  Use `lu_package_get_fstring_property` and `lu_package_set_fstring_property`
  for a tagged `StrProperty`. An edit requires the same encoded byte length
  and preserves the enclosing tag and neighboring bytes. The separate
  `lu_package_resize_fstring_property` is opt-in: it requires an exact
  ordinary UObject frame with authoritative script bounds, no opaque prefix
  or tail, supported siblings, a verified GUID annotation and the existing
  writer's preservation checks. It updates the value, tag Size and script end;
  refusal leaves the original export unchanged.
- `<libuasset/advanced/property/compact_string.h>` supports modern counted
  `Utf8StrProperty` and `AnsiStrProperty` bytes with no added terminator.
  UTF-8 is validated and ANSI preserved raw. Only same-width, same-encoding
  tagged writes are supported.
- `<libuasset/advanced/property/ftext.h>` provides FText Base, None and Table
readers plus decode/encode helpers. Its stored `None` subset reads only explicit stored `None`
  history from a bounded tagged `TextProperty` (UE4 file version 368 or
  newer). With stored Dev-Editor custom version 32 or newer it reads a
  four-byte presence marker and, when present, a lossless invariant
  FString. Older or missing versions have no marker. Pass the verified
  range and ordinal to `lu_package_get_ftext_none`; inspect fields with
  `lu_ftext_none_get_view` and release with `lu_ftext_none_release`.
  `lu_package_set_ftext_none_string` changes only an already-present
  string of the same encoded width. This subset does not resolve localization,
  synthesize missing strings, or interpret other FText histories.
- `<libuasset/advanced/property/array.h>` reads and writes standard arrays of the
  nine supported numeric scalar types. For a standalone value, the caller
  supplies the element kind and byte order. For a tagged export the library
  requires an explicit scalar inner type in the stored tag, and supports
  modern and non-struct legacy layouts with that type information. An array
  can be queried for count/kind before filling a caller-provided buffer.
  Truncated values, trailing bytes, negative or oversized counts, and
  unsupported tag encodings are rejected. A tagged-array edit can replace
  elements in place, but not change count or kind, so unrelated bytes and
  script offsets stay unchanged. Override records, nested and nonnumeric
  arrays are outside this API's scope; no type guessing is performed.
- `<libuasset/advanced/property/containers.h>` reads an immutable ordered tree for
  modern tagged arrays, sets, maps and optionals with supported numeric
  leaves. Call `lu_package_read_numeric_container` with a verified stream
  range and tag ordinal. `lu_package_set_numeric_container_leaf` can change a
  same-width leaf not used as a key, set element or removal. Legacy and
  override forms, nonnumeric leaves and topology changes are not supported
  by this numeric-only API.
- `<libuasset/advanced/property/fixed_containers.h>` uses the same modern container
  grammar and adds direct one-byte Bool and package-backed FName leaves.
  Use `lu_package_read_fixed_container` with a verified stream range and
  tag ordinal, then `lu_package_set_fixed_container_leaf` for a same-width
  non-identity leaf. A nested Bool is not the optional's own presence marker.
  This API never changes record topology, adds names or coerces values.
- `<libuasset/advanced/property/string_containers.h>` extends that narrow modern
  container model with exact ANSI/UTF-16/legacy-empty FString leaves. An
  immutable snapshot owns the returned wire spans; the setter requires the
  existing raw form and length, and refuses edits to identity-bearing nodes.
  A snapshot accepts at most 8,192 FString leaves and 4 MiB of their encoded
  bytes; the broader framing limits still apply.
- `<libuasset/advanced/property/transform.h>` reads present `Rotation`, `Translation`
  and `Scale3D` members of known legacy and modern tagged `Transform` and
  `Transform3f` values. It can edit one present
  same-size member, leaving omitted fields absent and preserving unknown
  fields. It does not decode arbitrary native `FTransform` blobs or infer
  defaults.

- `<libuasset/advanced/property/tagged_native.h>` reads and replaces proven modern
  native Vector/Vector3f, Quat/Quat4f, Matrix/Matrix44f and Box/Box3f
  properties by ordinal. Stored archive version and byte order select
  the existing fixed-width layout; replacement keeps the same type and
  width. Its fixed-core accessors also recognize exact modern native Guid,
  Color, DateTime, Timespan and FrameNumber tags with the same preservation
  rules.
- `<libuasset/advanced/property/object_reference_property.h>` reads validated
  `ObjectProperty`, `WeakObjectProperty` and `LazyObjectProperty` package
  indices in a proven tagged range from stock UE5.9 editor packages
  (legacy -9, UE4 522, UE5 1018, licensee 0). Use
  `lu_package_get_object_ref_property` with the exact range and tag ordinal;
  it reports null, local export, or import and the zero-based table entry.
  `lu_package_set_object_ref_property` can replace the four bytes with an
  existing same-package index or null for hard/weak tags. For a lazy tag
  it can only clear the index or leave it unchanged. The caller remains
  responsible for target class compatibility; these APIs do not resolve
  external objects, edit GUID annotations or add table entries. Check each
  result and write/reopen the package through the normal writer. Historical
  type tags and unrecognized framing remain opaque.
- `<libuasset/advanced/property/soft_path_property.h>` reads proven modern inline
  soft object paths and exact indices into a validated enabled path table.
  Indexed versus inline selection is driven by the package summary count
  matching the parsed table entries, not a duplicate UE5 version gate.
  It keeps both stored FNames separate and the UTF-8 subpath counted. Direct
  native reads require UE5 object version 1007 and Fortnite main 193; tagged
  reads require complete type names (1012+). The exact modern plain
  `SoftObjectProperty` has two scoped setters: pass an existing table
  index to `lu_package_set_soft_path_property_index`, or update an asset
  name and same-width counted UTF-8 bytes with
  `lu_package_set_soft_path_property_inline` when the table is empty.
  Both keep the original non-null package identity and dependency data.
  They do not reorder or insert table entries, mutate the native struct,
  change package targets, or fall back to unverified legacy encodings.
- `<libuasset/advanced/package/top_level_path.h>` reads exact modern nested
  `FTopLevelAssetPath`. The presence mask distinguishes an omitted or skipped
  component from a present None. No path is synthesized and no bytes are
  edited.

Export payloads otherwise remain opaque. Known bounded values can be edited
without decoding the enclosing native object. General native object schemas
and Blueprint bytecode are not decoded.

### Discover properties from an export index

Include `<libuasset/advanced/property/object_properties.h>`, open the package with
`lu_package_open_file` or `lu_package_open_memory`, and select a zero-based
export index. Call
`lu_package_read_export_properties(package, export_index, &frame, &list, &error)`
using a `lu_object_property_frame` and a `lu_tagged_property_list *`. No byte
offset or tag-layout guess is needed. Use `lu_tagged_property_list_count` and
`lu_tagged_property_list_get` to select a unique property ordinal, then pass
`&frame.stream` and that ordinal to the supported typed API. Release the
snapshot with `lu_tagged_property_list_release` and rediscover after a layout
change. For a local class export, discovery recognizes native Class and
BlueprintGeneratedClass links only when the stored import names agree with
the resolved path. A matching displayed path alone is not enough.

Discovery requires a supported uncooked versioned UObject and authoritative
script bounds (UE5 object version 1010 or newer). It respects the 1011 root
control and 1012 complete-type-name gates, and validates the ordinary
object's lazy GUID annotation after the exact `None` terminator. Supported
class-default objects have no such annotation. A valid None-only stream
returns an empty list.

There is one offset-free legacy case: UE5 object versions 1000–1009,
an ordinary exact native `CoreUObject.Object` with verified import identity,
and a base-level stream that starts at byte zero and consumes the entire
export including its lazy GUID annotation. This fallback does not apply to
derived classes, class-default objects, UE4 or newer exports with missing
bounds. Exact UClass, unproven framing and malformed streams do not yield
a list. The API never scans native bytes, tries alternate layouts or
reconstructs an object schema/default values.

For an exact native UClass, `lu_package_get_uclass_native_prefix` verifies
the base lazy GUID annotation at byte zero and returns the start of the
opaque native tail. It supplies no reflected property list and does not
interpret UField/UStruct/UClass fields or prove derived class framing.

For top-level fixed numeric, Bool and Name values that have a matching stored
tag, `<libuasset/advanced/property/scalar_property.h>` adds automatic typed read and
same-width edit by export index and property ordinal. Get a copied typed
value with `lu_scalar_property_snapshot_get_info` and pass a replacement
of that same kind with the snapshot to `lu_package_set_export_scalar`.
The opaque snapshot binds the edit to the originating live package and the
exact encoded tag header and value. A different owner or changed header/value
is refused. Use the normal writer to save, then release the snapshot with
`lu_scalar_property_snapshot_release`. This does not make the package
safe for concurrent use. Unsupported types stay enumerable, not guessed,
and no defaults are synthesized.

### Author recursive container values

Include `<libuasset/advanced/property/container_write.h>` and call
`lu_encode_container_value` to encode a **bare** standard modern Array or
Optional value (complete-type-name tags, UE5 object version 1012 or newer).
Supply the exact outer-to-inner type sequence and the values in depth-first order. For example, a present `Optional<Array<IntProperty>>` with
one element:

```c
const lu_container_write_schema_step schema[] = {
    {LU_FIXED_CONTAINER_OPTIONAL, 0},
    {LU_FIXED_CONTAINER_ARRAY, 0},
    {LU_FIXED_CONTAINER_NUMERIC, LU_NUMERIC_INT32}
};
const lu_container_write_node nodes[] = {
    {.kind = LU_FIXED_CONTAINER_OPTIONAL, .child_count = 1},
    {.kind = LU_FIXED_CONTAINER_ARRAY, .child_count = 1},
    {.kind = LU_FIXED_CONTAINER_NUMERIC,
     .value.numeric = {.kind = LU_NUMERIC_INT32, .value.i32 = 42}}
};
uint8_t* wire = NULL;
size_t size = 0;
lu_status status = lu_encode_container_value(schema, 3, nodes, 3,
                                             0, NULL, &wire, &size, NULL);
if (status == LU_OK) {
    /* Use the size bytes under a matching standard modern tag. */
    lu_buffer_release(wire);
}
```

The leaves can be exact numeric, bare Bool, package-backed FName, or raw
FString values. For FName, pass the package that owns the existing names in
the requested byte order. An optional's four-byte presence marker and a
one-byte Bool leaf are separate encodings. Empty arrays and unset optionals
are valid; extra nodes, wrong leaf kinds, malformed fields and values over
the API's bounds fail without changing the outputs. The result contains no
tag or terminator. This API does not insert tags, edit loaded packages, or
author Map, Set, legacy or override forms. The synthetic C11 test
`integration.c.property.container_write` checks both byte orders and constructs,
saves, reopens and replays a matching tagged value through the public ABI.

### Writing and preservation rules

For authoring and reading a stored export script range, use exactly
`(0, 0)` for absent or `0 <= start < end <= payload size` for a real
span. UE5 object versions before 1010 cannot represent a nonzero span.
Public export addition uses the package version, not a caller-supplied
presence flag. The writer does not infer ranges for arbitrary edits.

- Packages loaded from memory or a file retain their original bytes and parsed
  sections. A no-op reserialize reproduces the original layout and bytes where
  the parsed sections, offsets, unknown header/tail gaps and hash are
  reproducible; returned results report whether the output was byte-identical
  to the source.
- To declare version streams required by opaque payloads, include
  `<libuasset/advanced/package/custom_versions.h>` and call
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
  A size-changing edit can preserve a primary-only SPOT table with
  independently validated, unchanged name/import spans. A single `uexp`
  row can be retargeted only when it exactly describes the one whole
  replaced export and no prefix, bulk or trailer complicates that layout.
  A separate path can shrink one eligible export in place without moving
  any later payloads or the end tag; it zero-fills the freed slot bytes.
  That path does not grow into gaps or relocate bulk/trailer/offset data.
  For a loaded stock UE5.9 package (UE4 522 / UE5 1018, licensee 0) with
  contiguous, completely understood editor layout, a single growing plain
  native UObject export can shift later proved native UObject exports. The
  writer validates the complete old and new tagged frames and adjusts export
  offsets and the body end without changing unrelated header or export bytes.
  This is available through the tagged-value edit workflow; extra sections,
  SPOT, bulk, trailers, gaps, or unknown/native serializer tails cannot use it.
  Other size-changing edits are refused if unknown offset rows, opaque bytes,
  or embedded offsets could be lost or moved unsafely. An internal
  opaque-relocation override is off by default and is not a C ABI or CLI option.
- Loaded packages do not support adding names, imports or exports
  (`unsupported-operation`): index changes cannot be proven safe with opaque
  payloads. Programmatic packages created with `lu_package_create()` can add
  names, imports and exports, are validated against write-time graph/dependency
  invariants even when optional post-write reparse is disabled, and are written
  in a canonical layout.
- Leave `TemplateIndex` zero on freshly authored uncooked exports, including
  versions before UE4 object version 508 where the field is not stored.
  Existing stored values can be preserved when reading and rewriting a
  package; they do not resolve archetype defaults.
- `SavedHash` is a 20-byte prefix of the BLAKE3 digest over package bytes from
  offset 0 up to `PayloadTocOffset` (if present) or file size, computed with
  the 20 hash bytes treated as zero. Verification is opt-in on open
  (`verify_saved_hash` / CLI `--verify-hash`); an all-zero stored hash loads
  with a diagnostic warning when not verifying. Layered validation reports can
  also optionally verify coverage/digest via `lu_package_validate_layers_with_options`
  (default disabled) and report `lu_saved_hash_state` (`ABSENT`/`UNVERIFIED`/
  `VERIFIED`/`MISMATCH`/`INVALID`/`UNSUPPORTED`) through
  `lu_validation_report_saved_hash_info`; mismatch/invalid bounds add a
  structural finding. On write, the hash field is zeroed and recomputed over the
  final output. BLAKE3 is supplied by the official C implementation pinned in
  `third_party/blake3`.
- `lu_package_write_file` writes to a uniquely named, exclusively created
  temporary sibling file (never a fixed predictable name) and atomically
  replaces the destination only after serialization, writing, and close succeed.

#### Reconstruct an existing tagged value

Discover the authoritative ordinary UObject export with
`lu_package_read_export_properties` and identify the target's zero-based
ordinal. Include `<libuasset/advanced/property/tagged_edit.h>` and call
`lu_package_prepare_tagged_value_edit` to capture its exact original tag and
value in an owned snapshot. The optional
`lu_tagged_value_edit_get_original_value` accessor returns the old value
without its tag. Pass complete replacement value bytes in the package's byte
order to `lu_package_apply_tagged_value_edit` on the originating live package.
For an Array/Optional value, `lu_encode_container_value` can supply the detached
bytes; the apply step still checks them against the real tag schema. Closing and reopening invalidates the edit even if the same address is reused;
the captured bytes remain readable. Release the snapshot with `lu_tagged_value_edit_release` and rediscover.
Use the normal writer to save.

The library verifies the actual type and old bytes, updates the tag Size and
export script end when needed, and preserves sibling, None and lazy GUID bytes.
Current targets are plain FString, numeric and FName values in UE5 >= 1010,
plus modern bare Array/Optional trees with FString, numeric, Bool or FName leaves.

A modern ordinary, non-built-in StructProperty in UE5 >= 1012 can also be
replaced at the same size. Encode the detached body with
`lu_package_encode_tagged_struct_value` and keep the same ordered fields,
complete types, array occurrences and GUIDs. Supported fields for this edit
are fixed numeric, inline Bool, FName and recursively ordinary tagged structs.
The selected struct must be fully understood; unrelated length-framed top-level
sibling bytes are kept unchanged, including opaque values. Existing header,
export and tail positions must stay fixed. This edit does not insert, remove,
retype or resize fields, infer defaults, or interpret native/opaque struct data.

A changed snapshot, opaque export prefix or tail, or unsafe writer plan is
refused without changing the package. An edit never writes a file itself.
Other supported value edits keep their existing placement and unknown-sibling
rules; no edit is permission to shift opaque bytes.

The C11 file regression and opposite-byte-order wire regression use synthetic
fixtures. They cover growth/shrink, stale-value and type guards, exact
siblings/annotation, hash-checked reopen and refusal to move a later opaque
export. The same-size struct regression exercises both byte orders, opaque
top-level sibling preservation and rollback on stale, incompatible or unsafe
edits. Unreal Editor interoperability is not established by these tests.

#### Opt in to a primary SPOT on a fresh package

To emit the optional offset index on a new stock UE5.9 editor package, include
`<libuasset/advanced/package/offset_table.h>` and call
`lu_package_set_primary_offset_table(package, 1, &error)` before writing.
Check the status, then use the ordinary memory or file writer. The writer
aligns the primary table, packs its location into the summary, and derives
each nonempty standard row from the bytes it writes. Unused slots are zero.
Existing callers get no table by default, and passing `0` turns it off again
before writing a new package.

This API does not alter a loaded package's table or authorize size-changing
edits across its other header rows after reopening. It does not create
overflow/bulk rows or support cooked, unversioned or other version targets.
`unit.package.primary_spot_authoring` checks both byte orders, exact rows and boundaries,
hash-verified reopening, unchanged defaults and refusal without output. This
uses synthetic packages, not an Unreal Editor interoperability test.

### Public C ABI

`<libuasset/libuasset.h>` is the single self-contained simple C API header
(under 800 physical lines). It includes only standard C headers and exposes
the ordinary package workflow: options, open/create/release, summary and table
queries, references and dependencies, diagnostics, validation, supported
mutations, safe table appends and serialization, together with `lu_error`,
`lu_string`, `lu_name_ref`, option structures and the opaque `lu_package`
handle. It declares `lu_validation_mode` and open/write options directly.

### Simple typed property workflow

The simple API can open a package (`lu_package_open_file` or
`lu_package_open_memory`), locate an export by canonical path
(`lu_package_find_export_by_path`) or resolve one from its index
(`lu_package_get_export_path`), enumerate top-level property tags by zero-based
ordinal (`lu_package_property_count`, `lu_package_get_property_name`), read or
edit plain inline `BoolProperty` values as 0/1
(`lu_package_get_property_bool` / `lu_package_set_property_bool`) and exact
plain `IntProperty` values (`lu_package_get_property_int32` /
`lu_package_set_property_int32`), then save with `lu_package_write_memory` or
`lu_package_write_file` and reopen to observe the change. Property names are
owned `lu_string` values released with `lu_string_release`; accept zero-based
ordinals from the count/name enumeration. Framing follows the same
authoritative object rules as `lu_package_read_export_properties`: UE5 object
version 1010+ requires a nonempty authoritative script range and known UObject
framing; versions 1000–1009 accept only an ordinary exact native
`CoreUObject.Object` using its complete base layout. These edits are same-size
in-place value changes only (they do not resize strings, move offsets or
rearrange bytes), and unsupported framing or mismatched property types fail
without changing the package.

Specialist and low-level APIs live under
`<libuasset/advanced/<domain>/>` (`package`, `property`, `schema`, `objects`,
`blueprint`, `world`, `assets`, `validation`). Each advanced header is
self-contained, starts with `<libuasset/libuasset.h>`, and is installed with
the mirror `src/api/advanced/<domain>/` implementation hierarchy. Include the
feature-specific advanced headers explicitly for codecs, metadata sections and
property discovery. Internal C++ headers and the development CLI are not
consumer interfaces. The simple API includes:

- Version/error helpers, struct-size-tagged options and error records:
  `lu_project_name`, `lu_version_string`, `lu_status_name`, `lu_error_clear`,
  `lu_string_release`, `lu_buffer_release`, `lu_open_options_init`,
  `lu_write_options_init` (write verification defaults to on). Custom-version
  failures populate appended `lu_error` key-word/stored/bound fields; package
  diagnostics expose the same context through appended `lu_diagnostic_info`
  fields.
- Validation policy (`lu_validation_mode` in `<libuasset/libuasset.h>`):
  `lu_validation_mode` selects lenient (default), strict or warning-suppression
  semantic validation on `lu_open_options` and `lu_validation_report_options`.
  Strict mode escalates semantic anomalies to structured errors, rejects
  non-negative `DataResourceOffset` (including `0`, documented as a lenient
  compatibility exception), and runs consistency checks during open; suppress
  mode retains findings internally while hiding semantic warnings from
  diagnostics and reports.
- Offset-table row and physical-range validation rejects inconsistent row
  spans and primary/overflow table ranges overlapping header sections,
  exports, the end tag, trailer or each other on open, layered validation and
  write. Export `ClassIndex == 0` is accepted only for a resolved UClass object
  class; `.bin` asset-registry sidecars are rejected by extension.
- Open/create/release: `lu_package_open_file`, `lu_package_open_memory`,
  `lu_package_create`, `lu_package_release`.
- Summary and table queries: `lu_package_get_info`, name/import/export counts,
  name resolution, import/export entries, raw export payload pointers, and
canonical path queries `lu_package_get_export_path` and
`lu_package_find_export_by_path` (ASCII case-insensitive matching without
redirects or external loading); `lu_object_paths_equal` compares canonical
paths.
- References, dependencies, soft references/soft object paths, diagnostics and
  validation: `lu_package_classify_reference`,
  `lu_package_resolve_reference`, depends and soft-reference queries,
  `lu_package_diagnostic_count`/`lu_package_get_diagnostic`,
  `lu_package_validate`.
- For selective reads, `<libuasset/advanced/package/section_inspection.h>` provides
  `lu_package_inspection_open_memory`. It always parses the summary and can
  select names, imports, exports, the depends map, preload dependencies,
  soft package references, soft object paths, searchable names, import type
  hierarchies, gatherable text, package metadata, world tile info, thumbnails,
  asset registry data, offset-table rows/block ranges and trailer metadata.
  Validation dependencies are included automatically. Release the immutable snapshot with `lu_package_inspection_release`. It does
  not verify SavedHash or validate unselected tables/export bodies; use a full
  open for package-wide validation and SavedHash verification.
- `<libuasset/advanced/package/metadata_views.h>` provides borrowed string views such
  as `lu_package_get_name_view`. Read the stored ANSI or UTF-16 units before
  mutating or releasing the package. Do not free the borrowed pointers.
- `<libuasset/advanced/package/capabilities.h>` exposes `lu_library_get_capabilities`
  with package, section, property-type and structure feature masks (including
  `LU_CAP_PACKAGE_EDITOR_BULK_VALIDATION`, `LU_CAP_PACKAGE_VALIDATION_SAVED_HASH`,
  `LU_CAP_PACKAGE_VALIDATION_MODES`,
  `LU_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION`,
  `LU_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION`,
  `LU_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT`,
  `LU_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS`,
  `LU_CAP_PACKAGE_WORLD_VALIDATION`, `LU_CAP_PROPERTY_MULTICAST_COMPACTION`,
  `LU_CAP_PROPERTY_ARRAY_INDEX_VALIDATION`,
  `LU_CAP_PROPERTY_EXPECTED_STRUCT_GUID`,
  `LU_CAP_PROPERTY_LWC_VALUE_WIDENING`, and the extended
  `LU_CAP_STRUCT_*` world/level/identity bits), compiled default limits
  (`max_name_characters`, `max_section_entries`, `max_metadata_entries`,
  `max_property_depth`) and version ranges. The `lu_capabilities` structure
  grew, so positional initializers need recompiling. `LU_ABI_VERSION` and
  `LU_PACKAGE_INFO_VERSION` remain `1`; capability bits are maintained
  independently of version numbers.
- `<libuasset/advanced/package/limits.h>` adds `max_value_nodes` and `max_value_depth`
  to `lu_parse_limits` (defaults 65,536 and 64). Limits are copied into the
  opened package and remain active for package-bound parsing/decoding,
  including property values, FText, schema, DataTable, Blueprint, animation,
  world and asset readers; legacy `struct_size` values through
  `max_metadata_entries` are accepted with the appended fields defaulted, and
  oversized values are clamped safely.
- `<libuasset/advanced/property/cdo_properties.h>` resolves CDO tagged bodies against a
  caller schema/default context (`lu_package_resolve_cdo_properties`) and
  exposes frame boundaries; `<libuasset/advanced/property/property_delta.h>` adds
  save-context filtering/classification and filtered-tag conflict reporting.
  `<libuasset/advanced/objects/object_graph.h>` adds duplicate-archive UFunction graph
  scanning with `FirstPropertyToInit` edges.
- Extended world/level readers: `<libuasset/advanced/world/world_levels.h>` adds
  ULevel reflected members and `UWorld::Layers`; `<libuasset/advanced/world/world_partition.h>`
  adds `AActor::IsMainPackageActor`, packaging-scheme policy and structured
  `FLevelInstanceID`; `<libuasset/advanced/world/world_partition_runtime.h>` adds
  named runtime-cell properties and spatial-hash grid configuration;
  `<libuasset/advanced/world/world_validation.h>` adds in-package level-instance
  GUID uniqueness and world-composition consistency reports;
  `<libuasset/advanced/world/world_partition_validation.h>` adds
  `lu_package_validate_ofpa_external_packages`, which uses a caller existence
  probe to validate discovered OFPA external actor package references across
  imports, soft package references, soft object paths and actor descriptors and
  reports deduplicated missing dependencies without opening external packages or
  files.
- Property/struct additions: tagged native float/core reads and same-width edits
  cover Vector2D/2f, Vector4/4f, LinearColor, IntPoint/IntVector/IntVector4 and
  Rotator aliases; pre-LWC float core struct fields widen to double semantic
  leaves; schema matching supports expected custom struct GUIDs and enforces
  `ArrayIndex < ArrayDim`; multicast delegate decoding applies load-time
  compaction and releases removed payload text.
- Additional read-only metadata and diagnostics headers include
  `<libuasset/advanced/package/summary_metadata.h>` (raw stored summary metadata),
  `<libuasset/advanced/package/name_table.h>` (version-gated duplicate groups, stored
  hash words and empty/`None` entries), `<libuasset/advanced/package/export_prefix.h>`
  (export tagged-prefix detection), `<libuasset/advanced/package/binary_primitives.h>`
  (version-layout and packed-integer decoding),
  `<libuasset/advanced/package/string_validation.h>` (FString/UTF-8 wire validation),
  `<libuasset/advanced/package/alignment_inspection.h>` (alignment/padding spans and
  validation), `<libuasset/advanced/validation/semantic_validation.h>`,
  `<libuasset/advanced/validation/dependency_validation.h>`,
  `<libuasset/advanced/world/world_ownership_validation.h>` and
  `<libuasset/advanced/validation/validation_report.h>` (layered structural, semantic,
  dependency, ownership and compatibility diagnostics, optionally including
  value-snapshot diagnostics and opt-in SavedHash verification/state reporting
  through `lu_package_validate_layers_with_options`,
  `lu_validation_report_options_init`, `lu_saved_hash_state` and
  `lu_validation_report_saved_hash_info`). These readers never mutate stored
  bytes.
- Decoded asset and structure readers also include
  `<libuasset/advanced/blueprint/animation_blueprint.h>` (animation Blueprint reflected
  fields and target skeleton),
  `<libuasset/advanced/assets/animation_sequence_bounds.h>` (compressed animation
  stream/bulk/codec-tail boundaries),
  `<libuasset/advanced/assets/data_table_inspection.h>` and
  `<libuasset/advanced/assets/data_table.h>` (DataTable fields, raw/typed rows,
  caller-schema row values and `lu_package_decode_data_table_row_values_resolved`,
  which resolves and validates package-local `UScriptStruct` RowStruct schemas,
  local inherited `SuperStruct` chains and nested `StructProperty` schemas;
  cross-package RowStruct imports remain unresolved without external package
  context),
  `<libuasset/advanced/assets/data_asset.h>` (DataAsset/
  PrimaryDataAsset composition and tagged spans),
  `<libuasset/advanced/assets/audio_assets.h>`,
  `<libuasset/advanced/assets/texture_readers.h>` (including best-effort
  schema-anchored `FEditorBulkData` Source prefix/flags/offset/payload
  size/content id and matching trailer lookup index when the Source span is
  exactly one recognized record; payloads are never copied or decoded),
  `<libuasset/advanced/assets/static_mesh_reader.h>`, `<libuasset/advanced/assets/umg.h>`,
  `<libuasset/advanced/assets/ai_input_assets.h>`,
  `<libuasset/advanced/assets/material_asset_readers.h>`,
  `<libuasset/advanced/package/asset_preservation.h>` (read-only asset preservation
  report), `<libuasset/advanced/world/world_partition_registry.h>` (package-local
  ActorMetaData/ActorMetaDataClass discovery),
  `<libuasset/advanced/world/world_actor_members.h>` (actor/component member
  arrays), `<libuasset/advanced/world/world_levels.h>`,
  `<libuasset/advanced/property/tagged_stock_struct.h>` (schema-less tagged stock
  classification) and `<libuasset/advanced/property/struct_property_diagnostics.h>`
  (struct redirect/mismatch/fallback diagnostics with raw preservation).
  Unspecified native layouts remain opaque or rejected as documented below.
- Dedicated decoded value readers include `<libuasset/advanced/assets/asset_animation.h>`
  (compressed-animation framing, track pairs and DDC/non-DDC curve names),
  `<libuasset/advanced/property/frame_time.h>` (frame rate, time, qualified time and
  timecode), `<libuasset/advanced/property/property_types.h>` (type-descriptor names and
  aliases), `<libuasset/advanced/property/container_values.h>` (schema-driven container
  value decoding), `<libuasset/advanced/property/tagged_bounds.h>` (tagged Box2D and
  BoxSphereBounds layouts), `<libuasset/advanced/world/world_semantics.h>`
  (World Partition vs ordinary world classification),
  `<libuasset/advanced/property/enum_property.h>` (stored enum values and
  caller-supplied member/bitfield resolution; `lu_value_decode_options` with
  `lu_value_enum_schema_resolver` and `LU_VALUE_FLAG_ENUM_RESOLVED` extend
  snapshot decode and `lu_package_decode_property_value_as_with_options`
  conversion, while unsigned 64-bit values above `INT64_MAX` remain
  unrepresentable), `<libuasset/advanced/package/asset_registry.h>` (effective
  used-in-game defaults), `<libuasset/advanced/assets/audio_assets.h>` (sound-wave/cue
  boundaries and cooked rejection), and `<libuasset/advanced/world/world_composition.h>`
  (composition tile arrays). `lu_package_decode_native_object_with_options`
  exposes documented UFunction duplicate-archive fields and
  `lu_package_decode_immutable_struct_value_from_native_schema` decodes
  immutable instances from a decoded native `UScriptStruct` schema. FText
  format/layout gates whose specification ordinal is not enumerated fail closed
  with `LU_ERROR_SCHEMA_UNRESOLVED` in auto mode and require explicit caller
  gates. Compressed streams and codec payloads remain opaque unless explicitly
  validated; these readers do not decompress them.
- Extended read-only metadata: `lu_package_get_details`, raw stored summary
  metadata including `TotalHeaderSize`, `BulkDataStartOffset`, `PayloadTocOffset`
  and `DataResourceOffset`, named section ranges, flags decoding, engine
  versions, GUIDs, generations, custom versions, chunk IDs, additional packages,
  asset registry objects/tags/extra dependencies and bitset words, package
  metadata objects/roots, searchable names, gatherable text entries/contexts and
  path-addressed LocMetadata nodes, thumbnails, world tile info/LODs, import
  type hierarchies/resources, preload dependencies, offset-table rows,
  primary/overflow block ranges and nested offsets
  (`lu_package_offset_table_range_count`/`lu_package_get_offset_table_range`
  and inspection equivalents), trailer info/entries, derived export
  `ParentClass`/`GeneratedClass` (plus legacy per-export `PackageGuid` words and
  presence flag), and diagnostic details.
- Thumbnail extraction: include `<libuasset/advanced/package/thumbnail.h>`. Use
  `lu_package_get_thumbnail_payload` with the same index as
  `lu_package_get_thumbnail` to borrow the encoded bytes (not pixels). A valid
  empty entry succeeds with `NULL, 0`; an absent index is an error. Copy the
  bytes before mutating or releasing the package. There is no image decoder or
  thumbnail replacement API.
- Trailer extraction: `lu_package_get_trailer_local_payload` in
  `<libuasset/advanced/package/trailer.h>` borrows the entire encoded
  `FCompressedBuffer` for a local v1/v2 entry. The package owns the bytes.
  Referenced and virtualized entries do not trigger I/O or return payload
  bytes. Opening and borrowing do not require a codec. As a separate
  opt-in diagnostic, `lu_package_validate_trailer_local_uncompressed_header`
  checks only that a local method-None 64-byte header, lookup row and stored
  raw length agree. Compressed/unknown or nonlocal entries are unsupported
  by that check, while compatible opaque borrowing remains unchanged. It
  does not check CRC or raw hash, decode a payload or generate a trailer.
  Trailer v1 header capacity is validated with version-specific 45-byte entry
  width (tight and looser 49-byte-per-entry allocations accepted; undersized
  headers rejected) and v0 remains declined.
- Bulk and editor-bulk validation: `<libuasset/advanced/package/bulk_editor.h>`
  provides `lu_package_validate_editor_bulk_data` with
  `lu_editor_bulk_resolution` outcomes. It resolves trailer entries by
  `PayloadContentId`, checks local method-None bounds/RawSize/CompressedSize and
  BLAKE3 content id, validates tightened payload-region/file-offset branches,
  reports Referenced/Virtualized/external/workspace/sidecar as explicit
  unresolvable outcomes rather than structural errors, and rejects persisted
  runtime-only bulk flags by name. Compressed methods remain unsupported and no
  payload bytes are copied, returned or fabricated; overlays/sidecars are not
  resolved.
- For UE4 object versions below 336, `lu_package_get_engine_version`
  interprets a nonzero legacy changelist as Saved and Compatible 4.0.0.
  The raw changelist bits are retained; the full version fields were not
  on disk and the raw field-presence flags remain unset. Zero stays absent.
- Derived Blueprint class metadata is unavailable if its declared script
  range has bytes after the `None` terminator.
- Mutations: `lu_package_set_export_payload` (with script-offset validation),
  `lu_package_set_package_flags` (cooked/unversioned bits rejected), and
  programmatic table additions `lu_package_add_name`, `lu_package_add_import`,
  `lu_package_add_export`.
- Serialization: `lu_package_write_memory` (caller releases via
  `lu_buffer_release`) and `lu_package_write_file`.

- `<libuasset/advanced/property/core_struct.h>` reads/writes eight known fixed-layout native
  values from a caller-supplied exact range. It does not discover the type or schema.
- `<libuasset/advanced/property/float_struct.h>` reads and writes eleven known native
  vector, quaternion, rotator and linear-color kinds. LWC kinds use the UE5
  object-version 1004 precision gate; explicit float forms and linear color
  stay binary32. The caller supplies the type, stored version and byte
  order. Components are not converted, normalized or clamped.
- `<libuasset/advanced/property/native_geometry.h>` reads and writes row-major
  `FMatrix` / `FMatrix44f` (16 components) and `FBox` / `FBox3f` (two
  XYZ vectors and the exact stored IsValid byte). The caller supplies the
  format, version and byte order. Explicit float variants stay binary32.
- `<libuasset/advanced/property/lwc.h>` explicitly promotes the supported old
  version-dependent native coordinates/geometry to double-width values.
  Already-double, explicit float-only and NaN cases are refused; package
  version, original bytes and raw Box IsValid are not normalized.
- New uncooked writes reject non-default preload metadata before producing
  bytes. Loaded in-bounds ranges can still be preserved; cooked input is unsupported.
- Nonempty preload ranges for different exports in a loaded package must not
  overlap. Adjacent or unordered disjoint ranges and empty ranges remain valid.

Returned `lu_string` values own library-allocated memory and must be released
with `lu_string_release`. Export payload pointers point into package storage
and are invalidated by mutation or release. Failure diagnostics map to the
`lu_status` taxonomy (`unsupported-*`, `malformed-*`, `hash-mismatch`,
`preservation-error`, `unsupported-operation`, etc.).

#### Read the stored members of a FrameTime

Include `<libuasset/advanced/property/frame_time.h>`. After selecting the property
ordinal from a verified export frame, call
`lu_package_get_frame_time_property(package, &frame.stream, ordinal, &value, &error)`
with a `lu_frame_time_value`. For legacy and modern stock `FrameTime`
tags, the result contains the signed
`frame_number` and the original binary32 `sub_frame_bits`. Check
`value.present` for `LU_FRAME_TIME_FRAME_NUMBER` or
`LU_FRAME_TIME_SUB_FRAME` before using either member. Omitted and skipped
members are not treated as zero. The same header provides
`lu_package_get_frame_rate_property`, `lu_package_get_qualified_frame_time_property`
and `lu_package_get_timecode_property`. Check presence independently for the
nested time and rate. These readers do not scale time or supply defaults.

#### Encode a detached modern tagged struct value

Include `<libuasset/advanced/property/tagged_struct_writer.h>`. Provide the package's
exact None FName and the selected, ordered `lu_tagged_struct_field` records to
`lu_package_encode_tagged_struct_value(package, none, fields, field_count, &bytes, &size, &error)`.
Release the returned bytes with `lu_buffer_release`. This produces the value
stream for UE5 1012+ versioned editor packages, with no outer property tag or
root class-control byte. Nested fields include their explicit struct path,
optional canonical type GUID FName, and correct recursive value sizes.

The caller must already know the reflected tagged schema. The writer accepts
verified fixed numeric, Bool, Name and non-native nested StructProperty
values, plus the typed Array/Optional fields described below. It emits only
the supplied fields, without guessing omitted defaults, the skipped state,
legacy/immutable/native/unversioned layouts, or unsupported property shapes. Duplicate field occurrences are checked by stored
spelling (with ASCII case folding), FName number and array index. The caller
must supply the exact reflected name identities without any other Unicode
casing aliases. Invalid identity, detected duplicates, cycles and resource-limit
failures do not change the package or either output.

##### Include typed container fields in a tagged struct

For a field of kind `LU_TAGGED_STRUCT_FIELD_CONTAINER`, supply a borrowed
`lu_tagged_struct_container` descriptor with the explicit Array/Optional
schema, one existing type FName per schema step, and typed value nodes in
prefix order. The descriptor's root must match the field's exact FName index
and number. Type identities are validated even for empty arrays and unset
optionals. Exact numeric, bare Bool, package-backed FName and raw FString
leaves follow the standalone container codec's rules.

The field's modern type tree precedes the value. Its tag Size counts only
the encoded container value, not the name/type header; enclosing struct
sizes still include their own exact None terminators. Containers count
against the enclosing field/node, depth and byte limits. They do not
infer defaults, add names, mutate an export, or author Map/Set, native
or legacy forms. The C11 round-trip test
`integration.c.property.tagged_struct_container` checks the exact bytes, saves
and reopens an authored nested container, and reads its sibling separately.

### CLI

`libuasset-cli` is a development and integration-testing utility exercising
the public C API. Configuration final executables are
`./bin/debug/libuasset-cli` and `./bin/release/libuasset-cli`:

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
just build                      # Debug products in bin/debug/
just build -r                   # Release products in bin/release/
just build-all                  # Debug products in bin/debug/; test executable in build/debug/
just build-all -r               # Release products in bin/release/; test executable in build/release/
just test                       # build Debug products and run tests in build/debug/
just test -r                    # build Release products and run tests in build/release/
just verify shared              # Debug shared library and normal tests in build/shared/
just verify clang               # Clang Debug static library and normal tests in build/clang/
just verify extended            # Debug extended tests only in build/extended/
just verify install # managed install/consumer run under build/install-consumer/
just format                     # clang-format include/ src/ tools/ tests/
just sanitize                   # ASan+UBSan in build/sanitizers/combined/
just sanitize asan gcc          # ASan only with GCC in build/sanitizers/asan-gcc/
just sanitize ubsan clang       # UBSan only with Clang in build/sanitizers/ubsan-clang/
just clean                      # remove recognized build configurations and recognized bin products
just clean-verify               # remove shared, clang, extended, install-consumer and sanitizer dirs; keep both bin configurations
just clean-sanitize             # remove build/sanitizers/* configuration directories only
just build-size                 # report build/, final bin/ products and combined storage separately
```

Development, intermediate, generated and verification artefacts live under
repo-root `build/`:
`build/debug`, `build/release`, `build/shared`, `build/clang`,
`build/extended`, `build/install-consumer`, and `build/sanitizers/` containing
`asan`, `ubsan`, `combined`, `gcc`, `clang`, `asan-gcc`, `asan-clang`,
`ubsan-gcc` and `ubsan-clang`. Final Debug and Release products live in repo-root
`bin/debug/` and `bin/release/`: on Linux each contains `libuasset.a`,
`libuasset.so` and `libuasset-cli`. No other directories or products are
created directly in `bin/`. Each CLI links statically against its
configuration's `libuasset.a`; the consolidated test executables remain in
`build/`, with Unix-like test executables exercising the corresponding final
shared library in `bin/debug/` or `bin/release/` (Windows/Cygwin use the
static library because the consolidated suite calls internal symbols not
exported by the DLL). The manual production-only example below uses
`build/no-tests`, which is not part of the managed configuration set, cleanup
allow-list or per-configuration storage report.

Configure/build presets: `default` configures Ninja + Debug + `BUILD_TESTING=ON`
and `LIBUASSET_BUILD_PRODUCTS=ON` in `build/debug/`, producing products in
`bin/debug/`; `release` configures Ninja + Release + `BUILD_TESTING=ON` and
`LIBUASSET_BUILD_PRODUCTS=ON` in `build/release/`, producing products in
`bin/release/`. Both produce the static and shared libraries plus the CLI from
shared compiled library objects on Unix-like targets (Windows/Cygwin compile
separate objects because export macros differ). `extended` configures
`LIBUASSET_ENABLE_EXTENDED_TESTS=ON` in `build/extended/` without product
output. CMake options include `LIBUASSET_BUILD_CLI` (default `ON`),
`LIBUASSET_BUILD_PRODUCTS` (default `OFF`; requires a top-level
single-configuration Debug or Release build without sanitizers),
`LIBUASSET_SANITIZERS`
(default empty; values `address`, `undefined` or `address,undefined`),
`LIBUASSET_ENABLE_EXTENDED_TESTS` (default `OFF`), `BUILD_SHARED_LIBS` (default
`OFF`), and `BUILD_TESTING`.

With `BUILD_TESTING=ON`, CMake still resolves and acquires RapidCheck at
configure time to register tests, but the single first-party test executable
`libuasset-tests` is marked `EXCLUDE_FROM_ALL`. Product configurations keep
`libuasset-tests` in `build/debug/` or `build/release/`; other configurations
retain their build-directory products and build a statically linked CLI where
needed. Normal builds compile
only the library and CLI, and the aggregate `build-tests` target builds
`libuasset-tests` (and `libuasset-cli` when present) on demand.
`tests/support/` sources are compiled into `libuasset-tests` rather than a
separate support library. Test presets are `normal` (deterministic suite,
excluding `extended`), `release` (the same suite from the Release build), and
`extended` (opt-in extended tests).

Isolated production-only build in `build/no-tests/` (no tests, RapidCheck or
`bin/` product routing; use `just build -r` for final Release products):

```sh
cmake -S . -B build/no-tests -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/no-tests
```

System packages are used when available: `find_package(blake3 CONFIG QUIET)`
accepts `BLAKE3::blake3` or `blake3` before the pinned FetchContent fallback;
with `BUILD_TESTING=ON`, `find_package(rapidcheck CONFIG QUIET)` is tried before
the pinned RapidCheck FetchContent. `BUILD_TESTING=OFF` avoids RapidCheck
download and configuration entirely; normal builds with `BUILD_TESTING=ON` do
not compile RapidCheck or test targets. Point `CMAKE_PREFIX_PATH` at local
installs when needed. Disable the CLI with `-DLIBUASSET_BUILD_CLI=OFF`
(CLI-dependent integration/regression script tests are then not registered).

The Base64, CityHash and MD5 helpers use pinned third-party implementations
instead of custom algorithms: simdutf (`v9.6.0`), official Google CityHash
(v1.1-compatible commit, required for Unreal Engine output compatibility) and
mackron/md5. They are fetched with `FetchContent` under `third_party/` and
embedded as private objects behind the internal `src/core/base64.*`,
`src/core/cityhash64.*` and `src/core/md5.*` wrappers; their headers/types are not part
of the public C ABI. See `third_party/README.md` for pinned commits, licences
and known-answer verification.

Install and consume the CMake package:

```sh
cmake --preset default
cmake --build --preset default
cmake --install build/debug --prefix /tmp/opencode/libuasset-install
# Downstream: find_package(libuasset CONFIG REQUIRED),
# link libuasset::libuasset, set CMAKE_PREFIX_PATH to the install prefix.
```

Never install system-wide: always pass an explicit local `--prefix`. The
managed install-consumer verification is `just verify install`, which uses a
fresh prefix under `build/install-consumer/prefix` and downstream builds under
`build/install-consumer/downstream/{canonical,variant}`. It installs from
`build/debug`, disables system/environment package search in the downstream
configuration, and builds/links/runs a consumer against the canonical
`libuasset::libuasset` static target and its shared variant. Its verification
artifacts stay under `build/install-consumer/`; `just clean-verify` removes
them, and `just build-size` reports that configuration with the other managed
build storage. This workflow does not validate results until it is rerun.

The install exports `libuasset::libuasset`, public headers (including generated
`version.h`), package config/version files, and the CLI when built. Product
configurations additionally install and export the non-canonical variant
(`libuasset::libuasset_shared` with default `BUILD_SHARED_LIBS=OFF`, or
`libuasset::libuasset_static` with `BUILD_SHARED_LIBS=ON`). When the system
BLAKE3 target was used, the
installed config records `find_dependency(blake3 CONFIG)`; with the
FetchContent path the portable C objects are embedded and no extra link
dependency is required. Shared verification and other non-product shared
builds use `-DBUILD_SHARED_LIBS=ON` (Windows export macros use
`LIBUASSET_BUILD_SHARED`/`LIBUASSET_EXPORTS`).

### Test suites and labels

CTest labels are `unit`, `integration`, `regression`, `property`, `model` and
opt-in `extended`. Tests are organized by domain subdirectories matching the
library subsystems (`api`, `package`, `property`, `schema`, `objects`,
`blueprint`, `world`, `assets`, `validation`, `core`). Integration includes the
C and C++ ABI consumer tests under `tests/c/<domain>/` and
`tests/cpp/<domain>/`, C public-header self-containment checks under
`tests/c/public_headers/<domain>/`, and `.cmake` CLI scripts under
`tests/integration/`. Regression covers CLI contract scripts under
`tests/regression/`. Property/model tests use RapidCheck (including synthetic
buffer/record fixtures and package round-trip/mutation/model tests). Shared
fixtures live under `tests/support/<domain>/`.
The `unit.package.golden_packages` test also writes the F1/F5/F6 fixture files used by
the CLI regression scripts.

```sh
cmake --build --preset default --target build-tests   # or just test
ctest --preset normal                    # seed=123456789 max_success=100, excludes extended
ctest --preset normal -j 4
ctest --preset normal -L unit            # also integration, regression, property, model
ctest --preset normal -R '^unit.package.golden_packages$' -V
ctest --preset release                   # requires Release tests built first (just test -r)

cmake --preset extended && cmake --build --preset extended --target all build-tests && ctest --preset extended
```

Each test-enabled configuration produces one first-party test executable,
`libuasset-tests`, in its `build/<configuration>/` root (never in `bin/`).
Product-configuration tests link against the corresponding final shared library
on Unix-like targets (the static library on Windows/Cygwin) and invoke the
matching CLI from `bin/debug/libuasset-cli` or `bin/release/libuasset-cli`.
Individual tests remain separate CTest registrations, while direct invocation
uses the dispatcher:

```sh
./build/debug/libuasset-tests --list # list registered test names
./build/debug/libuasset-tests --all # run every registered test
./build/debug/libuasset-tests property.roundtrip # run one test
```

RapidCheck reads `RC_PARAMS`. Presets set their own `RC_PARAMS`; to override or
replay, run the executable directly or use `ctest --test-dir build/debug` (which
inherits the environment):

```sh
RC_PARAMS="seed=42 max_success=250" ./build/debug/libuasset-tests property.roundtrip
RC_PARAMS="reproduce=<string printed by RapidCheck>" ./build/debug/libuasset-tests property.roundtrip
```

Sanitizers are opt-in and instrument compilation and linking of the library,
CLI and test targets. `just sanitize [asan|ubsan|both] [default|gcc|clang]`
configures a dedicated Debug build directory under `build/sanitizers/`
(`asan`, `ubsan`, `combined`, `gcc`, `clang`, `asan-gcc`, `asan-clang`,
`ubsan-gcc` or `ubsan-clang`), builds it, and runs the normal CTest
suite with leak detection and UBSan halt-on-error enabled. Omit the arguments
to use `both` and the default compiler. Direct CMake use accepts
`-DLIBUASSET_SANITIZERS=address`, `=undefined` or `=address,undefined`
(comma- or semicolon-separated). Requesting an unsupported sanitizer,
toolchain or platform combination fails during configuration with an explicit
diagnostic: MSVC supports `address` only, and GCC or Clang sanitizer runtimes
(`libasan`/`libubsan` or compiler-rt) must be installed. Sanitizer builds do
not change the normal Debug/Release presets or increase normal CI time.

## Verification and limitations

- **Verification boundary.** Repository tests use independently constructed
  synthetic vectors and programmatically generated packages. They require
  neither the private format references nor any external asset corpus.
  Earlier reports of read-only checks with editor-authored packages are
  historical, not reproducible from this checkout. Synthetic round-trips
  do not establish Unreal Editor interoperability or complete schema support.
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
  - Soft-object-path indexed versus inline selection is driven by the package
    summary count matching the parsed table entries, without re-applying a
    separate UE5 version gate; inconsistent count/table state fails closed.
  - FText format/layout gates whose specification ordinal is not enumerated
    (argument-name string class, format-argument variant type, AlwaysSign
    options and AsCurrency currency code) fail closed with
    `LU_ERROR_SCHEMA_UNRESOLVED` in auto mode; callers must supply explicit
    gates. Gatherable-text DevNotes are gated by both `AddDevNotesToFText` and
    `PKG_FilterEditorOnly`, and filtered packages remain rejected as input.
  - Package trailer v1 header capacity is validated with the version-specific
    45-byte entry width, accepting both tight `28 + 45*N` and looser
    `49*N` layouts while rejecting undersized headers; v0 remains declined.
- Synthetic fixtures intentionally leave some evidence missing (for example
  placeholder/zero `SavedHash`, name-hash words, GUIDs and engine versions).
- **Unsupported or intentionally undecoded metadata.** Export payloads are
  opaque except for the explicitly supported bounded operations above.
  Unspecified arbitrary native objects and Blueprint bytecode are not decoded;
  thumbnail image payloads and trailer payloads are preserved as opaque
  bytes. Legacy compressed chunk bodies cannot appear because package
  compression is rejected; cell tables, cooked data-resource tables, split
  segments, containers, encrypted/runtime formats, unversioned serialization
  and text packages are rejected rather than partially decoded; and unknown
  custom-version GUIDs/names are preserved without semantic interpretation.
  Thumbnail image decoding, payload decompression, semantic comparison/merge
  and unspecified asset-specific native schemas remain out of scope.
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
  `FText` named-format keys, dynamic delegate payload schemas and
  unenumerated layout gates (unless the caller supplies explicit gates),
  registry pre-dependency compatibility, some legacy gate ordinals, and World
  Partition MD5/GUID/Base36/cell-hash fixtures remain unresolved. Enum
  resolution is caller-schema-driven; legacy strong enums still require the
  caller-supplied underlying type, unsigned 64-bit values above `INT64_MAX`
  are not representable (and flag bitfields reject them), and no enum writer
  exists. DataTable schema resolution follows package-local `UScriptStruct`
  exports, local inherited `SuperStruct` chains and nested `StructProperty`
  schemas; cross-package imports and writing remain unsupported. Package-aware
  `FEditorBulkData` validation resolves only local/in-package payloads and
  reports Referenced/Virtualized/external/workspace/sidecar forms as explicit
  unresolvable outcomes without reading external files; `FEditorBulkData`
  writing is absent. Merge policy defaults and semantic comparison/merge
  tooling are not implemented.
- **Robustness/security:** validation bounds are implemented and property/
  mutation fuzzing exists at the RapidCheck level, but no full adversarial or
  fuzz campaign has been run. `SavedHash` is an integrity check, not an
  authenticity signature. Thread-safety contract: independent package handles
  may be used concurrently, concurrent read-only access to the same handle is
  safe, and mutation of a shared handle must be serialized by the caller; the
  extensible custom-version registry is internally synchronized. Performance is
  not specified.
- **Current verification matrix (settled source, Linux GCC 14.2, synthetic
  fixtures):** `just build` exited 0 without warnings or errors; `just test`
  passed **384/384** normal tests (177 unit, 193 integration, 6 property, 2
  model, 6 regression), 0 failed; Release built and tested with
  `just test -r`, which passed **384/384**; `just verify
  shared` and `just verify clang` each passed **384/384**; `just verify
  extended` passed **2/2**; GCC `just sanitize asan gcc`, `just sanitize ubsan
  gcc` and `just sanitize both gcc` each passed **384/384**; `git diff --check`
  exited 0. Two dead unused constants in `src/api/advanced/property/ftext_decode_api.cpp` and
  `src/property/ftext_decode_common.cpp` were removed in the settled source, with build,
  Clang (no warnings in those files) and normal tests rechecked. These synthetic
  results do not establish Unreal Editor interoperability or Windows runtime
  behaviour.
- **Platforms/toolchains:** Linux GCC/Clang builds and normal/extended tests
  were exercised during development, including the final matrix above.
  Selected Windows x64 MinGW builds and header checks were cross-compiled;
  Windows runtime and MSVC are unverified. `just sanitize both clang` fails
  configuration because the Clang 23.1.6 compiler-rt sanitizer runtime is
  unavailable in this environment (environment blocker; no package installation
  or workaround was attempted); GCC runtime packages alone do not provide the
  Clang sanitizer runtime.
- **Testing dependencies** are confined to `tests/` and never linked by
  production targets; see `third_party/README.md` for BLAKE3, simdutf,
  CityHash, MD5 and RapidCheck pins and acquisition policy.

## Layout

- `include/libuasset/libuasset.h` - complete simple public C API (self-contained,
  <= 800 physical lines) and generated `version.h`
- `include/libuasset/advanced/<domain>/` - advanced public C ABI headers grouped by
  subsystem (`package`, `property`, `schema`, `objects`, `blueprint`, `world`,
  `assets`, `validation`)
- `src/api/{simple,common,advanced}/` - C ABI adapters separated from private C++
  (simple API adapters, shared boundary helpers and per-domain advanced adapters)
- `src/{core,format,package,property,schema,objects,blueprint,world,assets,validation}/`
  - private C++23 implementation grouped by responsibility
- `tools/cli/` - `libuasset-cli`
- `bin/debug/` and `bin/release/` - final configuration products (`libuasset.a`, `libuasset.so`
  and `libuasset-cli` on Linux)
- `cmake/` - version/config templates
- `third_party/` - dependency integration and policy (`blake3`, `simdutf`,
  `cityhash`, `md5`, `rapidcheck`)
- `tests/` - domain-organized unit, ABI (C/C++ and header checks),
  integration/regression scripts, property, model, extended tests and
  `support/<domain>/` synthetic fixtures
- `docs/ARCHITECTURE.md` - layering, dependency direction and API organization
- `UnrealPackageFormat/` - read-only format specifications (not modified by
  this project)
