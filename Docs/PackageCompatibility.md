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
| Cooked/filtered flags (`PKG_Cooked`, `PKG_FilterEditorOnly`, `PKG_LoadUncooked`, `PKG_CookGenerated`) or a positive `DataResourceOffset` | `UASSET_ERROR_UNSUPPORTED_COOKED` |
| Split cooked segments (`.uexp`, `.ubulk`, `.uptnl`, `.m.ubulk`, including a sibling segment next to a file being opened) | `UASSET_ERROR_UNSUPPORTED_SEGMENT` |
| Unversioned properties (`PKG_UnversionedProperties`) or all three global versions zero | `UASSET_ERROR_UNSUPPORTED_UNVERSIONED` |
| Packaged-game containers (`.pak`, `.utoc`, `.ucas`), standalone `.upayload`, standalone asset-registry `.bin`, invalid leading magic | `UASSET_ERROR_UNSUPPORTED_CONTAINER` |
| Text structured-archive packages (`.utxt`, `.utxtmap`) | `UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT` |
| Legacy package compression (`CompressionFlags != 0` or non-empty `CompressedChunks`) | `UASSET_ERROR_UNSUPPORTED_COMPRESSION` |
| Legacy UE3/out-of-range global versions, newer known custom-version revisions, unsupported trailer format versions | `UASSET_ERROR_UNSUPPORTED_VERSION` |
| Non-empty Verse cell tables, world tile info on UE4 versions below `522`, package trailer version `0` | `UASSET_ERROR_UNSUPPORTED_OPERATION` |
| Corrupt structure, malformed tables, or out-of-bounds sections | `UASSET_ERROR_MALFORMED_STRUCTURE` |

`DataResourceOffset` accepts both `-1` and `0` as absent in lenient mode and
preserves the stored value on source-loaded rewrites; strict validation rejects
any non-negative value including `0`. Invalid negative known custom-version
revisions are rejected as malformed rather than guessed. Conversion from
unsupported formats is out of scope.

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

`validation_mode` controls how open-time semantic anomalies are handled;
strict mode also rejects non-negative `DataResourceOffset` values. See
[Validation](Validation.md) for mode behavior, diagnostics and reports.

### SavedHash

UE5 packages with the stored hash field can opt into `verify_saved_hash`
verification; see [Validation](Validation.md) for verification behavior and
diagnostics.

### Custom versions

Known custom-version keys are checked against supported ranges: newer known
revisions fail with `UASSET_ERROR_UNSUPPORTED_VERSION`, and invalid negative
revisions for bounded known keys are rejected as malformed. Unknown custom
version GUIDs are preserved and reported as warning diagnostics with the GUID
and stored revision in diagnostic details. The advanced
[`custom_versions.h`](../include/libuasset/advanced/package/custom_versions.h)
API can look up stored revisions, evaluate read-side gates, register
caller-defined descriptors before later loads, and declare versions on a new
programmatic package before its first export.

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
