# libuasset implementation status

Audit: working tree based on `7a1147b` plus semantic decoding/consumer API changes · 27 Dec 2026 · C++23 / C ABI · ABI/package-info v1.
Measured snapshot; capability counts from prior verified recount, unchanged by this work. Verified 27 Dec 2026; not a release sign-off.

## Coverage

Snapshot of 2,064 capabilities. Only Yes counts as complete; exclude N/A and unsupported by
design, counting shared capabilities once. Figures measure requirements, not effort or code coverage.

| Dimension | Applicable | Yes | Partial | No | Unverified | Complete | N/A | Unsupported |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Deser | 1401 | 1278 | 21 | 98 | 4 | 91.2% | 610 | 53 |
| Ser | 1021 | 700 | 90 | 226 | 5 | 68.6% | 1011 | 32 |
| ABI | 1937 | 1648 | 50 | 236 | 3 | 85.1% | 105 | 22 |
| Tests | 2032 | 1659 | 44 | 321 | 8 | 81.6% | 32 | 0 |

| Area | Reporting category | Rows | Deser Yes/applicable (%) | Ser Yes/applicable (%) | ABI Yes/applicable (%) | Tests Yes/applicable (%) |
|---|---|---:|---|---|---|---|
| PKG | Package-level structures | 467 | 301/322 (93.5%) | 241/337 (71.5%) | 363/427 (85.0%) | 385/456 (84.4%) |
| PROP | Property values | 128 | 105/108 (97.2%) | 83/103 (80.6%) | 124/126 (98.4%) | 127/128 (99.2%) |
| NSTRUCT | Native structures | 91 | 64/69 (92.8%) | 21/39 (53.8%) | 78/91 (85.7%) | 76/91 (83.5%) |
| OBJ | Generic object serialization | 82 | 54/59 (91.5%) | 20/37 (54.1%) | 67/82 (81.7%) | 66/82 (80.5%) |
| SCHEMA | Reflection and automatic schema resolution | 39 | 31/35 (88.6%) | 0/5 (0.0%) | 31/39 (79.5%) | 31/39 (79.5%) |
| BP | Blueprint serialization | 116 | 89/96 (92.7%) | 15/21 (71.4%) | 103/115 (89.6%) | 97/116 (83.6%) |
| KISMET | Kismet bytecode | 9 | 5/8 (62.5%) | 0/3 (0.0%) | 5/9 (55.6%) | 6/9 (66.7%) |
| WORLD | World and World Partition | 120 | 67/78 (85.9%) | 29/82 (35.4%) | 90/118 (76.3%) | 84/118 (71.2%) |
| ASSET | Individual asset families | 184 | 103/142 (72.5%) | 14/47 (29.8%) | 114/180 (63.3%) | 112/181 (61.9%) |
| BULK | Bulk data and payloads | 30 | 18/21 (85.7%) | 4/12 (33.3%) | 22/28 (78.6%) | 22/29 (75.9%) |
| VALID | Validation and diagnostics | 390 | 277/297 (93.3%) | 92/104 (88.5%) | 337/348 (96.8%) | 344/388 (88.7%) |
| PRES | Preservation and reconstruction | 185 | 58/59 (98.3%) | 117/159 (73.6%) | 141/182 (77.5%) | 125/182 (68.7%) |
| META | Cross-cutting engineering/API/reliability/verification | 223 | 106/107 (99.1%) | 64/72 (88.9%) | 173/192 (90.1%) | 184/213 (86.4%) |

## Scope

Standalone uncooked package I/O and in-memory editing only. The CLI tests the public C ABI. No diff, merge,
VCS, application tooling or Blueprint execution.

- **Supported inputs:** single, self-contained, uncooked editor-authored `.uasset` and `.umap` binary
  packages, little-endian (`0x9E2A83C1`) or byte-swapped (`0xC1832A9E`) file tags, plus inline/end-of-package
  bulk regions and package trailers as preserved by the format.
- **Accepted global versions:** legacy file version `-9..-1` (with the `0x000000F7` historical zero-offset
  repair), UE4 object versions `214..522`, UE5 object versions `0`/absent or `1000..1018`, and licensee
  version `0`. Newer/older unsupported global versions are rejected as `unsupported-version`.
- **Writer target:** UE 5.9 defaults (`Legacy=-9`, `UE4=522`, `UE5=1018`, `Licensee=0`) for programmatic
  packages created by `uasset_package_create()`; source-loaded rewrites preserve stored versions and layout where
  possible.
- **Explicitly excluded inputs:** cooked/filtered packages, unversioned properties or unversioned-native
  packages, split cooked segments, packaged containers, text structured archives, legacy package compression,
  positive data-resource offsets, non-empty Verse cell tables, world tile info on UE4 below 522, and trailer
  version 0 are rejected rather than partially decoded.
- **Validation policy:** lenient is the default (warning-only semantic diagnostics, dual `DataResourceOffset`
  `-1`/`0` compatibility); strict escalates spec-classified semantic anomalies and rejects any non-negative
  `DataResourceOffset` including `0`; suppress-warnings hides semantic warnings while retaining findings for
  later reports. Physical offset-table ranges, row spans, `ClassIndex == 0` non-UClass exports and `.bin`
  sidecars are rejected with structured diagnostics.

## Capability status

Target/base: 1,401 applicable Deser capabilities after resolving the four unclassified
writer-only rows (VALID-007.010, COMPAT-003.022, COMPAT-004.006, COMPAT-007.003) as
Deser N/A with specification/code evidence; the original ledger denominator was 1,405.
Unsupported and excluded items are not targets.

Current: 1,278 Yes (91.2% of 1,401; 91.0% on the original 1,405 basis), 123 remaining =
21 Partial, 98 No, 4 Unverified. Remaining blockers: 86 Missing specification only, 3 mixed
Missing specification plus implementation/documentation, and 34 non-specification
(implementation, caller-schema, architectural/cross-package, deliberate-scope or
documentation; includes the 4 Unverified). Use the area table and gap register.

- **Classification:** the four unclassified writer-only rows resolve to Deser N/A with
  specification/code evidence; the 11 previously Unverified rows are classified as 2
  verified, 5 Partial and 4 environmental Unverified. Every non-Yes row retains a concrete
  blocker.
- **Implemented coverage:** `include/libuasset/libuasset.h` exposes semantic
  metadata/lookup, immutable property snapshots, decoded value trees and typed
  edits (same-size scalars/text, proof-gated FString resizing, and
  `uasset_property_snapshot_apply_nested_numeric_edit` for fixed-width numeric
  tree leaves). Edits require the originating live package and exact
  authoritative stream; stale/other-handle snapshots return preservation
  errors, and unsupported layouts fail closed. `container_semantics.h`
  (replacing removed `container_values.h`) provides legacy schema resolution,
  typed modern/override/legacy container encode/transform and proof-gated
  package editing with recursive leaves. FText decode/encode/extraction,
  ParentClass/GeneratedClass metadata, canonical `fixed_containers` and distinct
  `string_containers` extraction are covered; retired numeric-only API removed.
  Ordinal access lives in `object_properties.h`; summary/table/dependency/mutation
  APIs live in split headers (`name_types`, `name_table`, `summary_metadata`,
  `object_tables`, `raw`, `metadata_sections`; `package_wire.h` removed).
  Property/struct/schema, validation, world/level,
  scale/memory and allocation-failure coverage remain as implemented; synthetic
  swap-endian, malformed/boundary and C ABI tests cover these paths.
- **Scale/memory verification:** `REL-010.002` is Yes; real multi-GiB sparse fixtures
  exercise mapped, regular-file-copy and memory-copy opens above 2 GiB and 4 GiB, plus
  address-space-capped structured failures.
- **OFPA external package validation:** `WP-009.004` is Yes: caller-probe OFPA external
  package existence validation covers imports, soft package references, soft object paths
  and actor descriptors, reporting deduplicated missing dependencies without external I/O
  or fabricated payloads. Descriptor extraction requires explicit or complete gate versions
  where specifications omit named gate GUIDs.
- **DataTable schema resolution:** `ASSETM-002.004` remains Partial: local `SuperStruct`
  inheritance and nested `StructProperty` schema resolution/validation work, but
  cross-package `RowStruct`/`SuperStruct`/nested imports lack external schema
  context/loading in the single-package API.
- **Remaining blockers:** clean-room specification gaps and documented non-spec limits:
  legacy pre-FProperties UProperty, Kismet opcode streams, FText NamedFormat/delegate
  payloads, named-only custom-version ordinals/GUIDs, asset-native blocks/codecs, WP
  descriptor/hash-set payloads, GameplayTag and asset-reference layouts, older
  world-tile/world/level ordinals, split-segment markers, metadata extent, legacy name
  hashes/RF_Load mask and pre-dependency registry details. Caller-schema, architectural,
  cross-package, deliberate out-of-scope, writer-side and platform/runtime-only checks
  remain (Windows mapped-file, big-endian host, editor lazy-loading). Undocumented
  fields/ordinals are not guessed; implemented when clean-room specs supply exact facts.
- **Verification status:** evidence below; 100% remains specification-blocked, and
  Windows/MSVC, big-endian, editor lazy-loading and exhaustive allocation-failure
  injection remain unverified.

### Serialization status
Target: 1,021 applicable Ser capabilities (excluding 1,011 N/A and 32 Unsupported by design).
Current: 700 Yes (68.6%), 321 remaining = 90 Partial + 226 No + 5 Unverified. The
version-history ledger was reconciled with the authoritative baseline (563/1,021;
six Ser Yes baseline IDs recovered; five unresolved baseline Partial ID mappings
documented) and verified against code/tests. Totals and areas follow that recount.

- **Implemented foundation:** version-aware modern/legacy property tags, type trees, stream
  construction/edit/termination and packet-size backpatching; scalar, string, name, enum, FText
  history, reference, soft-path, delegate and FieldPath codecs; recursive Array/Set/Map/Optional
  encode/edit with override/legacy forms; schema-list/immutable/tagged/native struct writers;
  DataTable/DataAsset/asset record writers; Blueprint pin/type/graph/link/variable and generic
  object/native-object payload composition; safe append-only loaded import/export mutation with
  relocation proof; offset-table/trailer/bulk/metadata/world-tile reconstruction and final write
  validation; UWorld/World Partition/Level metadata prefixes; C ABI manifests and allocation
  sweeps. Writers preserve unmodified source bytes in supported paths and reject unsafe opaque relocation.
- **Verified test evidence (26 Dec 2026, not release sign-off):** normal Debug, shared,
  Clang and sanitizer suites plus extended; Release build exit 0; expected-byte vectors
  for core formats, both byte orders, variable-length growth/shrinkage,
  malformed/overflow/atomic failure, C11 ABI and allocation-failure sweeps; plus a full
  C ABI semantic-edit/reopen workflow test including the semantic reference edit. Latest results below.
- **Remaining blockers:** 90 Partial + 226 No + 5 Unverified = 321 rows include unresolved clean-room
  specification facts (`U-001`/`003`/`007`/`008`/`009`/`010`/`U-006` hash/descriptor layouts,
  legacy pre-FProperties schemas and RF_Load/name-hash/table defaults), deliberate scope
  exclusions (cooked/compressed/codecs, unversioned, split/container/text, cross-package
  looking-up/loading, arbitrary opaque index renumbering, application-level diff/merge/VCS) and
  architectural safe-relocation limits. Item-level blockers/evidence remain in the
  recovered ledger and gap register below; opaque preservation or caller-supplied
  opaque tails are not semantic serialization.

## Semantic decoding additions

Added package-derived context/Blueprint/WP resolvers (authoritative GUIDs only;
missing streams fail closed), package-aware Blueprint graph/pin APIs with
resolved connections and per-export payload/native classification. Auto Pins
discovery remains exact-`UEdGraphNode`. Null pins from
`uasset_blueprint_graph_network_get_pin` set `is_null`, other fields zero,
matching null links. Spec-blocked: Kismet opcodes (U-010), Control
Rig/RigVM/RigHierarchy/legacy MapBuildDataRegistry native layouts, AnimBP
native graph payloads and DESGAP-004 GUIDs; UAssetCLI needs those plus
caller-managed packages for arbitrary graph/level reconstruction.

Scene APIs: reflected level actor membership (stored `Actors`, STORED/ABSENT/
SKIPPED, null/local/import order+multiplicity; not native `ULevel.Actors`,
DESGAP-017), outer containment/owner/root, scene profile. Spec-blocked:
`USceneComponent`/`AActor` attach/transform schema and runtime semantics
undocumented; profile explicit (no runtime parity), deterministic, no defaults.

## Specification gaps

Use clean-room specifications and independent vectors. Check version gates and both byte orders before
closing gaps. No Unreal Engine source access.

### P1 · DESGAP-001 — Legacy pre-FProperties UProperty and plugin field layouts (U-002)

Per-legacy-UProperty-subclass serialized field tables (width, order, gates), including the legacy
`UBoolProperty` bitmask layout; legacy `Children`/null framing; the full UE4 version-gate set between 214 and
`FCoreObjectVersion::FProperties=4`; pre-`EnumProperties` underlying enum encoding; and handling of plugin
field classes. The permitted documentation expressly tells readers to treat pre-FProperties payloads as
unsupported or opaque.

### P1 · DESGAP-002 — Kismet bytecode opcode/operand stream (U-010)

The opcode enumeration, operand layouts, token encodings, reference encoding and sizes; the distinction
between `ScriptBytecodeSize` and `SerializedScriptSize` in edge cases; and opcode/version gates.

### P0 · DESGAP-003 — FText NamedFormat argument-key encoding and dynamic delegate payload operation schemas
(U-001)

The exact NamedFormat argument-key encoding class (`FString` vs `FTextKey`/`FText`) and prefix; the complete
dynamic-delegate payload operation enumeration with per-operation byte layouts, widths, and order; how the
`SignatureFunction` schema determines payload length; and payload operation version gates.

### P0 · DESGAP-004 — Named-only custom-version gate ordinals, GUID words and minima (U-009)

Numeric ordinals for named-only gates (including examples such as `TextFormatArgumentDataIsVariant`,
`AddedAlwaysSignNumberFormattingOption`, `StableUserDefinedEnumDisplayNames`,
`MaterialInterfaceSavedCachedData`, `SerializeMeshDescriptionBase`, `StaticMeshDeprecatedRawMesh`,
`NaniteForceMaterialUsage`/`RenderingObjectVersion`, `VER_UE4_K2NODE_VAR_REFERENCEGUIDS`,
`WidgetInheritedNamedSlots`, `VER_UE4_ASSET_IMPORT_DATA_AS_JSON`, `FortMappedCookedAnimation`,
`AnimSequenceRawDataOnlyFlagRemoval`, `RemoveSoundWaveCompressionName`, `TextureSourceColorSpace`,
`PixelFormatString`, and legacy world-tile sub-gates); GUID words for `FUE5MainStreamObjectVersion`,
`FUE5ReleaseStreamObjectVersion`, `FUE5SpecialProjectStreamObjectVersion`, `FFrameworkObjectVersion`,
`FFortniteSeasonBranchObjectVersion`, and `FFortniteReleaseBranchCustomObjectVersion`; per-key minimum and
latest supported ranges; and gates conditioned additionally on archive/editor context.

### P2 · DESGAP-005 — RF_Load object-flag mask bits (DISC-013/U-009)

The exact numeric `RF_Load` 32-bit mask and the list of `EObjectFlags` bits that survive masking; the CDO flag
bit used in code is not documented.

### P3 · DESGAP-006 — Legacy name-table hash algorithm (write/verification; not deserialization-blocking)

The exact two uint16 hash algorithms, seed values, and input normalization for ANSI and UTF-16 encodings.

### P2 · DESGAP-007 — Legacy SerializeCompressedZLIB v2 chunk validation details (U-003)

Exact v2 validation rules (magic handling, chunk-size bounds and summary consistency, field
order/widths/endianness, end-of-stream handling) and derivation of codec decompression parameters.

### P2 · DESGAP-008 — World-tile UE4 sub-gate ordinals and FWorldTileInfo legacy layout

The numeric ordinals for the four UE4 world-tile gates and the FMB `WorldCompositionTile3DOffset` gate; exact
per-gate field deltas; and any additional `FWorldTileInfo` changes.

### P3 · DESGAP-009 — Trailer version-0 header layout and length formula

Exact v0 header field offsets and ordering, `HeaderLength` computation and validation, and legal `AccessMode`
values and entry classification rules.

### P1 · DESGAP-010 — World Partition descriptor FPropertyPairsMap/component descriptor/PropertyOverrides
payloads (U-006)

The `FPropertyPairsMap` entry key/value framing and count; the `ComponentDesc` payload field list; and the
`PropertyOverrides` element layout.

### P1 · DESGAP-011 — World Partition hash-set CellGuid / FGuid::Combine / CRC32 input serialization (U-006)

Exact MD5 byte sequence for hash-set GUID generation; the `FGuid::Combine` definition; CRC32 chaining,
initialization, and sort key; and CityHash64 seed and input serialization for `FLevelInstanceID`.

### P2 · DESGAP-012 — UEnum native payload / native Names member layout

Exact native `UEnum` field layout, order, and widths; the pair encoding for the native `Names` member; and
version gates including the display-name gate.

### P2 · DESGAP-013 — FVariant native wire layout

Type-tag encoding and values, and per-variant payload widths and layouts.

### P2 · DESGAP-014 — FBox2D validity and FRandomStream/FOrientedBox member layouts

The `FBox2D` validity member name and presence; complete member names, types, and order for `FRandomStream`
and `FOrientedBox`.

### P1 · DESGAP-015 — Asset-native block layouts (U-007 remainder bundle)

1. `FMaterialInstanceBasePropertyOverrides` exact bitfield order/packing and migration gates;
`UMaterial`/`UMaterialFunction`/`UMaterialInstance` remaining native fields and legacy expression fixups
(extends ASSETM-003.002, ASSETM-004.003, ASSETM-005.003). 2. `FTextureSource` native wrapper fields around
`FEditorBulkData` (source bulk data, platform data, color-space/format fields; ASSETR-001.007). 3. StaticMesh
source-model bulk/section-info map layouts, packed-key selection (int64 versus int32-pair) and legacy
section-metadata gates (ASSETR-002.002; plus socket/raw-mesh boundaries). 4. `FReferenceSkeleton` and
retarget-source map per-version layouts, bone/transform widths and ordering; skeleton/animation-instance
fields (ASSETR-003.001; skeletal-mesh LOD render data ASSETR-003.002). 5. Compressed animation data codec
headers (`FCompressedAnimData`/ACL and others), curve codec framing, compressed track bounds,
streamed/per-platform animation tails (ASSETR-004.003–.005). 6. SoundWave cue-point/sound-node layouts,
streamed-audio platform blocks, current versus legacy compression flags; cooked-scope parts excluded
(ASSETR-005.005). 7. Enhanced Input `UInputMappingContext`/input-action/trigger/modifier native and tagged
struct layouts (ASSETR-007.004). 8. UMG widget instanced graph/delegate-binding layouts beyond named slots,
and any widget/slot native schemas (ASSETR-006.002; overlaps DESGAP-022). 9. AnimSequence platform-map branch
framing/entry layout and legacy versus current gates (ASSETR-004.003). 10. Generic asset-class `Serialize`
override chains and arbitrary class native schemas (ASSET-001.004) plus remaining asset-family-specific
sublayouts flagged in §11 (for example Niagara ASSETX-026.002/.003, LevelSequence ASSETX-029.002/.003,
ControlRig ASSETX-030.002/.003; state their coverage boundary rather than guessing). The remaining related
rows in the affected list cover material expressions and asset-user-data subclass semantics. 11.
`FEditorBulkData` save-side normalization/content-ID derivation overlaps DESGAP-026; Material
`FExpressionInput` constant tails overlap DESGAP-016; BGC sparse-class-data payloads overlap DESGAP-025;
legacy pre-FProperties/schema descriptors overlap DESGAP-001; world/level native fields overlap DESGAP-017.

### P2 · DESGAP-016 — FExpressionInput constant tail encodings and linear-color gate

Per-input-type constant value tail layouts after the use-constant gate (boolean/float/vector/color/texture and
related constant types), their widths/order/endianness, and the exact ordinal/gate for the linear-color path.

### P1 · DESGAP-017 — UWorld EditorViews/save condition and ULevel native ordering/TTransArray

`UWorld` `EditorViews` element layout and its exact presence/removal version window; the normative
save-versus-non-loading archive condition governing `Levels`/`CurrentLevel`/`URL` (spec 20 and 20.2 wording
differs); complete `ULevel` native field ordering including `ActorFolders`, `PlayFromHereActor`,
PIE/nav/visibility fields (`PrecomputedVisibilityHandler`, `PrecomputedVolumeDistanceField`, etc.) and legacy
`TTransArray` framing before conversion.

### P2 · DESGAP-018 — FStripDataFlags archive-compatibility presence gate

Which stored version axis/ordinal decides whether the strip-flags prefix is present for a given asset
serializer (including archive-compatibility and editor/filter context), and whether that rule is uniform
across asset serializers or class/branch-specific.

### P2 · DESGAP-019 — Legacy OptionProperty conversion layout and custom version

The `FLegacyFOptionPropertyCustomVersion` GUID words, applicable gate ordinals/version window, and the
conversion wire layout (field list, widths, order) for the legacy OptionProperty conversion. The currency/text
legacy branches also lack enumerated ordinals in the supplied specification.

### P3 · DESGAP-020 — Pre-361 UClass Interfaces field placement

The pre-361 `UClass` `Interfaces` field placement and entry layout, plus the related version-framework field
order before the gate.

### P1 · DESGAP-021 — GameplayTag/Asset-reference struct serialized layouts

Serialized layouts, including any custom native serializer behavior, for
`FGameplayTag`/`FGameplayTagContainer`, `FPrimaryAssetId`, `FDataTableRowHandle` and related asset-reference
structs: member names/types/order, tag name/container encoding, package/asset reference fields, row-handle
table/row fields, and version gates.

### P3 · DESGAP-022 — UMG WidgetInheritedNamedSlots gate/fixup semantics

The exact ordinal and name of `VER_UE4_WIDGET_INHERITED_NAMED_SLOTS` (named `WidgetInheritedNamedSlots` in the
unresolved list), and the exact pre-fixup versus post-fixup byte difference/logic for affected widget
payloads.

### P3 · DESGAP-023 — UAssetImportData JSON gate and migration semantics

The `VER_UE4_ASSET_IMPORT_DATA_AS_JSON` gate ordinal/owning key, the JSON string schema/member encoding inside
the gated form, and post-load migration/preservation behavior between legacy and JSON forms.

### P2 · DESGAP-024 — Split-segment offset marker ambiguity

Whether any summary offset/field formula concretely identifies split cooked layouts, what exact marker/value
or arithmetic indicates them, or whether the rule is intentionally textual/semantic; plus the normative
detection order between sibling split detection and magic/compression/data-resource checks.

### P2 · DESGAP-025 — BGC sparse-class-data payload layout (U-008)

The sparse-class-data payload encoding and how its property tags/records resolve against the BGC/class schema;
exact sparse-class-data field/record layout, tag ordering, and version gates.

### P2 · DESGAP-026 — FEditorBulkData save-side normalization/content-ID derivation (U-007)

Save-side flag normalization policy, exact placement/prefix emission rules on write, and the algorithm
deriving `BulkDataId`, placeholder `PayloadContentId`, `PayloadSize`, `OffsetInFile` and content-ID
recomputation after edits/writes.

### P3 · DESGAP-027 — BlueprintGuid deterministic fill/behavior for invalid values

Deterministic generated `BlueprintGuid` fill/replacement behavior for zero/invalid values, including when it
occurs, what inputs/algorithm generate a replacement, and whether the generated value is persisted on rewrite.

### P2 · DESGAP-028 — PersistentGuid/PackageGuid duplicate-comparison scope

The exact scope of duplicate-GUID semantic conflict comparison: whether summary `PersistentGuid` is compared
only with other summary GUID occurrences or also with lazy/Blueprint/package GUID fields, and whether
`PackageGuid` participates in the duplicate check.

### P2 · DESGAP-029 — Core-redirect/redirector fix-up table resolution (residual, narrow)

The engine-version/configuration-dependent redirect table format, key/target matching rules, fix-up
application order, and target-loading semantics.

### P3 · DESGAP-030 — Verse schema-only descriptor value encodings (residual, narrow; also deliberate scope
exclusion)

Tagged value encodings/layouts for the Verse descriptor names and any version gates, if such encodings are
defined at all.

### P3 · DESGAP-031 — Legacy metadata key remigration table (residual, narrow)

The legacy metadata key remigration mapping/table contents and schema, matching rules, and the explicit
semantic-migration request API/behavior.

### P3 · DESGAP-032 — WITH_EDITORONLY_DATA producer condition for DevNotes (residual, narrow)

Whether/where the producer `WITH_EDITORONLY_DATA` compiled-in condition is recorded in package files or
deterministically inferable, and how absence of DevNotes is classified.

### P2 · DESGAP-033 — Unnamed UEdGraphNode bitfield flag bytes (residual, narrow)

Names, bit positions, widths, ordering, semantics and version gates for the unnamed node flag bitfields.

### P2 · DESGAP-034 — Level-instance runtime behavior enum/flags (residual, narrow)

Width/encoding of the persisted level-instance runtime behavior field, enum numeric values/flag representation
and the gate behavior.

### P2 · DESGAP-035 — Data-layer deprecated/native fields and cross-export membership rules (residual, narrow)

Layouts of deprecated data-layer mapping fields and native-only `ExternalPackageDataLayerInstances`; exact
cross-export membership consistency/diagnosis rules between `AWorldDataLayers`, actor `DataLayerAssets`,
descriptor `DataLayers` and runtime cell data layers.

### P2 · DESGAP-036 — Metadata section extent and trailing unread bytes rule (residual, narrow)

A deterministic section extent/termination rule for metadata (and similar length-unbounded sections), whether
padding/trailing bytes are permitted, and how a validator locates the end/next-section boundary.

### P3 · DESGAP-037 — Pre-dependency legacy embedded asset-registry record boundary (residual, narrow; U-004
wording correction)

Pre-dependency (pre-521) embedded asset-registry dependency record layout/acceptance rule and version
boundary; whether older records must be rejected or decoded. This is primarily a
stale-wording/explicit-rejection boundary rather than a new layout gap for current records.

### P3 · DESGAP-038 — Legacy name/table sort tie-breaking and offset-table build defaults (residual, narrow)

Exact tie-breaking order/keys for name/table sorting and the legacy offset-table build-default configuration
rules (when a table is built and with which content).

### P3 · DESGAP-039 — DataResourceOffset 0/-1 sentinel policy discrepancy (residual, policy/documentation)

Whether source-loaded edits should normalize `0` to `-1` or preserve the raw sentinel, and whether the
specification should document/allow both sentinels. No new field layout is missing.

### P3 · DESGAP-040 — Legacy UUserDefinedEnum enumerator display-data gate (residual, narrow)

The exact ordinal for `StableUserDefinedEnumDisplayNames`, the pre/post-gate serialized/tagged layout of
enumerator display data, and post-load migration/preservation behavior.

## Policy and verification

- **Property conversion and reference write boundary:** `uasset_package_convert_property_value` covers numeric/Byte/Enum/string/name and Base/None FText retyping (`PSCALAR-005.001`, `PSTR-005.002`, `PVAL-014.005/006`); lazy-reference writes verify an existing target annotation (`PVAL-020.002`, `PVAL-024.002`); soft-path clearing reuses an existing null entry. Delegate/FieldPath writers exist; soft-path insertion/reindex (`OBJREF-003.003`, `OBJREF-009.007`, `OBJREF-011.002`), legacy aliases, unresolved `U-001` payload schemas and `RF_Load` bits (`U-009`) remain refused.
- **Documentation/policy inconsistencies (not missing binary layouts):** DISC-001/DISC-002 cover the
  `DataResourceOffset` `0` versus `-1` sentinel (`WRITE-004.005`, `WRITE-014.009`, `REJECT-007.002`,
  `VALID-003.008`, and related summary/validation rows; policy discrepancy). DISC-003 through DISC-007 are
  resolved/implemented compatible behaviour; DISC-008 records trailing-NUL ambiguity in legacy subpaths;
  DISC-009 records canonicalization versus preservation; DISC-010 records tag aliases; DISC-011 records
  pre-336 changelist interpretation; DISC-012 records GUID text formatting; DISC-013 (`RF_Load` mask) is
  tracked as `DESGAP-005`; DISC-014 records trailer CRC policy; DISC-015 records `LegacyUE3Version` write
  wording. U-004 registry framing is specified/implemented; stale partial-status wording in
  spec 31 should be corrected, not listed as a missing layout (pre-dependency boundary is
  narrow residual `DESGAP-037`). U-011 merge policy is out of scope. Not counted as missing
  specification layouts except where cross-referenced.
- **C ABI exception containment:** every `UASSET_API` export was audited; allocation-free
  release/count/pointer helpers are the explicit non-throwing exceptions. Status/allocation
  paths use allocation-free guard/catch handlers with staged outputs; allocation-failure
  injection covers representative open, decode, mutate, write and query paths. Exhaustive
  per-export injection remains a test-only residual for `REL-008.003`/`REL-008.004`.

Verified 27 Dec 2026 (not a release sign-off): 555/555 tests in Debug,
shared, Clang and GCC combined-sanitizer builds, 7/7 extended, Release build,
allocation coverage, install consumers.

Use pinned third-party algorithms. Track missing codecs, external schemas and
tests separately from format gaps. Opaque preservation is not semantic support.
Planning summary; IDs/evidence/recounts remain in version history.
Update totals only from a verified recount with revision and test scope.
