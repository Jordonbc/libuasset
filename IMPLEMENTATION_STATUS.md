# libuasset implementation status

Audit: `bb1082c` · 23 December 2026 · C++23 / C ABI · Both ABI and package-info versions remain 1.

## Coverage

Snapshot of 2,064 capabilities. Only Yes counts as complete. Exclude N/A and unsupported by design; count
shared capabilities once. These figures measure requirements, not effort or code coverage.

| Dimension | Applicable | Yes | Partial | No | Unverified | Complete | N/A | Unsupported |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Deser | 1405 | 1248 | 15 | 131 | 11 | 88.8% | 606 | 53 |
| Ser | 1021 | 557 | 61 | 392 | 11 | 54.6% | 1011 | 32 |
| ABI | 1937 | 1563 | 17 | 351 | 6 | 80.7% | 105 | 22 |
| Tests | 2032 | 1570 | 9 | 445 | 8 | 77.3% | 32 | 0 |

| Area | Reporting category | Rows | Deser Yes/applicable (%) | Ser Yes/applicable (%) | ABI Yes/applicable (%) | Tests Yes/applicable (%) |
|---|---|---:|---|---|---|---|
| PKG | Package-level structures | 467 | 297/325 (91.4%) | 233/337 (69.1%) | 355/427 (83.1%) | 375/456 (82.2%) |
| PROP | Property values | 128 | 102/108 (94.4%) | 28/103 (27.2%) | 115/126 (91.3%) | 117/128 (91.4%) |
| NSTRUCT | Native structures | 91 | 62/69 (89.9%) | 15/39 (38.5%) | 71/91 (78.0%) | 69/91 (75.8%) |
| OBJ | Generic object serialization | 82 | 53/59 (89.8%) | 17/37 (45.9%) | 62/82 (75.6%) | 62/82 (75.6%) |
| SCHEMA | Reflection and automatic schema resolution | 39 | 30/35 (85.7%) | 0/5 (0.0%) | 29/39 (74.4%) | 29/39 (74.4%) |
| BP | Blueprint serialization | 116 | 89/96 (92.7%) | 0/21 (0.0%) | 89/115 (77.4%) | 83/116 (71.6%) |
| KISMET | Kismet bytecode | 9 | 5/8 (62.5%) | 0/3 (0.0%) | 5/9 (55.6%) | 6/9 (66.7%) |
| WORLD | World and World Partition | 120 | 63/78 (80.8%) | 15/82 (18.3%) | 79/118 (66.9%) | 74/118 (62.7%) |
| ASSET | Individual asset families | 184 | 103/142 (72.5%) | 3/47 (6.4%) | 103/180 (57.2%) | 101/181 (55.8%) |
| BULK | Bulk data and payloads | 30 | 18/21 (85.7%) | 1/12 (8.3%) | 19/28 (67.9%) | 19/29 (65.5%) |
| VALID | Validation and diagnostics | 390 | 264/298 (88.6%) | 84/104 (80.8%) | 325/348 (93.4%) | 330/388 (85.1%) |
| PRES | Preservation and reconstruction | 185 | 58/59 (98.3%) | 115/159 (72.3%) | 139/182 (76.4%) | 123/182 (67.6%) |
| META | Cross-cutting engineering/API/reliability/verification | 223 | 104/107 (97.2%) | 46/72 (63.9%) | 172/192 (89.6%) | 182/213 (85.4%) |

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
  packages created by `lu_package_create()`; source-loaded rewrites preserve stored versions and layout where
  possible.
- **Explicitly excluded inputs:** cooked/filtered packages, unversioned properties or unversioned-native
  packages, split cooked segments, packaged containers, text structured archives, legacy package compression,
  positive data-resource offsets, non-empty Verse cell tables, world tile info on UE4 below 522, and trailer
  version 0 are rejected rather than partially decoded.

## Work order

Target/base: 1,405 applicable Deser capabilities (excluding 606 N/A and 53 Unsupported by design). Current
status: 1,248 Yes (88.8%), 157 remaining = 79 exclusively spec-blocked, 11 mixed spec+other, 63 with no-spec
blocker, 4 unclassified; 1,248 are already implemented with existing specifications. Use the §12.3 area table
and the the gap register gap register. This ordering expresses dependencies, not time or effort estimates;
unsupported and excluded items are not targets.
- D0 — Close accounting/unclassified gaps: resolve the 4 unclassified Deser rows (VALID-007.010,
  COMPAT-003.022, COMPAT-004.006, COMPAT-007.003) and verify the 11 Unverified capabilities; ensure every
  applicable non-Yes row has a canonical blocker; preserve current behaviour and add missing test evidence
  where applicable.
- D1 — Resolve P0 specification gaps: DESGAP-003 (FText NamedFormat/delegate payload schemas) and DESGAP-004
  (named custom-version ordinals/GUID words/minima), plus any P0/P1 umbrellas in the gap register. Exit
  criteria: clean-room answers, version/gate tables, KAT/fixtures, and updated child affected IDs. These
  unlock broad property/text/asset families.
- D2 — Complete spec-sufficient Deser capabilities: implement the 63 remaining Deser capabilities with no
  Missing-specification blocker (and the 4 unclassified rows once confirmed spec-sufficient), following
  dependencies. Prioritise shared foundations and high-defect areas from §12.3: SCHEMA 30/35 (85.7%), KISMET
  5/8 (62.5%), ASSET 103/142 (72.5%), WORLD 63/78 (80.8%), PROP 102/108 (94.4%), NSTRUCT 62/69 (89.9%), OBJ
  53/59 (89.8%), PKG 297/325 (91.4%), VALID 264/298 (88.6%), PRES 58/59 (98.3%), META 104/107 (97.2%), BULK
  18/21 (85.7%), BP 89/96 (92.7%). Close all automated-test gaps for these rows. Exit: 1,311 Yes/1,405
  applicable (93.3%) if all 63 complete; up to 1,315/1,405 (93.6%) only if the 4 unclassified rows are
  spec-sufficient; remaining gaps are spec-blocked.
- D3 — Resolve P1 specification gaps: cover all P1 entries in the gap register, notably DESGAP-001
  (pre-FProperties UProperty), 002 (Kismet opcodes), 010 (WP descriptor property/component map), 011 (WP
  hash-set inputs), 015 (asset-native blocks bundle), 017 (UWorld/ULevel layouts), 021
  (GameplayTag/asset-reference layouts), and any additional P1 entries. Respect dependencies (e.g., 004 before
  gate-dependent entries). Exit: each gap closed in docs/vectors; implement affected children and tests;
  re-count.
- D4 — Resolve P2/P3 and residual gaps: finish remaining DESGAP-005..009, 012..014, 016, 018..020, 022..040
  (and any newer entries), implement/verify affected children, add both-endian synthetic fixtures and
  permitted real-package verification; ensure every missing-spec child is closed or reclassified as a
  deliberate exclusion with justification. Keep unsupported-by-design and out-of-scope comparison/merge parent
  rows excluded.
- D5 — Final verification: all 1,405 applicable Deser capabilities Yes (or explicit verified Unsupported
  reclassification), no applicable Unverified/Partial/No; independent recount; tests present; no regressions;
  historical/backward read-compatibility preserved.
### 15.2 Serialization to 100% of applicable capabilities (subsequent)
Target: 1,021 applicable Ser capabilities (excluding 1,011 N/A and 32 Unsupported by design). Current status:
557 Yes (54.6%), 464 remaining = 392 No + 61 Partial + 11 Unverified; 33 spec-only, 11 mixed, 419 no-spec, 1
unclassified (ENG-WRITE-019.003). Area deficits (Yes/applicable from §12.3): SCHEMA 0/5, BP 0/21, KISMET 0/3,
ASSET 3/47, BULK 1/12, WORLD 15/82, PROP 28/103, NSTRUCT 15/39, OBJ 17/37, PKG 233/337, PRES 115/159, VALID
84/104, META 46/72.
- S0 — Close unclassified/verification gaps and inventory: resolve ENG-WRITE-019.003; add missing tests for
  existing writer paths; ensure every remaining Ser row has a blocker classification.
- S1 — Core spec-sufficient writer foundation (largest 419 no-spec pool): complete foundational encoders in
  dependency order — binary/package layout/versioning/tables/references, tagged property stream,
  scalar/string/text/enum/container/struct/immutable/tagged struct writers, schema/reflection/descriptor
  emission, write-time validation and atomic failure. Use reader implementations as reference; no
  opaque-preservation substitute for semantic encode.
- S2 — Object/asset/Blueprint/world serializers and reconstruction: complete generic UObject property-set
  emission/reconstruction, asset-family encoders, blueprint/Kismet serialization (bytecode
  regeneration/rewrite only if specified; otherwise preservation boundary), world/WP/level writers; writer
  workflows for table/section mutation, index/remap engine, offset-table/trailer/ bulk regeneration,
  script-offset/property-size recomputation, relocation safeguards, unknown-data preservation, read/write
  symmetry. Close REL-016 optional streaming and remaining reliability/gap items as applicable.
- S3 — Spec-gated serialization: resolve the 33 spec-only + 11 mixed ser blockers through the gap register
  gaps (especially 003/004/015/017 etc.); implement affected writers; preserve legacy read-only paths
  (historical formats are reader compatibility paths, not write targets).
- S4 — Full serialization verification/maintenance: all 1,021 applicable capabilities Yes with tests;
  cross-platform/determinism/large-package verification; unsupported-by-design excluded; maintain public ABI
  contracts.

## Specification gaps

Use clean-room specifications and independent test vectors. Check version gates and both byte orders before
closing a gap. No Unreal Engine source access.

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

- **Documentation/policy inconsistencies (not missing binary layouts):** DISC-001/DISC-002 cover the
  `DataResourceOffset` `0` versus `-1` sentinel (`WRITE-004.005`, `WRITE-014.009`, `REJECT-007.002`,
  `VALID-003.008`, and related summary/validation rows; policy discrepancy). DISC-003 through DISC-007 are
  resolved/implemented compatible behaviour; DISC-008 records trailing-NUL ambiguity in legacy subpaths;
  DISC-009 records canonicalization versus preservation; DISC-010 records tag aliases; DISC-011 records
  pre-336 changelist interpretation; DISC-012 records GUID text formatting; DISC-013 (`RF_Load` mask) is
  tracked as `DESGAP-005`; DISC-014 records trailer CRC policy; DISC-015 records `LegacyUE3Version` write
  wording. U-004 registry framing is already specified/implemented and its stale partial-status wording in
  spec 31 should be corrected rather than listed as a missing layout (the pre-dependency boundary is recorded
  as narrow residual `DESGAP-037`). U-011 merge policy is out of scope. These items are not counted as missing
  specification layouts except where explicitly cross-referenced.

Reported Linux synthetic runs: 384/384 normal tests across GCC Debug, Release, shared, Clang and GCC sanitizer
configurations; 2/2 extended. Clang sanitizers blocked by missing compiler-rt. No native Windows or editor
interoperability inference.

Use pinned third-party algorithms. Track missing codecs, external schemas and missing tests separately from
format gaps. Opaque preservation is not semantic support.

This is a planning summary, not a per-capability ledger. Retain the detailed audit in version history for IDs,
evidence and recounts. Update totals only from a verified recount; record the revision and test scope.
