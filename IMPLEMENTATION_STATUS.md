# libuasset implementation status

Audit: working tree based on `7a1147b` plus semantic decoding/authoring APIs · 29 Dec 2026 · C++23 / C ABI · ABI/package-info v1.
Measured snapshot; working-tree semantic additions verified 29 Dec 2026; counts remain the 27 Dec 2026 full ledger recount, unchanged. Not a release sign-off.

## Coverage

Snapshot of 2,064 capabilities. Only Yes is complete; N/A and unsupported-by-design excluded;
shared capabilities count once. Figures measure requirements, not effort/code coverage.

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

Standalone uncooked package I/O and in-memory editing. CLI tests public C ABI. No diff, merge,
VCS, application tooling or Blueprint execution.

- **Supported inputs:** single self-contained uncooked editor-authored `.uasset`/`.umap` packages,
  little-endian (`0x9E2A83C1`) or byte-swapped (`0xC1832A9E`) file tags, inline/end-of-package bulk
  regions and package trailers.
- **Accepted global versions:** legacy file version `-9..-1` (with the `0x000000F7` historical
  zero-offset repair), UE4 object versions `214..522`, UE5 object versions `0`/absent or
  `1000..1018`, licensee version `0`. Other global versions are rejected as `unsupported-version`.
- **Writer target:** UE 5.9 defaults (`Legacy=-9`, `UE4=522`, `UE5=1018`, `Licensee=0`) for packages
  from `uasset_package_create()`; source-loaded rewrites preserve stored versions/layout where possible.
- **Explicitly excluded inputs:** cooked/filtered packages, unversioned properties or
  unversioned-native packages, split cooked segments, packaged containers, text structured
  archives, legacy compression, positive data-resource offsets, non-empty Verse cell tables,
  world tile info on UE4 below 522 and trailer version 0 are rejected, not partially decoded.
- **Validation policy:** lenient (default) emits warning-only diagnostics with dual
  `DataResourceOffset` `-1`/`0` compatibility; strict escalates spec-classified anomalies and
  rejects any non-negative `DataResourceOffset` including `0`; suppress-warnings hides warnings
  but retains findings. Physical offset-table ranges, row spans, `ClassIndex == 0` non-UClass
  exports and `.bin` sidecars are rejected with structured diagnostics.

## Capability status

Target/base: 1,401 applicable Deser capabilities after resolving four unclassified writer-only
rows (VALID-007.010, COMPAT-003.022, COMPAT-004.006, COMPAT-007.003) as Deser N/A with
spec/code evidence; original ledger denominator 1,405. Unsupported/excluded items are not
targets. Current: 1,278 Yes (91.2% of 1,401; 91.0% of 1,405), 123 remaining = 21 Partial,
98 No, 4 Unverified. Blockers: 86 Missing specification only, 3 mixed specification plus
implementation/documentation, 34 non-specification (implementation, caller-schema,
architectural/cross-package, deliberate-scope or documentation; includes 4 Unverified). Use
area table/gap register.

- **Classification:** four writer-only rows resolve to Deser N/A with spec/code evidence; 11
  previously Unverified rows are 2 verified, 5 Partial and 4 environmental Unverified. Every
  non-Yes row retains a blocker.
- **Implemented coverage:** `include/libuasset/libuasset.h` exposes semantic metadata/
  lookup, immutable property snapshots, decoded value trees and typed edits (same-size
  scalars/text, proof-gated FString resizing,
  `uasset_property_snapshot_apply_nested_numeric_edit` for fixed-width numeric tree leaves).
  Edits require the originating live package and exact authoritative stream; stale/other-
  handle snapshots return preservation errors; unsupported layouts fail closed.
  `container_semantics.h` provides legacy schema resolution, typed modern/override/legacy
  container encode/transform and proof-gated package editing with recursive leaves. FText
  decode/encode/extraction, ParentClass/GeneratedClass metadata, canonical `fixed_containers`
  and distinct `string_containers` extraction covered. Ordinal access lives in
  `object_properties.h`; summary/table/dependency/mutation APIs in split headers (`name_types`,
  `name_table`, `summary_metadata`, `object_tables`, `raw`, `metadata_sections`).
  Property/struct/schema, validation, world/level, scale/memory and allocation-failure
  coverage remain; synthetic swap-endian, malformed/boundary and C ABI tests cover these paths.
- **Scale/memory verification:** `REL-010.002` is Yes; multi-GiB sparse fixtures exercise
  mapped, regular-file-copy and memory-copy opens above 2/4 GiB plus address-space-capped
  structured failures.
- **OFPA external package validation:** `WP-009.004` is Yes: caller-probe and callback-free
  registered external-schema-context validation cover imports, soft package/object refs and
  actor descriptors, reporting deduplicated missing dependencies without external
  I/O/fabricated payloads; descriptor extraction requires explicit or complete gate versions
  where specs omit named gate GUIDs.
- **DataTable schema resolution:** `ASSETM-002.004` Partial: local and context-registered
  `RowStruct`/`SuperStruct`/nested import schemas resolve/validate; external package files
  are never loaded.
- **Remaining blockers:** clean-room spec gaps and documented non-spec limits: legacy
  pre-FProperties UProperty, Kismet opcodes, FText NamedFormat/delegate payloads, named-only
  custom-version ordinals/GUIDs, asset-native blocks/codecs, WP descriptor/hash-set payloads,
  GameplayTag/asset-reference layouts, older world-tile/world/level ordinals, split-segment
  markers, metadata extent, legacy name hashes/RF_Load mask, pre-dependency registry details.
  Caller-schema, architectural, cross-package, out-of-scope, writer-side and platform/runtime
  checks remain (Windows mapped-file, big-endian host, editor lazy-loading). Undocumented
  fields/ordinals are not guessed.
- **Verification status:** evidence below; 100% spec-blocked; Windows/MSVC, big-endian, editor
  lazy-loading and exhaustive allocation injection unverified.

### Serialization status
Target: 1,021 applicable Ser capabilities (excluding 1,011 N/A and 32 Unsupported by design).
Current: 700 Yes (68.6%), 321 remaining = 90 Partial + 226 No + 5 Unverified. The
version-history ledger was reconciled with the baseline (563/1,021; six Ser Yes baseline
IDs recovered; five unresolved baseline Partial ID mappings documented) and verified
against code/tests. Totals/areas follow that recount.

- **Implemented foundation:** version-aware modern/legacy property tags, type trees, stream
  construction/edit/termination and packet-size backpatching; scalar, string, name, enum,
  FText history, reference, soft-path, delegate and FieldPath codecs; recursive
  Array/Set/Map/Optional encode/edit with override/legacy forms; schema-list/immutable/
  tagged/native struct writers; DataTable/DataAsset/asset record writers; Blueprint
  pin/type/graph/link/variable and generic object/native-object payload composition; safe
  append-only loaded import/export mutation with relocation proof; offset-table/trailer/
  bulk/metadata/world-tile reconstruction and final write validation; UWorld/World
  Partition/Level metadata prefixes; C ABI manifests and allocation sweeps. Writers preserve
  unmodified source bytes where supported; unsafe opaque relocation rejected.
- **Remaining blockers:** 90 Partial + 226 No + 5 Unverified = 321 rows include unresolved
  clean-room facts (`U-001`/`003`/`007`/`008`/`009`/`010`/`U-006` hash/descriptor layouts,
  legacy pre-FProperties schemas and RF_Load/name-hash/table defaults), deliberate scope
  exclusions (cooked/compressed/codecs, unversioned, split/container/text, cross-package
  looking-up/loading, arbitrary opaque index renumbering, diff/merge/VCS) and architectural
  safe-relocation limits. Item-level blockers/evidence remain in the recovered ledger/gap
  register; opaque preservation or caller-supplied tails are not semantic serialization.

## Semantic decoding additions

Package-derived context/Blueprint/WP resolvers (authoritative GUIDs only; missing streams fail
closed), package-aware Blueprint graph/pin APIs with resolved connections and per-export
payload/native classification. Auto Pins discovery remains exact-`UEdGraphNode`; null pins from
`uasset_blueprint_graph_network_get_pin` set `is_null`, other fields zero. Spec-blocked: Kismet
opcodes (U-010), Control Rig/RigVM/RigHierarchy/legacy MapBuildDataRegistry native layouts,
AnimBP native graph payloads and DESGAP-004 GUIDs; UAssetCLI also needs caller-managed packages
for arbitrary graph/level reconstruction.

Class ancestry: `world_class_ancestry.h` resolves local/import/context-registered chains with
compatible/incompatible/unresolved/unsupported states, reasons, depth, provenance flags and
terminal identity, using exact class-kind checks, BPGC super chains, SuperIndex vs payload
SuperStruct contradiction, and cycle/depth/malformed handling (no name/suffix/outer/class-list
inference); the export entry proves live instances from `class_index`, the raw entry requires
class objects.

Scene/world APIs: reflected level actor membership (stored `Actors`, STORED/ABSENT/SKIPPED,
order/null/imports/duplicates, context variant) and independent summary (native unavailable
with gate/TTransArray/byte-range blockers; no merge/discovery-as-membership; raw
verified-range decoder remains). Containment/owner/root and attachment/transform context
variants affect class ancestry only; imported ownership unresolved. Attachment chains traverse
registered packages, preserve sockets, report contradiction/cycle/limit states. Offline
transforms add canonical caller boundary frames for unregistered imported parents only
(assertion, not engine parity), documented flags/blockers and no defaults; extra scale rules
unspecified. External actor inspection combines OFPA path evidence with Actor ancestry,
unique/multiple/unresolved candidates, role-aware class evidence, GUID agreement, descriptor
ABSENT/UNAVAILABLE/MALFORMED/DECODED states/blockers, decoded-label-only and NOT_STORED level
association; no traversal. WP descriptor GUID words remain unenumerated: resolvers map only
spec-enumerated keys; callers need complete explicit versions and no guessed GUID/default.
UWorld legacy EditorViews, native UWorld/ULevel/TTransArray layouts and descriptor
property-pairs/component tails remain spec-blocked/opaque. No external package/filesystem I/O:
only caller-registered borrowed context packages, gates or callbacks.

## Semantic authoring additions

Simple API: transactional edit sessions (`uasset_package_edit_begin`, release/rollback/commit,
`apply_property`, `apply_object`) stage property mutations and object create/duplicate/modify/
remove with stale/live-change detection and rollback. Advanced headers `property_mutation.h`,
`package/transaction.h`, `package/references.h`, `objects/object_authoring.h` add path-addressed
nested property mutation (containers, optional, structs, strings, name, enum, text, delegate,
references, soft refs, FieldPath; version gates, byte order, legacy inner tags, snapshot/context
binding); transactional package authoring (names/imports/exports add/rename/remove/duplicate/
modify, typed fail-closed descendant-chain duplication, soft paths, typed reference scan/remap/
coverage, dependency refresh, payload authoring, reconstruction/preservation proofs, strict
policy preservation); reference integrity/dependency updates; fail-closed opaque/unknown/
unsupported layouts and schema/typed coverage; callback reentrancy/stale-state rules. Docs
updated: Properties, Serialization, Validation, PackageCompatibility, Integration,
APIConventions, GettingStarted. Tests total 620 (100-case RapidCheck mutation model, allocation
sweeps, both byte orders, strict policy, reference matrix, preservation/rollback, descendant
duplication, limits). Limits: opaque/unknown/native-tail/Blueprint/Kismet payloads fail closed;
raw structured insertion needs proved tag schema; enum edits need schema/caller resolver;
delegate edits payload-free; lazy reference retarget refused; legacy soft-path variant gates;
loaded-package constraints; asset/registry path-keyed duplication refused unless regenerated;
descendant duplication typed subtrees only; no generic metadata-section authoring beyond
dependency/flags; remap pure over unchanged inventory; schema-backed dependency refresh
fallback only proven reference-free.

## Specification gaps

Use clean-room specs and independent vectors. Check version gates and both byte orders before
closing gaps. No Unreal Engine source access.

### P1 · DESGAP-001 — Legacy pre-FProperties UProperty and plugin field layouts (U-002)

Per-legacy-UProperty-subclass field tables (width, order, gates), including `UBoolProperty` bitmask
layout; legacy `Children`/null framing; UE4 gates between 214 and `FCoreObjectVersion::FProperties=4`;
pre-`EnumProperties` enum encoding; plugin field classes. Permitted documentation treats pre-FProperties
payloads as unsupported/opaque.

### P1 · DESGAP-002 — Kismet bytecode opcode/operand stream (U-010)

The opcode enumeration, operand layouts, token encodings, reference encoding and sizes; the distinction
between `ScriptBytecodeSize` and `SerializedScriptSize`; and opcode/version gates.

### P0 · DESGAP-003 — FText NamedFormat argument-key encoding and dynamic delegate payload operation schemas
(U-001)

NamedFormat argument-key encoding class (`FString` vs `FTextKey`/`FText`) and prefix; complete
dynamic-delegate payload operation enumeration with per-operation layouts, widths and order; how
`SignatureFunction` determines payload length; payload operation version gates.

### P0 · DESGAP-004 — Named-only custom-version gate ordinals, GUID words and minima (U-009)

Numeric ordinals for named-only gates (including `TextFormatArgumentDataIsVariant`,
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

Exact v2 validation rules (magic handling, chunk-size bounds, summary consistency, field
order/widths/endianness, end-of-stream) and codec decompression parameter derivation.

### P2 · DESGAP-008 — World-tile UE4 sub-gate ordinals and FWorldTileInfo legacy layout

Numeric ordinals for the four UE4 world-tile gates and the FMB `WorldCompositionTile3DOffset` gate; exact
per-gate field deltas; additional `FWorldTileInfo` changes.

### P3 · DESGAP-009 — Trailer version-0 header layout and length formula

Exact v0 header field offsets and ordering, `HeaderLength` computation and validation, and legal `AccessMode`
values and entry classification rules.

### P1 · DESGAP-010 — World Partition descriptor FPropertyPairsMap/component descriptor/PropertyOverrides
payloads (U-006)

The `FPropertyPairsMap` entry key/value framing and count; the `ComponentDesc` payload field list; and the
`PropertyOverrides` element layout.

### P1 · DESGAP-011 — World Partition hash-set CellGuid / FGuid::Combine / CRC32 input serialization (U-006)

Exact MD5 byte sequence for hash-set GUID generation; `FGuid::Combine` definition; CRC32 chaining,
initialization and sort key; CityHash64 seed/input serialization for `FLevelInstanceID`.

### P2 · DESGAP-012 — UEnum native payload / native Names member layout

Exact native `UEnum` field layout, order, and widths; the pair encoding for the native `Names` member; and
version gates including the display-name gate.

### P2 · DESGAP-013 — FVariant native wire layout

Type-tag encoding and values, and per-variant payload widths and layouts.

### P2 · DESGAP-014 — FBox2D validity and FRandomStream/FOrientedBox member layouts

The `FBox2D` validity member name and presence; complete member names, types, and order for `FRandomStream`
and `FOrientedBox`.

### P1 · DESGAP-015 — Asset-native block layouts (U-007 remainder bundle)

1. `FMaterialInstanceBasePropertyOverrides` bitfield order/packing and migration gates;
`UMaterial`/`UMaterialFunction`/`UMaterialInstance` remaining native fields and legacy expression fixups
(ASSETM-003.002/004.003/005.003). 2. `FTextureSource` wrapper fields around `FEditorBulkData` (source
bulk data, platform data, color-space/format fields; ASSETR-001.007). 3. StaticMesh source-model
bulk/section-info map layouts, packed-key selection (int64 vs int32-pair), legacy section-metadata
gates (ASSETR-002.002; socket/raw-mesh boundaries). 4. `FReferenceSkeleton` and retarget-source map
per-version layouts, bone/transform widths/ordering; skeleton/animation-instance fields
(ASSETR-003.001; skeletal-mesh LOD render data ASSETR-003.002). 5. Compressed animation codec headers
(`FCompressedAnimData`/ACL etc), curve codec framing, compressed track bounds, streamed/per-platform
animation tails (ASSETR-004.003–.005). 6. SoundWave cue-point/sound-node layouts, streamed-audio
platform blocks, current versus legacy compression flags; cooked parts excluded (ASSETR-005.005).
7. Enhanced Input `UInputMappingContext`/input-action/trigger/modifier native/tagged struct layouts
(ASSETR-007.004). 8. UMG widget instanced graph/delegate-binding layouts beyond named slots and
widget/slot native schemas (ASSETR-006.002; overlaps DESGAP-022). 9. AnimSequence platform-map branch
framing/entry layout and legacy/current gates (ASSETR-004.003). 10. Generic asset-class `Serialize`
override chains and arbitrary class native schemas (ASSET-001.004) plus §11 asset-family sublayouts
(Niagara ASSETX-026.002/.003, LevelSequence ASSETX-029.002/.003, ControlRig ASSETX-030.002/.003;
state boundaries rather than guessing); related rows cover material expressions and asset-user-data
subclasses. 11. `FEditorBulkData` save-side normalization/content-ID derivation (DESGAP-026);
Material `FExpressionInput` constant tails (DESGAP-016); BGC sparse-class-data payloads (DESGAP-025);
legacy pre-FProperties/schema descriptors (DESGAP-001); world/level native fields (DESGAP-017).

### P2 · DESGAP-016 — FExpressionInput constant tail encodings and linear-color gate

Per-input-type constant value tail layouts after the use-constant gate (boolean/float/vector/color/texture and
related constant types), their widths/order/endianness, and the exact ordinal/gate for the linear-color path.

### P1 · DESGAP-017 — UWorld EditorViews/save condition and ULevel native ordering/TTransArray

`UWorld` `EditorViews` element layout and presence/removal version window; the normative
save-versus-non-loading archive condition for `Levels`/`CurrentLevel`/`URL` (spec 20/20.2 wording
differs); complete `ULevel` native field ordering including `ActorFolders`, `PlayFromHereActor`,
PIE/nav/visibility fields (`PrecomputedVisibilityHandler`, `PrecomputedVolumeDistanceField`, etc.) and legacy
`TTransArray` framing before conversion.

### P2 · DESGAP-018 — FStripDataFlags archive-compatibility presence gate

Which stored version axis/ordinal decides strip-flags prefix presence for an asset serializer (including
archive-compatibility and editor/filter context), and whether the rule is uniform or
class/branch-specific.

### P2 · DESGAP-019 — Legacy OptionProperty conversion layout and custom version

`FLegacyFOptionPropertyCustomVersion` GUID words, gate ordinals/version window, and conversion wire
layout (field list, widths, order). Currency/text legacy branches also lack enumerated ordinals.

### P3 · DESGAP-020 — Pre-361 UClass Interfaces field placement

The pre-361 `UClass` `Interfaces` field placement and entry layout, plus the related version-framework field
order before the gate.

### P1 · DESGAP-021 — GameplayTag/Asset-reference struct serialized layouts

Serialized layouts, including custom native serializer behavior, for
`FGameplayTag`/`FGameplayTagContainer`, `FPrimaryAssetId`, `FDataTableRowHandle` and related asset-reference
structs: member names/types/order, tag/container encoding, package/asset reference fields, row-handle
table/row fields and version gates.

### P3 · DESGAP-022 — UMG WidgetInheritedNamedSlots gate/fixup semantics

The exact ordinal and name of `VER_UE4_WIDGET_INHERITED_NAMED_SLOTS` (named `WidgetInheritedNamedSlots` in the
unresolved list), and the exact pre-fixup versus post-fixup byte difference/logic for affected widget
payloads.

### P3 · DESGAP-023 — UAssetImportData JSON gate and migration semantics

The `VER_UE4_ASSET_IMPORT_DATA_AS_JSON` gate ordinal/owning key, the JSON string schema/member encoding inside
the gated form, and post-load migration/preservation behavior between legacy and JSON forms.

### P2 · DESGAP-024 — Split-segment offset marker ambiguity

Whether a summary offset/field formula identifies split cooked layouts, any marker/value/arithmetic
indicating them, or whether the rule is textual/semantic; plus detection order between sibling split checks
and magic/compression/data-resource checks.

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

Duplicate-GUID semantic conflict scope: whether summary `PersistentGuid` compares only with other
summary GUID occurrences or also lazy/Blueprint/package GUID fields, and whether `PackageGuid` participates.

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

Layouts of deprecated data-layer mapping fields and native-only `ExternalPackageDataLayerInstances`;
cross-export membership consistency/diagnosis rules among `AWorldDataLayers`, actor `DataLayerAssets`,
descriptor `DataLayers` and runtime cell data layers.

### P2 · DESGAP-036 — Metadata section extent and trailing unread bytes rule (residual, narrow)

Deterministic section extent/termination rule for metadata and similar length-unbounded sections, whether
padding/trailing bytes are permitted, and how validators locate end/next-section boundaries.

### P3 · DESGAP-037 — Pre-dependency legacy embedded asset-registry record boundary (residual, narrow; U-004
wording correction)

Pre-dependency (pre-521) embedded asset-registry dependency record layout/acceptance rule and version
boundary; whether older records are rejected or decoded. Primarily a stale-wording/explicit-rejection
boundary, not a new layout gap for current records.

### P3 · DESGAP-038 — Legacy name/table sort tie-breaking and offset-table build defaults (residual, narrow)

Exact tie-breaking order/keys for name/table sorting and the legacy offset-table build-default configuration
rules (when a table is built and with which content).

### P3 · DESGAP-039 — DataResourceOffset 0/-1 sentinel policy discrepancy (residual, policy/documentation)

Whether source-loaded edits normalize `0` to `-1` or preserve the raw sentinel, and whether the
specification documents/allows both. No new field layout is missing.

### P3 · DESGAP-040 — Legacy UUserDefinedEnum enumerator display-data gate (residual, narrow)

The exact ordinal for `StableUserDefinedEnumDisplayNames`, the pre/post-gate serialized/tagged layout of
enumerator display data, and post-load migration/preservation behavior.

## Policy and verification

- **Property conversion/reference write boundary:** `uasset_package_convert_property_value`
  covers numeric/Byte/Enum/string/name and Base/None FText retyping (`PSCALAR-005.001`,
  `PSTR-005.002`, `PVAL-014.005/006`); lazy-reference writes verify existing target
  annotation (`PVAL-020.002`, `PVAL-024.002`); soft-path clearing reuses an existing null
  entry. Delegate/FieldPath writers exist; soft-path insertion/reindex (`OBJREF-003.003`,
  `OBJREF-009.007`, `OBJREF-011.002`), legacy aliases, unresolved `U-001` payload schemas
  and `RF_Load` bits (`U-009`) refused.
- **Documentation/policy inconsistencies (not missing layouts):** DISC-001/002 cover
  `DataResourceOffset` `0` vs `-1` (`WRITE-004.005`, `WRITE-014.009`, `REJECT-007.002`,
  `VALID-003.008`, related rows). DISC-003..007 resolved/implemented compatible behaviour;
  DISC-008 trailing-NUL ambiguity in legacy subpaths; DISC-009 canonicalization vs
  preservation; DISC-010 tag aliases; DISC-011 pre-336 changelist interpretation; DISC-012
  GUID text formatting; DISC-013 (`RF_Load` mask) tracked as `DESGAP-005`; DISC-014 trailer
  CRC policy; DISC-015 `LegacyUE3Version` write wording. U-004 registry framing
  specified/implemented; stale partial-status wording in spec 31 should be corrected, not a
  missing layout (pre-dependency boundary is residual `DESGAP-037`). U-011 merge out of scope.
  Not counted as missing layouts except where cross-referenced.
- **C ABI exception containment:** every `UASSET_API` export audited; allocation-free
  release/count/pointer helpers are explicit non-throwing exceptions. Status/allocation paths
  use allocation-free guard/catch handlers with staged outputs; injection covers representative
  open, decode, mutate, write and query paths. Exhaustive per-export injection remains a
  test-only residual for `REL-008.003`/`REL-008.004`.

Verified 29 Dec 2026 (not release sign-off): 620/620 Debug, Release, shared, Clang; 7/7
extended; install 1/1; examples built; sanitize both/gcc/clang 620/620; build-all/-r passed;
format clean; allocation coverage 0 pending.

Pinned third-party algorithms. Track missing codecs, external schemas and tests separately from
format gaps. Opaque preservation is not semantic support. Planning summary; IDs/evidence/recounts
remain in version history. Update totals only from verified recounts with revision and scope.
