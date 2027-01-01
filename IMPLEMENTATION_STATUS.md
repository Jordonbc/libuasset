# libuasset implementation status

Snapshot of library capability against the revised requirement baseline:
the 50 specification documents under `UnrealPackageFormat/Specifications/`
(including 13.3 Native Serializers, 13.4 Plugin Native Serializers,
19.2 Bytecode and 21.3 Plugin Asset Serializers). The baseline treats
specs 31/32 as static format closure with only external, historical,
intentionally unsupported and normative-policy remainders. The earlier
2,064-row capability ledger and its per-area counts are retired and
superseded by this 50-document baseline; this snapshot reports factual
capability coverage and explicit limits rather than invented percentages.
ABI/package-info versions remain 1. Not a release sign-off.

## Supported inputs, versions, and verification policy

- **Supported inputs:** single self-contained uncooked editor-authored
  `.uasset`/`.umap` packages; little-endian (`0x9E2A83C1`) or byte-swapped
  (`0xC1832A9E`) file tags; inline and end bulk regions; package trailers.
- **Accepted global versions:** legacy file version `-9..-1` (with the
  historical `0x000000F7` zero-offset repair), UE4 object versions
  `214..522`, UE5 object versions `0`/absent or `1000..1018`, licensee
  version `0`. Other global versions are rejected as `unsupported-version`.
- **Writer target:** UE 5.9 defaults (`Legacy=-9`, `UE4=522`, `UE5=1018`,
  `Licensee=0`) for `uasset_package_create()`; source-loaded rewrites
  preserve stored versions/layout where preservation is provable. No
  down-versioning or automatic adaptation to older layouts.
- **Rejected explicitly:** cooked/filtered packages, non-negative
  `DataResourceOffset` (including `0`), split cooked segments, packaged
  containers, text packages, unversioned properties/native, legacy package
  compression, standalone `.bin`/sidecar formats, non-empty Verse cell
  tables, world tile info on UE4 below `522`, out-of-range/newer custom
  versions, invalid custom revisions and malformed structures. Uncooked
  compressed bulk records require a framed legacy Zlib stream; legacy v1/v2
  compressed-stream framing is structurally validated but codec bitstreams
  remain external.
- **Validation policy:** lenient (default) reports warning-only diagnostics
  where rules allow; strict escalates spec-classified anomalies;
  suppress-warnings hides warning output but retains findings.
  `DataResourceOffset` other than `-1` is rejected in every validation mode
  (values below `-1` are malformed). Physical offset-table ranges, row
  spans, `ClassIndex == 0` non-UClass exports and `.bin` sidecars reject with
  structured diagnostics. `SavedHash` verification is opt-in.
- **Verification policy:** format behaviour is derived from the clean-room
  static specification and exercised with synthetic fixtures and
  independent/static vectors. No Unreal Engine source, assets, examples or
  engine runtime validation are used; tests do not establish Unreal Editor
  interoperability. Windows and big-endian runtime paths are implemented
  but untested in this repository's environment.

## Implemented capabilities

### Core packages, properties and schemas

- Package open/read from files or memory, create, validate and write to
  memory or file; little-endian and byte-swapped handling; summary,
  version/custom-version gates, name/import/export tables, dependencies,
  metadata, thumbnails, asset registry, offset table, trailers, bulk data
  and package-level diagnostics. Import/export package-index fields are
  validated at parse; the structured package writer validates final write
  invariants and depends-map array count/index rules. Trailers parse v0, v1
  and v2 read-only (v0 29-byte header with legacy AccessMode and 44-byte
  entries; v1 28-byte header/45-byte entries); the writer constructs v1/v2
  and defaults to v2, with v0 read-only. Local trailer payload
  FCompressedBuffer headers are fully validated (method, CRC, block table,
  TotalRawSize against entry RawSize).
- Simple API (`libuasset.h`): metadata and object lookup, immutable property
  snapshots, decoded value trees, typed edits (same-size scalars/text,
  proof-gated FString resizing, nested numeric leaves), dependency and
  reference queries, and transactional edit sessions (begin, apply
  property/object, rollback/commit).
- Advanced property/schema APIs: tagged property tags/type trees/extensions,
  scalar/bool/byte/enum/name/string/name-ref values, FText histories including
  NamedFormat and schema-derived delegate payloads, delegates, FieldPath,
  object/soft references, containers with modern/legacy/override/optional
  encodings, legacy `OptionProperty` conversion and legacy pre-FProperties
  schema classes, modern struct serialization modes, core/float/native/
  native-shape structs, native and plugin native struct serializers, schema
  resolution, and conversion/edit APIs. Native struct coverage includes
  FFieldPath owner gating, FInstancedStruct legacy header, FontData gating,
  PerPlatformFrameRate, soft-object/class path forms and property-bag
  version checks. Local-schema delegate payload resolution and FText
  NamedFormat hook sorting are implemented.

### Blueprints, bytecode, worlds and asset families

- Blueprint object/class/pin/graph readers and variants; Blueprint export and
  native layouts; exact, ancestry-proven derived and documented
  `K2Node_*`/`EdGraphNode_*` graph/node classes; automatic owning-node pin
  discovery with strict documented-class trailing rules; documented K2 native
  payloads (`FUserPinInfo` for `EditablePinBase`/`CastPatchToType`, current
  `DynamicCast` `PureState` byte plus explicit legacy bool32 form APIs,
  zero-payload `BitmaskLiteral`/`GameplayCueEvent`) and opaque tails for
  undocumented derived classes; full semantic graph networks with derived/full
  pins, links, endpoints, reflected metadata and raw node/subgraph reference
  accessors; Blueprint graph role reconstruction
  (`UbergraphPages`/`FunctionGraphs`/`EventGraphs`/`DelegateSignatureGraphs`/
  `MacroGraphs`) and reflected graph payload encoding; Kismet bytecode framing
  plus semantic decode/validate/encode for the documented script block, opcode
  script validation, operand encodings, token/operand set, control-flow
  targets and preservation modes; bytecode count/framing checks, owner-gate
  tri-state selection and target validation are enforced.
- World/map readers and writers: UWorld/ULevel native and reflected data,
  actor/component/scene queries and ownership/ancestry/attachment chains,
  level actor membership, streaming/world settings/level instances/data
  layers/world composition, and World Partition/OFPA descriptors, external
  actor resolution, naming/hash formulas, runtime cell tagged-layout
  mapping, per-entry actor-descriptor component payloads, malformed OFPA path
  diagnostics, runtime cell metadata and validation. Legacy UWorld
  `EditorViews` and ULevel `TTransArray` forms are rejected as unsupported.
- Asset families: data tables/data assets, materials, textures,
  static/skeletal meshes and native serializers, animation sequences/bounds,
  audio assets with cue points/streamed chunks/seek tables, SoundWave
  sequence/streaming layout and SoundCue strip-conditional graph, texture
  derived-data distinct triplets, UMG, Enhanced Input, common engine asset
  native blocks and plugin asset serializers (`plugin_assets.h`:
  classification, decode, encode, validate, field access, registry
  uniqueness and truthful capability metadata). Conformance helpers cover
  documented audio, UMG/input, NNE, curve-table prefix, FBX scene JSON and
  engine-residual cases.
- Plugin asset serializer coverage classifies/decodes/encodes/validates
  documented plugin asset classes and structs, with capability states for
  custom native, structured, migration/fixup, no-payload and externally
  blocked identities, optional migration/tagged struct paths, unique
  registry entries and capability metadata that distinguishes class
  contracts from executable payload codecs.

### Comparison, merge, validation, inspection and transactions

- Semantic comparison (`comparison.h`) with content, full-editor,
  compatibility and byte profiles; separate byte-identical and semantic-equal
  verdicts; grouped byte ranges, structured differences, normalization
  reasons and opaque-region markers; opaque regions are reported rather than
  asserted equal.
- Three-way merge (`merge.h`) with explicit base/ours/theirs inputs, conflict
  and auto-resolution reporting, stale metadata/registry flag, output
  generation, and failure/validation on unwritable outcomes.
- Validation (`validation`) plus semantic consistency, soft dependency,
  world/ownership and layer reports; structural and round-trip preservation
  checks; selective inspection (`section_inspection.h`) for in-memory,
  positioned-file and mapped inputs, summary validation, selected-section
  decoding/validation, semantic object metadata and dependency snapshots
  without full payload reads.
- Transactional package authoring (`transaction.h`, `object_authoring.h`,
  `property_mutation.h`, `references.h`): table/import/export mutation,
  object create/duplicate/modify/remove, nested path mutation, payload
  authoring, reference scanning/remapping, dependency refresh, preservation
  proofs and fail-closed limits for unproved layouts.

## Remaining limitations by classification

These are implementation/consumer boundaries; the static format baseline
itself is closed with no unresolved format-enumeration gaps.

### Externally blocked

- Codec bitstreams and external runtime implementations: Oodle/Zlib/LZ4HC/
  LZ4, shader bytecode, RHI/Nanite GPU page-stream decode, ray-tracing
  BVH/node/quantized mesh, virtual-texture/distance-field encoder/config
  runtime, GPU buffer runtime fetch, compressed audio codecs
  (Vorbis/Opus/Bink/RAD/ACL) and DNA binary container. Legacy v1/v2
  compressed-stream framing is structurally validated, and uncooked
  compressed bulk records require a framed legacy Zlib stream, but codec
  bitstreams remain external.
- Texture virtual/derived encoding requires caller-supplied outer opaque
  tails/caller bytes where those outer regions are unspecified.
- Engine-generated/runtime validation: real UE 5.9 packages,
  round-trip/comparison/merge/validation against engine output, numeric
  hash/cell identity validation and lazy editor-bulk loading.
- `FEditorBulkData` save-side flag normalization/content-ID derivation is not
  implemented as a semantic write service (external/runtime-verification
  boundary).
- Platform/runtime coverage: Windows mapped-file and other non-Linux paths,
  and big-endian runtime behaviour, are implemented but not verified in this
  repository's test environment.

### Historically blocked

- Removed/pre-5.9 legacy classes and serializers with no current read
  implementation.
- Pre-324 pin-type bodies and pre-400 bytecode content (only field order and
  skip/seek boundaries are documented; content skipped).
- Pre-456 `FUserPinInfo` old layouts are not specified and are rejected.
- The `DynamicCastNodesUsePureStateEnum` gate ordinal is not enumerated by the
  public specification: automatic `UK2Node_DynamicCast` decoding uses the
  current enum-byte form only, while the legacy pre-gate bool32 wire form is
  available only through the explicit form APIs.
- Historical payload evolution beyond recorded absence gates (for example
  pre-521 registry dependency evolution).

### Intentionally unsupported (normative rejection policy)

- Cooked/filtered packages, split cooked segments, packaged containers,
  unversioned properties/native packages, text structured-archive packages,
  legacy package compression, non-negative `DataResourceOffset`, non-empty
  Verse cell tables, out-of-range trailer format versions, unsupported
  world-tile combinations and out-of-range versions. Trailer v0 is
  read-only (construction refused), not unsupported for reading.
- Unversioned property serialization (byte-complete reader needs external
  schema/defaults), text-format per-object semantic schema, and legacy
  pre-324/pre-optimized Blueprint pin layouts.
- No Blueprint graph compilation/VM execution, no external package discovery
  beyond caller-registered packages, and no automatic down-versioning.

### Unspecified or opaque-preservation boundaries

- UWorld/ULevel native decode stops at `FURL`/native tail as opaque; `FURL`
  field widths are unspecified.
- World Partition actor descriptor `FPropertyPairsMap` (`Properties`) layout
  is unspecified: decoding stops with a blocker rather than guessing; the
  actor descriptor `Properties` region remains an opaque stop.
- Static-mesh LOD resource post-prefix fields are exposed as an opaque tail
  only.
- Morph delta batch header is preserved as an opaque 10-dword (40-byte) wire
  record; bit-level packing is not interpreted. Legacy packed-normal morph
  tangent layout is unsupported.
- Builtin delegate payload decoding imports non-CoreUObject and local-schema
  boundaries; container-nested schema structs fail closed.
- FInstancedStructContainer counting mode, and schema-dependent
  overridden-node/property-bag descriptors without caller-supplied sizes,
  fail closed.
- Kismet `InstrumentationEvent` archive layout ambiguity is fail-closed.
- Unproven native graph/node subclasses resolve to UNKNOWN and are rejected;
  unknown derived class tails are preserved opaquely rather than interpreted.
- Layout-free BGC sparse class data that cannot expose its sparse-class data
  boundary remains opaque; semantic sparse decode/encode requires a resolved
  sparse-class schema. Blueprint compilation and bytecode regeneration from
  graph source remain external.
- Cooked streaming SoundWave requires the explicit-gate sequence API
  (`uasset_sound_wave_sequence_decode`); allocation-free legacy native decode
  defaults to uncooked/non-streaming.
- Legacy UWorld `EditorViews` and ULevel `TTransArray` forms are rejected
  rather than read or written.
- Undocumented fields/ordinals are not guessed; unknown custom-version GUIDs
  are preserved and reported as warnings; unknown/opaque payloads fail closed
  or round-trip opaquely rather than receiving semantic support. Opaque
  preservation is not semantic decoding.

### Normative policy choices

- Merge default resolution policy and the conflict/auto-resolution reporting
  schema (specs 25/26) are implementation policy choices, not format-defined
  behaviour; conflicts are reported explicitly and callers must honour them.
- Validation strictness, preservation levels and rejection policy choices may
  be stricter than the reference engine and do not fabricate recovered or
  partially decoded content.

## ABI and API notes

- Public C ABI is C11-compatible; `UASSET_ABI_VERSION` and
  `UASSET_PACKAGE_INFO_VERSION` remain `1`. Revised-spec conformance
  additions are additive header/export extensions; no ABI version bump is
  claimed.
- `include/libuasset/libuasset.h` remains the simple self-contained API;
  specialized workflows live under `include/libuasset/advanced/<domain>/`;
  both layers call one private C++ implementation.
- Public headers are authoritative contracts. Additive coverage includes
  Kismet bytecode, plugin/native structs and assets, world/OFPA, comparison
  and merge, bulk/trailer/custom-version rules and selective/transaction
  APIs; `uasset_sound_wave_sequence_decode` is an additive export and the
  public export manifest is updated. Callers should use capability bits and
  structured statuses rather than infer support from version values alone.
- Documentation lives in `README.md` and `Docs/`; this file is the
  coverage/limitations snapshot, not an API catalog or implementation history.
