# Package compatibility

This guide describes which package files `libuasset` accepts, which inputs it
rejects, and how open options change behavior. The public contract is
[`libuasset.h`](../include/libuasset/libuasset.h); ownership and option-layout
rules are in [APIConventions](APIConventions.md). Diagnostics and validation
reports are covered in [Validation](Validation.md).

## Supported inputs

Supported files are standalone, self-contained, uncooked editor packages:
`.uasset` assets and `.umap` maps. Both ordinary little-endian (`0x9E2A83C1`)
and byte-swapped (`0xC1832A9E`) file tags are accepted; swapped packages are
normalized while their stored byte order is preserved for writes.

Accepted global versions:

| Field | Accepted for reading | Programmatic writer target |
|---|---|---|
| `LegacyFileVersion` | `-9 .. -1` (with the historical `0x000000F7` repair) | `-9` |
| `FileVersionUE4` | `214 .. 522` | `522` |
| `FileVersionUE5` | `0`/absent or `1000 .. 1018` | `1018` |
| `FileVersionLicenseeUE` | `0` | `0` |

Reader acceptance is still subject to the feature/version gates implemented
for each field. Packages loaded from a source preserve their stored versions
and layout where the writer can prove preservation; `uasset_package_create`
writes canonical packages for the UE 5.9 target above. Down-versioning and
automatic conversion to older layouts are not provided.

## Rejection boundary

Unsupported or invalid inputs are rejected explicitly. They are never reported
as absent fields, partially parsed values, or empty property lists, and no
modified output file is produced.

| Input / marker | Result status |
|---|---|
| Cooked/filtered flags (`PKG_Cooked`, `PKG_FilterEditorOnly`, `PKG_LoadUncooked`, `PKG_CookGenerated`) or a non-negative `DataResourceOffset` | `UASSET_ERROR_UNSUPPORTED_COOKED` |
| Split cooked segments (`.uexp`, `.ubulk`, `.uptnl`, `.m.ubulk`, including a sibling segment next to a file being opened) | `UASSET_ERROR_UNSUPPORTED_SEGMENT` |
| Unversioned properties (`PKG_UnversionedProperties`) or all three global versions zero | `UASSET_ERROR_UNSUPPORTED_UNVERSIONED` |
| Packaged-game containers (`.pak`, `.utoc`, `.ucas`), standalone `.upayload`, standalone asset-registry `.bin`, invalid leading magic | `UASSET_ERROR_UNSUPPORTED_CONTAINER` |
| Text structured-archive packages (`.utxt`, `.utxtmap`) | `UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT` |
| Legacy package compression (`CompressionFlags != 0` or non-empty `CompressedChunks`) | `UASSET_ERROR_UNSUPPORTED_COMPRESSION` |
| Legacy UE3/out-of-range global versions, newer known custom-version revisions, unsupported trailer format versions | `UASSET_ERROR_UNSUPPORTED_VERSION` |
| Non-empty Verse cell tables, world tile info on UE4 versions below `522`, package trailer version `0` | `UASSET_ERROR_UNSUPPORTED_OPERATION` |
| Corrupt structure, malformed tables, or out-of-bounds sections | `UASSET_ERROR_MALFORMED_STRUCTURE` |

`DataResourceOffset` must be `-1` (absent); any non-negative value including
`0` indicates a cooked-only data-resource table and is rejected as
`UASSET_ERROR_UNSUPPORTED_COOKED` in every validation mode. Values below `-1`
are malformed. `TotalHeaderSize` accepts `0` through the file size, subject to
the remaining structural bounds (the summary end may not exceed it).
Known custom-version revisions older than the registered latest are accepted
(including negative signed values with no validator); newer revisions are
`UASSET_ERROR_UNSUPPORTED_VERSION`, and Invalid (validator predicate rejection)
is malformed. Conversion from unsupported formats is out of scope.

## Open options and compatibility behavior

Call `uasset_open_options_init` before setting fields; zero-initialization or
`struct_size == 0` is also accepted. Invalid struct sizes, nonzero reserved
padding (where checked), invalid UTF-8 target branches, and unknown validation
modes fail with `UASSET_ERROR_INVALID_ARGUMENT`.

### Target-engine compatibility gate

Set `require_compatible_engine` nonzero to compare the package's
`CompatibleWithEngineVersion` against the supplied `target_engine_*` fields.
The package is accepted only when its compatible version is greater than or
equal to the target by numeric major/minor/patch/changelist ordering; the
branch string is validated as UTF-8 and shown in diagnostics but is not part of
the ordering decision. A mismatched package fails with
`UASSET_ERROR_UNSUPPORTED_VERSION` naming `CompatibleWithEngineVersion`.
Pre-336 packages reconstruct the compatible version from the legacy changelist.
The gate is off by default; target fields and branch are ignored while it is
off. This is a version-ordering check, not a claim of Unreal Editor
interoperability.

### Validation modes

`validation_mode` controls how open-time semantic anomalies are handled. See
[Validation](Validation.md) for mode behavior, diagnostics and reports.

### SavedHash

UE5 packages with the stored hash field can opt into `verify_saved_hash`
verification; see [Validation](Validation.md) for verification behavior and
diagnostics.

### Custom versions

Known custom-version keys are compared against registered latest revisions:
older revisions (including negative values when no validator rejects them) are
allowed and drive gates from the stored value, newer revisions fail with
`UASSET_ERROR_UNSUPPORTED_VERSION`, and Invalid (registered validator predicate
false) fails as malformed. Unknown custom version GUIDs are preserved and
reported as warning diagnostics with the GUID and stored revision in
diagnostic details. The advanced
[`custom_versions.h`](../include/libuasset/advanced/package/custom_versions.h)
API can look up stored revisions, evaluate read-side gates, register
caller-defined descriptors before later loads, and declare versions on a new
programmatic package before its first export.

## Selective package inspection

[`section_inspection.h`](../include/libuasset/advanced/package/section_inspection.h)
provides an immutable read-only inspection handle for selected package tables
without decoding export payloads or opening a full package. It complements the
full package API; full validation APIs are unchanged.

### Backing storage and lifetime

All three opens produce the same decoded snapshot over in-memory bytes
(`uasset_package_inspection_open_memory`), a file read with positioned reads
(`uasset_package_inspection_open_file`), or a memory-mapped file
(`uasset_package_inspection_open_file_mapped`).

The handle owns the decoded summary and selected-table data. It does not retain
the input buffer, file descriptor or mapping: file and mapping resources are
released before open returns, and deleting or replacing the input path after a
successful open does not affect the handle. Positioned reads are recommended
when the file may be truncated concurrently; concurrent truncation can fault
mapped-mode reads (for example `SIGBUS` on POSIX). Independent handles and
concurrent read-only queries on one handle are thread-safe; release must be
caller-synchronized.

### Selection, reads and validation scope

The summary is always parsed and validated. Selecting a table loads that table
and its selection-closure prerequisites: imports select names; exports select
imports, names and preload dependencies; package metadata selects names and soft
object paths; soft package references, soft object paths, searchable names,
import type hierarchies and asset registry select names. Preload dependencies,
depends, thumbnails, world tile info, gatherable text, the legacy offset table
and the trailer can be selected independently.

Selected table bodies are validated and malformed selected data fails the open.
Unselected section bodies, export payload bodies, the ordinary end tag and the
package trailer are not read or validated unless selected. Two selected paths
intentionally read extra bytes: thumbnails include their encoded payload bodies,
and selecting the trailer validates the located trailer, local compressed-buffer
headers and the preceding ordinary end tag. SavedHash is never verified because
that would require reading unselected body bytes. No full-file copy, hash or
validation is implied; selective I/O scales with required metadata rather than
total package size, using exact bounded ranges for positioned opens and
on-demand mapping for mapped opens. Unsupported layouts keep the same rejection
boundary as the full API (see [Rejection boundary](#rejection-boundary)).

### Semantic metadata and dependencies

`uasset_package_inspection_get_object_metadata` resolves semantic metadata for
one selected import or export. The primary imports or exports table must be
loaded; otherwise it returns `UASSET_ERROR_UNSUPPORTED_OPERATION` with error
section `inspection-section-unavailable`. Each identity reports `RESOLVED`,
`ABSENT`, `UNAVAILABLE` or `UNRESOLVED`; malformed chains return
`UASSET_ERROR_MALFORMED_STRUCTURE`. `ClassIndex == 0` reports the known class
name `Class`; its qualified `/Script/CoreUObject.Class` path is emitted only
when stored/serialized identity establishes it without the caller hint. The
hint is ignored for that qualification and cannot upgrade a nameless zero-class
export. A root import whose unnumbered `ObjectName` is `None` remains an
unresolved placeholder even when an explicit `PackageName` exists, and never
yields a `Package.None` path. For nonzero class targets, inspection metadata
emits `class_path` only when `class_path_state` is `RESOLVED`; otherwise it is
empty with the reported `UNAVAILABLE` or `UNRESOLVED` state. The legacy simple
`uasset_package_get_object_metadata` projection is unchanged and retains
relative class paths for nameless local class targets with an empty zero-class
path. Serialized import package identity
takes priority; otherwise the optional package path hint overrides the summary
package name fallback. No export payload is read and no identity is inferred
from a file name. Asset registry metadata uses the existing selected registry
getters.

`uasset_package_inspection_read_dependencies` reads provenance records from an
explicit nonzero subset of six section flags: imports, depends, preload
dependencies, soft package references, soft object paths and asset registry.
Loading more sections never adds sources. The scope fields are bitmasks:
`requested_sources` echoes the request, `present_sources` is the requested
layout-supported and present subset (including empty sections with nonzero
descriptors; a loaded registry requires its main and dependency records), and
`not_in_layout_sources` is the requested subset excluded by historical version
gates. Absent or version-gated sources contribute no rows; a present source
that was not loaded, or whose prerequisite is missing, returns
`UASSET_ERROR_UNSUPPORTED_OPERATION` (`inspection-section-unavailable`).
Prerequisites cover imports, negative depends/preload targets, preload export
ownership, soft-reference/path names and registry bitsets. Records carry source
kinds 1..9 in source order without deduplication, raw indices, flags and
unresolved targets as empty strings; aggregate class lists preserve discovery
order with case-folded deduplication, self exclusion and hard-class precedence.
The snapshot owns its results, is immutable and outlives the handle; simple
snapshot hard/soft categories are populated, and simple full-package snapshots
report zero records. Completeness is table-only: property, native and bulk-data
dependencies, external target existence and reverse dependencies are not
reported.

### Known limitations

Inspection is an eager bounded snapshot: there is no lazy handle, cache or
retained input, no external package resolution or filesystem discovery, and
selected sections are not exhaustive full-package validation. Before the header
bound is known, malformed summaries may be reported with summary-level
ambiguity. Mapped-file truncation can fault as noted above. Windows and other
non-Linux platform paths are implemented but not verified in this repository's
test environment.

## Diagnostics and warnings

Compatibility findings that remain warnings in lenient mode include duplicate
name-table entries (which remain distinct indices), duplicate object
names/paths, unresolved semantic references and unknown custom versions. See
[Validation](Validation.md) for validation modes, diagnostics and layered
reports.

## Authoring and reference boundaries

Transactional authoring and reference APIs follow the same package boundary as
writes: see [Serialization](Serialization.md) for package transactions and
object payload authoring, and
[`transaction.h`](../include/libuasset/advanced/package/transaction.h) and
[`references.h`](../include/libuasset/advanced/package/references.h). Opaque
payloads, unsupported native/blueprint layouts, path-keyed metadata, table
rewrites outside a transaction and references that cannot be remapped fail
closed with a preservation or unsupported status, leaving the package unchanged.

## Limitations and interoperability

Validation and tests use synthetic fixtures; they do not establish Unreal
Editor interoperability. Cooked/filtered packages, containers, split segments,
text packages, unversioned packages/properties, legacy compression, and
unsupported asset-native schemas are outside the supported boundary and fail
closed. See [`IMPLEMENTATION_STATUS.md`](../IMPLEMENTATION_STATUS.md) for the
current measured capability and limitation snapshot.
