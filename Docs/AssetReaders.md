# Asset Readers

The simple API (`libuasset.h`) has no specialized asset readers. It provides
the generic package/object/property contract and byte-preserving round trips,
which are the correct fallback for unknown or unsupported classes. Specialist
readers live under
[`include/libuasset/advanced/assets/`](../include/libuasset/advanced/assets/).

Public headers are authoritative API contracts. See also
[APIConventions.md](APIConventions.md), [Properties.md](Properties.md),
[PackageCompatibility.md](PackageCompatibility.md) and
[Serialization.md](Serialization.md).

## Classification

[`asset_types.h`](../include/libuasset/advanced/assets/asset_types.h) exposes
`uasset_asset_classify_class_path`, which returns an asset family and flags
(`has_tagged_properties`, `has_native_prefix`, `has_opaque_native_block`,
`requires_schema`, `reject_if_cooked`). Unknown classes succeed as
`UASSET_ASSET_FAMILY_UNKNOWN` with zero flags: use the generic contract and
preserve bytes. `uasset_package_inspect_asset_export` reports framed regions,
cooked indicators and exact opaque spans without guessing unknown layouts; its
layout validator and `validate_uncooked` helpers enforce documented bounds and
uncooked scope.

Specialized readers decode only their bounded, documented fields. Bytes outside
those fields remain opaque spans with exact offsets/sizes; they are never
reinterpreted, and none of these APIs load external packages.

## DataAsset, DataTable and schema-dependent reads

- [`data_asset.h`](../include/libuasset/advanced/assets/data_asset.h):
  DataAsset/PrimaryDataAsset snapshots expose class/object identity, reflected
  tag metadata and raw/decoded generic property values. `AssetBundleData` has no
  specified layout here and remains opaque. A validated payload encoder covers
  the documented composition.
- [`data_table.h`](../include/libuasset/advanced/assets/data_table.h) and
  [`asset_types.h`](../include/libuasset/advanced/assets/asset_types.h) decode
  `UDataTable` rows (row name plus self-delimiting RowStruct tagged stream).
  Row framing and raw bytes are recoverable without a schema, but semantic row
  field values require a caller-supplied RowStruct schema, a package-local
  resolved RowStruct (`..._resolved`), or an external-schema context with
  caller-registered packages (`..._resolved_with_context`). Missing, imported,
  inherited or mismatched schema fails with `UASSET_ERROR_SCHEMA_UNRESOLVED`;
  unmatched row tags and duplicate identities are rejected, not guessed.
- [`data_table_inspection.h`](../include/libuasset/advanced/assets/data_table_inspection.h)
  exposes all top-level tags, raw value spans, decoded supported values, raw row
  bytes and the exact custom Data section. Legacy row-struct path/name gates are
  reported as unresolved rather than invented. Encoders cover top-level
  properties plus rows from schema fields or validated pre-encoded row streams.

## Texture, mesh and material assets

- [`texture_readers.h`](../include/libuasset/advanced/assets/texture_readers.h):
  UTexture/UTexture2D prefix and export inspection decode strip flags, cooked
  branch, `bSerializeMipData` and opaque boundaries. Cooked platform blocks are
  opaque and no pixel/mip decoding exists; `Source`, `AssetImportData` and
  `LightingGuid` are located as opaque spans. A Source bulk prefix is classified
  only when it is exactly one recognized `FEditorBulkData` record; payload bytes
  are never decoded. Uncooked payload encoding appends caller-preserved opaque
  tail bytes and refuses the cooked branch.
- [`static_mesh_reader.h`](../include/libuasset/advanced/assets/static_mesh_reader.h):
  UStaticMesh native prefix through `LightingGuid`; Sockets, source model,
  section info, StaticMaterials and cooked render data remain one opaque tail.
  The older `NavCollision` reference requires a caller-supplied gate flag.
  Cooked data is rejected for uncooked scope; encoding emits the prefix plus
  caller opaque tail.
- [`material_asset_readers.h`](../include/libuasset/advanced/assets/material_asset_readers.h)
  and [`asset_types.h`](../include/libuasset/advanced/assets/asset_types.h):
  UMaterial inline shader-map block framing (opaque shader-map bytes, encode
  framing only), material cached-expression stream bounds, material subobject
  boundaries, expression-input prefixes and `FAssetImportData` JSON FString
  handling gated by the caller. `AssetUserData` base-class classification only
  accepts the documented exact base class; subclasses are not guessed.

## Animation and audio

- [`asset_animation.h`](../include/libuasset/advanced/assets/asset_animation.h)
  and [`animation_sequence_bounds.h`](../include/libuasset/advanced/assets/animation_sequence_bounds.h):
  UAnimSequence compressed-data gate, framing, track/skeleton map pairs, curve
  names and opaque-tail boundaries. DDC-vs-indexed curve names and bulk-flag
  gates are caller-supplied. Inline compressed bytes, codec headers and
  type-dependent curve payloads remain opaque; the platform-map branch is not
  parsed because its opaque boundaries are unspecified.
- [`audio_assets.h`](../include/libuasset/advanced/assets/audio_assets.h):
  USoundWave/USoundCue/USoundBase classification and inspection. SoundWave
  decodes flags, optional legacy compression FName, opaque cue/payload boundary
  and trailing `CompressedDataGuid`; SoundCue decodes its gated strip/graph
  prefix. Cue points, editor bulk payloads and streamed platform data remain
  opaque. Cooked waveforms are rejected for uncooked scope.

## UMG, AI and input assets

- [`umg.h`](../include/libuasset/advanced/assets/umg.h) reads the tagged
  `WidgetTree` object reference from WidgetBlueprint/GeneratedClass/UserWidget
  and decodes UWidgetTree `RootWidget`/`AllWidgets` references. It does not
  infer widget graph traversal, slots, templates or legacy fixups.
- [`ai_input_assets.h`](../include/libuasset/advanced/assets/ai_input_assets.h)
  reads BehaviorTree `RootNode`/`BlackboardAsset`, BlackboardData `Parent` plus
  bounded `Keys` metadata (element layout opaque) and `bHasSynchronizedKeys`,
  InputAction object-reference arrays, and InputMappingContext legacy mapping
  spans (mapping struct layouts opaque; no post-load migration).

## Gates, cooked data and failure boundaries

Specialized readers require documented field order and gates; callers supply
layout gates where version ordinals are not available from the package. Cooked
or filtered content is rejected where flagged (`reject_if_cooked`,
`uasset_asset_export_validate_uncooked`, per-family `validate_uncooked`), with
`UASSET_ERROR_UNSUPPORTED_COOKED`. Unsupported layouts return
`UASSET_ERROR_UNSUPPORTED_OPERATION`; missing schemas return
`UASSET_ERROR_SCHEMA_UNRESOLVED`; structural violations return malformed
statuses. Opaque tails stay preserved unparsed, and absent fields are exposed
through presence bits rather than empty invented values.
