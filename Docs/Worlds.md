# Worlds

The simple API (`libuasset.h`) has no world-specific APIs, but its package,
object, property and dependency queries apply to `.umap` packages. All world,
level, actor and World Partition readers live under
[`include/libuasset/advanced/world/`](../include/libuasset/advanced/world/).

Public headers are the authoritative API contracts. See also
[APIConventions.md](APIConventions.md), [Properties.md](Properties.md),
[PackageCompatibility.md](PackageCompatibility.md) and
[Serialization.md](Serialization.md).

A walkthrough is in [`Examples/inspect_world.cpp`](../Examples/inspect_world.cpp).

## UWorld, ULevel and actor reads

- [`world.h`](../include/libuasset/advanced/world/world.h) and
  [`world_levels.h`](../include/libuasset/advanced/world/world_levels.h) decode
  the UWorld native prefix for the loading/saving archive (UE5 packages with
  authoritative script offsets) and the explicit non-loading archive mode
  (PersistentLevel, Levels, CurrentLevel, URL). Legacy EditorViews mode is
  rejected as unsupported because its layout is unspecified. They also read
  UWorld `StreamingLevels`, `ExtraReferencedObjects` and editor `Layers`.
- [`level_fields.h`](../include/libuasset/advanced/world/level_fields.h) reads
  documented ULevel, AWorldSettings, ULevelStreaming, AWorldDataLayers and
  UDataLayerInstance reflected fields.
- [`world_levels.h`](../include/libuasset/advanced/world/world_levels.h) and
  [`level_fields.h`](../include/libuasset/advanced/world/level_fields.h) decode
  ULevel reflected member properties (`LevelScriptActor`, `WorldSettings`,
  `WorldDataLayers`, build IDs/offsets, `MapBuildData`,
  `StaticNavigableGeometry`, `WorldPartitionRuntimeCell` and bounded
  `NavDataChunks` metadata), with variable payloads available separately from
  `uasset_package_decode_level_reflected_extras`. The ULevel `Actors` array is
  decoded in its TArray form; the legacy `TTransArray` form is rejected.
- [`world_levels.h`](../include/libuasset/advanced/world/world_levels.h) also
  exposes the reflected level actor membership API
  (`uasset_package_decode_level_reflected_actors` and related accessors). It
  reports strictly the stored reflected `Actors` array, distinguishing
  STORED/ABSENT/SKIPPED states and preserving null, local and import references
  together with order and multiplicity. It does not recover native-only
  `ULevel.Actors` membership and does not replace the byte-range native API
  (`uasset_level_native_actors_decode`); malformed or unsupported forms fail
  closed.
- [`world_actor_members.h`](../include/libuasset/advanced/world/world_actor_members.h)
  reads AActor fields and array members (`Children`, components, `Layers`,
  `DataLayerAssets` soft paths), UActorComponent `AssetUserData`, and the
  outer-based ownership/root API (`uasset_package_query_actor_containment`,
  `uasset_package_query_component_owner`,
  `uasset_package_resolve_actor_root_component`). Ownership/containment is
  derived from the stored outer chain only, reporting tri-state/proved results
  including unresolved imports and unproved classes, with no fallbacks.
- [`world_scene_components.h`](../include/libuasset/advanced/world/world_scene_components.h)
  and [`world_scene_transform.h`](../include/libuasset/advanced/world/world_scene_transform.h)
  expose a documented reflected scene profile — explicitly a library profile,
  not a verified stock-engine schema — covering `AttachParent`,
  `AttachChildren`, `AttachSocketName`, `RelativeLocation`/`Rotation`/`Scale3D`
  and `bAbsolute*` flags. Rotation representations are rotator or quaternion.
  Absent and skipped fields are distinguished and defaults are never
  fabricated. The world-transform resolver performs an offline TRS composition
  under the stated profile with deterministic blockers (missing/skipped parent,
  import, socket, absent absolute flags, unproved parent, cycle, unsupported
  nonuniform/mirrored/singular basis, invalid numerics); it does not claim
  engine runtime equivalence. A root component does not imply a null parent;
  an explicit null parent yields local TRS, and an absolute flag set true
  overrides its channel.
- [`world_composition.h`](../include/libuasset/advanced/world/world_composition.h)
  decodes World Composition tiles from a verified byte range or a
  `/Script/Engine.WorldComposition` export using the documented UE4=522 tile
  layout; older tile gates are rejected rather than guessed.
- [`verse_cells.h`](../include/libuasset/advanced/world/verse_cells.h) reports
  stored Verse cell summary fields. Accepted packages must have zero cell import
  and export counts.

Missing properties are reported through presence/count fields, not fabricated.
Malformed stored values fail with outputs unchanged.

## World Partition and OFPA

World Partition support is version/gate-sensitive and package-local:

- [`world_semantics.h`](../include/libuasset/advanced/world/world_semantics.h)
  and [`world_levels.h`](../include/libuasset/advanced/world/world_levels.h)
  discover a level's WorldSettings and WorldPartition references and classify
  whether a non-null WorldPartition reference exists. Imported WorldSettings are
  reported as non-local without guessed class validation.
- [`world_partition.h`](../include/libuasset/advanced/world/world_partition.h)
  decodes UWorldPartition native prefixes (normal and PIE-duplicate branches),
  documented reflected properties, OFPA actor key/path/package naming helpers,
  ActorMetaData Base64 wrappers, registry metadata lookups and runtime cell
  streaming data. Caller-supplied gates select branch-specific fields such as
  cooked StreamingPolicy; unknown or newer gates are not guessed.
- [`world_partition_descriptor.h`](../include/libuasset/advanced/world/world_partition_descriptor.h)
  decodes World Partition actor descriptors using
  `uasset_world_partition_versions`. The four descriptor-required gate streams
  must be present; missing streams fail closed. Version resolvers map only the
  documented custom-version GUID keys, so they cannot populate every required
  stream by themselves—callers must supply the missing gate values explicitly.
  Where a descriptor field has genuinely unspecified framing, decoding stops
  with an exact opaque tail and stop field; older or unknown gates are
  classified opaque or fail closed as documented.
- [`world_partition_runtime.h`](../include/libuasset/advanced/world/world_partition_runtime.h)
  decodes runtime cell data, cell object mappings, runtime cell properties and
  spatial-hash grid configuration; unspecified substructures such as property
  override elements and debug colors remain opaque.
- [`world_partition_registry.h`](../include/libuasset/advanced/world/world_partition_registry.h)
  discovers actor metadata tags from asset-registry objects already in the
  package. No external project or third-party asset registry is scanned.
- [`data_layers.h`](../include/libuasset/advanced/world/data_layers.h) validates
  `AWorldDataLayers` membership and collects cross-export data-layer membership
  observations. Unresolved external or unspecified correlation cases are
  marked explicitly; cross-export diagnostic rules are not invented.

Everything is single-package only: the library never opens external actor
packages, tile files, runtime projects or filesystem paths. APIs that need
external information take caller-supplied gates or callbacks. For example,
`uasset_package_validate_ofpa_external_packages` accepts a caller existence
probe callback and reports missing references without loading them.

## Validation

Domain validators return read-only reports without mutating package bytes:

- [`world_ownership_validation.h`](../include/libuasset/advanced/world/world_ownership_validation.h):
  outer-chain, PersistentLevel/WorldSettings class and actor/component ownership
  relationships; external package references are flagged unresolved, not opened.
- [`world_validation.h`](../include/libuasset/advanced/world/world_validation.h):
  in-package level-instance GUID uniqueness (inconclusive native boundaries are
  marked unverified) and single-package World Composition consistency with
  cross-package tile existence explicitly unverified.
- [`world_partition_validation.h`](../include/libuasset/advanced/world/world_partition_validation.h):
  OFPA package marker/registry metadata consistency and optional external
  package checking through a caller probe.
- [`data_layers.h`](../include/libuasset/advanced/world/data_layers.h):
  data-layer membership consistency observations.
- [`blueprint_validation.h`](../include/libuasset/advanced/blueprint/blueprint_validation.h)
  and [`validation_report.h`](../include/libuasset/advanced/validation/validation_report.h)
  cover Blueprint and package-wide layered validation respectively.

## Serialization limits

World serialization is deliberately partial, not full world/level/World
Partition synthesis. [`world_serialization.h`](../include/libuasset/advanced/world/world_serialization.h)
and related headers provide selected helpers for UWorld native prefixes,
WorldTileInfo/WorldComposition tile arrays, ULevel actor arrays, level-instance
GUIDs, data-layer name records and cell object mappings/streaming data. They emit
individual records or prefixes; updating export payloads, owning tagged property
streams, offsets and package layout remains the caller's responsibility through
the package/serialization APIs. Unsupported legacy layouts and cooked branches
are refused.
