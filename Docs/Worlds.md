# Worlds

The simple API (`libuasset.h`) has no world-specific APIs, but its package,
object, property and dependency queries apply to `.umap` packages. All world,
level, actor, class-ancestry and World Partition readers live under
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
- [`world_levels.h`](../include/libuasset/advanced/world/world_levels.h) exposes
  the reflected level actor membership API
  (`uasset_package_decode_level_reflected_actors` and related accessors,
  including a context variant for imported Level class ancestry). It reports
  strictly the stored reflected `Actors` array, distinguishing
  STORED/ABSENT/SKIPPED states and preserving order, null, local, import and
  duplicate references. The membership summary
  (`uasset_package_query_level_actor_membership`) keeps reflected and native
  evidence as independent channels: no native count is fabricated, native state
  is UNAVAILABLE with a blocker (FReleaseObjectVersion gate absent/conflict/
  invalid, legacy TTransArray unsupported, or verified byte range required), and
  the channels are never merged or prioritized. Non-authoritative local-export
  discovery is not membership. The existing raw byte-range native decoder
  (`uasset_level_native_actors_decode`) remains separate; package-level native
  ULevel actor layouts and legacy TTransArray remain spec-blocked
  (DESGAP-017).
- [`world_actor_members.h`](../include/libuasset/advanced/world/world_actor_members.h)
  reads AActor fields and array members (`Children`, components, `Layers`,
  `DataLayerAssets` soft paths), UActorComponent `AssetUserData`, and the
  outer-based ownership/root API (`uasset_package_query_actor_containment`,
  `uasset_package_query_component_owner`,
  `uasset_package_resolve_actor_root_component`). Each has a `_with_context`
  variant. Ownership and containment are derived from the stored outer chain
  only, reporting tri-state/proved results including unresolved imports and
  unproved classes, with no fallbacks or attachment/child inference; non-actor
  or non-component exports cannot confirm. Context affects class ancestry proof
  only: imported outer references remain unresolved (UNKNOWN, UNRESOLVED_IMPORT
  or IMPORT) and malformed or cyclic outer chains remain errors.
- [`world_scene_components.h`](../include/libuasset/advanced/world/world_scene_components.h)
  and [`world_scene_transform.h`](../include/libuasset/advanced/world/world_scene_transform.h)
  expose a documented reflected scene profile — explicitly a library profile,
  not a verified stock-engine schema — covering `AttachParent`,
  `AttachChildren`, `AttachSocketName`, `RelativeLocation`/`Rotation`/`Scale3D`
  and `bAbsolute*` flags. Rotation representations are rotator or quaternion.
  Absent and skipped fields are distinguished and defaults are never
  fabricated.
- The attachment chain query
  (`uasset_package_query_scene_component_attachment_chain`) follows stored
  `AttachParent` edges only, across the local package and packages already
  registered in the optional borrowed context. It preserves socket detail
  (named sockets are relationship detail, with no invented socket transform
  semantics), resolves attached parents through authoritative SceneComponent
  ancestry, and reports ABSENT/EXPLICIT_NULL/CONFIRMED/UNRESOLVED/CONTRADICTORY/
  CYCLE/LIMIT states with structured reasons. Attachment is never inferred from
  `AttachChildren`, actor roots, outer chains or ownership; asymmetry is not a
  contradiction.
- The world-transform resolvers perform an offline TRS composition under the
  stated profile, not engine runtime parity. They follow local and
  context-registered external `AttachParent` chains, report provenance
  identities, and support explicit caller boundary frames. A boundary frame is
  matched by exact (ASCII case-insensitive) canonical imported parent path and
  applied only to an unregistered imported edge; it is an explicit caller
  assertion, never applied to local edges, and never overrides registered
  missing/ambiguous exports or resolved unproved/mismatched ancestry. An
  explicit null parent is a root frame; an absolute flag explicitly true
  overrides its channel independently, while false inherits from the parent.
  Blockers cover missing/skipped fields, absent/imported/unproved parents,
  missing/ambiguous registered exports, unknown/named sockets, absent absolute
  flags, cycles and the 1024-node bound, invalid numerics, and unsupported
  nonuniform/mirrored/singular scale basis. Scale-composition edge rules beyond
  this documented offline model are unspecified and unsupported.
- [`world_composition.h`](../include/libuasset/advanced/world/world_composition.h)
  decodes World Composition tiles from a verified byte range or a
  `/Script/Engine.WorldComposition` export using the documented UE4=522 tile
  layout; older tile gates are rejected rather than guessed.
- [`verse_cells.h`](../include/libuasset/advanced/world/verse_cells.h) reports
  stored Verse cell summary fields. Accepted packages must have zero cell import
  and export counts.

Missing properties are reported through presence/count fields, not fabricated.
Malformed stored values fail with outputs unchanged.

## Class ancestry

[`world_class_ancestry.h`](../include/libuasset/advanced/world/world_class_ancestry.h)
resolves authoritative class ancestry against a requested canonical base class
path. It reports CONFIRMED_COMPATIBLE, CONFIRMED_INCOMPATIBLE, UNRESOLVED or
UNSUPPORTED with a structured reason, depth, provenance flags
(`matched_via_import_path`, `used_table_super`, `used_payload_super`,
`payload_verified`) and terminal identity (export/import, package identity and
borrowed package handle).

- Resolution follows local export/import chains and, only for packages already
  registered in the supplied borrowed `uasset_external_schema_context`, their
  imports. It opens no files and performs no directory scanning.
- Local class nodes require exact class identity (`/Script/CoreUObject.Class`,
  `/Script/CoreUObject.ScriptStruct` or
  `/Script/Engine.BlueprintGeneratedClass`). Class kind is never inferred from
  object names, suffixes, outer containment or engine class lists.
  BlueprintGeneratedClass chains use their stored super relation, not their
  metaclass.
- The raw class-reference entry resolves class objects; the export entry also
  treats an ordinary object export as an instance and starts from its
  `class_index`, so live-instance compatibility proof is distinct from
  class-object ancestry. Direct imported base-path matches can prove
  compatibility without external package identity.
- Export-table `SuperIndex` and decoded native payload `SuperStruct` are
  checked when available; disagreement is UNRESOLVED with contradiction reason
  and `payload_verified` zero. Unavailable/unsupported payloads fall back to
  the table relation with `payload_verified` zero; malformed references,
  payloads or stored outer chains fail with structured errors. Cycles,
  configured depth limits (default 128), non-class nodes, unregistered imports
  and ambiguous external exports are reported rather than guessed.

## External actor and object package inspection

[`world_external_actor.h`](../include/libuasset/advanced/world/world_external_actor.h)
inspects one standalone package as a possible OFPA external actor/object
package. Classification combines package-path OFPA evidence with authoritative
Actor ancestry and reports package identity, unique/multiple/unresolved or
unsupported Actor candidates, and separate reflected actor-field and descriptor
evidence. Role-aware class evidence (instance class, `ActorMetaDataClass`
parent-native, descriptor `BaseClass` and descriptor `NativeClass`) is exposed
without precedence; conflict flags cover same-role or authoritative
incompatibility only. Reflected and descriptor GUIDs report absent/agree/conflict
or one-sided provenance. `ActorLabel` is only the decoded descriptor field and
is never derived from export names, folders or tags.

Descriptor states distinguish ABSENT, UNAVAILABLE, MALFORMED and DECODED with a
blocker mask. A NULL versions argument uses the spec-enumerated resolver, which
normally leaves required streams absent; callers needing descriptor decoding
must supply complete explicit gate versions. Owning-level/package association
is reported NOT_STORED and never fabricated from names, paths or hashes. The
inspection never traverses or opens other packages; only registered context
packages are consulted for imported class ancestry.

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
  must be present; missing streams fail closed. The GUID words for
  `FUE5MainStreamObjectVersion`, `FUE5ReleaseStreamObjectVersion`,
  `FFortniteSeasonBranchObjectVersion` and
  `FUE5SpecialProjectStreamObjectVersion` are not enumerated in the clean-room
  specifications, so package/ActorMetaData resolvers map only spec-enumerated
  keys and cannot populate those required streams. No default or GUID is
  guessed; the unavailable state is exposed through blocker reporting, and
  callers must supply complete explicit gate values. Descriptor
  `PropertyPairsMap`, component descriptor and property-override payload tails
  remain opaque; older or unknown gates are classified opaque or fail closed
  as documented.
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

The library never opens, loads or scans external packages, tile files, runtime
projects or filesystem paths, and performs no hidden I/O. Advanced APIs that
need external information consult only borrowed packages already registered in
a caller-owned `uasset_external_schema_context` (the caller keeps them alive and
immutable), take caller-supplied gates, or use explicit caller callbacks such
as the OFPA external-package existence probe (which reports missing references
without loading them) or the callback-free registered-context OFPA validation
variant, which resolves discovered paths against borrowed
`uasset_external_schema_context` registrations only (a NULL context treats
every reference as missing; registered package contents are never inspected,
and no filesystem I/O occurs).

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
