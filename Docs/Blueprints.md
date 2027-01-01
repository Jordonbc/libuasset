# Blueprints

The simple API (`libuasset.h`) has no Blueprint-specific graph, node, pin or
bytecode APIs. Use it for ordinary package handling: open/resolve metadata,
export lookup, generic tagged property access and byte-preserving round trips.
All Blueprint domain features live under
[`include/libuasset/advanced/blueprint/`](../include/libuasset/advanced/blueprint/).

Public headers are the authoritative API contracts. See also
[APIConventions.md](APIConventions.md), [Properties.md](Properties.md),
[PackageCompatibility.md](PackageCompatibility.md) and
[Serialization.md](Serialization.md).

A complete graph walkthrough is in
[`Examples/inspect_blueprint_graph.cpp`](../Examples/inspect_blueprint_graph.cpp).

## Format and version gates

Blueprint wire decoding takes a caller-supplied
[`uasset_blueprint_format`](../include/libuasset/advanced/blueprint/blueprint.h)
snapshot: byte order, UE4/UE5 object versions, Blueprint/Framework/Release
gates and editor-only-data presence. Package-bound `*_auto` decoders derive the
format with `uasset_package_blueprint_format`. Some required custom-version GUID
keys are not enumerated by the public specifications, so automatic resolution
returns `UASSET_ERROR_SCHEMA_UNRESOLVED` naming the missing stream instead of
guessing. Pass an explicit format when those streams are known.

`uasset_decode_context_to_blueprint_format` converts a
`uasset_decode_context` when all six required streams are present. Version
gates are also exposed in decoded pin types: `pin_category_normalized` and
`terminal_category_normalized` apply documented load-time category fixups
while the primary string fields keep stored text.

## Objects, graphs and semantic networks

- [`blueprint_objects.h`](../include/libuasset/advanced/blueprint/blueprint_objects.h)
  classifies Blueprint-family exports (Blueprint, generated classes, widget and
  animation Blueprints, user enums/structs, extensions, graphs/nodes) and decodes
  reflected tagged streams: known fields, variables, `PropertyGuids` maps, GUID
  lookups and variable descriptors. Unknown tags and unsupported values are kept
  with exact raw bytes (`unknown_field_count`, `opaque_value_count`, `get_tag_raw`).
- [`blueprint_graph.h`](../include/libuasset/advanced/blueprint/blueprint_graph.h)
  decodes `UEdGraph` and `UEdGraphNode` reflected payloads for proven family
  classes: node/subgraph reference arrays, scalar fields, tags, trailing native
  bytes and the raw export frame. Unrelated or unproven classes are rejected
  with `UASSET_ERROR_UNSUPPORTED_OPERATION`; malformed frames fail. Native
  owning-node pins are decoded separately or automatically from the node native
  tail; exact `UEdGraphNode` and documented native payload classes require full
  native-tail consumption while undocumented derived node classes preserve
  unknown class tails opaquely. Automatic pin discovery accepts exact
  `UEdGraphNode`, ancestry-proven derived node classes and documented
  `K2Node_*`/`EdGraphNode_*` subclasses with the same class-payload and trailing
  rules; CDO bodies, pre-optimized layouts and unrelated classes are rejected.
- [`blueprint_node_native.h`](../include/libuasset/advanced/blueprint/blueprint_node_native.h)
  classifies graph/node families (exact, ancestry-proven derived, documented
  `K2Node_*`/`EdGraphNode_*` native subclasses) and decodes/encodes the
  specification-defined native payloads after the Pins array:
  `FUserPinInfo` arrays for `UK2Node_EditablePinBase` and
  `UDEPRECATED_K2Node_CastPatchToType` (modern UE4 >= 456 layout; pre-456 old
  layout is unsupported), the `UK2Node_DynamicCast` `PureState` current
  enum-byte form (automatic decoding cannot select the pre-gate legacy bool32
  form because its gate ordinal is not enumerated; the explicit
  `uasset_blueprint_decode_dynamic_cast_payload_form` and
  `uasset_blueprint_encode_dynamic_cast_payload_form` APIs support both forms),
  zero-payload declared classes and opaque tails for undocumented
  derived classes. `decode_node_native` exposes Pins offset/extent, decoded
  pins/class payload, opaque tail and class path; `encode_node_payload`
  composes a full node payload from reflected fields, pins, class payload and
  tail.
- [`blueprint_graph_semantic.h`](../include/libuasset/advanced/blueprint/blueprint_graph_semantic.h)
  decodes a whole graph network (nodes with lean or complete pin snapshots and
  resolved `LinkedTo`, `SubPins`, `ParentPin` and
  `ReferencePassThroughConnection` endpoints), its derived/full pin graph,
  graph reflected metadata (`Schema`, GUIDs, flags, `Nodes`/`SubGraphs`
  counts) and raw node/subgraph reference accessors. The root export must be a
  proven `UEdGraph` family class and the `Nodes` tag an object-reference array;
  other shapes are rejected. Each node is `DECODED`, `PINS_UNAVAILABLE` (for
  example CDO or gate), `UNSUPPORTED_CLASS` or `MALFORMED`. Graph state is
  `EMPTY` when the `Nodes` tag is absent or a valid empty array;
  `has_nodes_property` distinguishes an absent tag from a present empty one.
  Null links are marked `is_null`; ambiguous identities set `ambiguous`; links
  that do not resolve remain `resolved == 0` with sentinel indices rather than
  being guessed. Null pin entries returned by
  `uasset_blueprint_graph_network_get_pin` likewise set `is_null` nonzero with
  all other fields zero, matching null link reporting.
- [`blueprint_graph_reconstruction.h`](../include/libuasset/advanced/blueprint/blueprint_graph_reconstruction.h)
  resolves a proven Blueprint-family export's graph role arrays
  (`UbergraphPages`, `FunctionGraphs`, `EventGraphs`,
  `DelegateSignatureGraphs`, `MacroGraphs`) by reflected property identity,
  classifies each reference entry and decodes local graph exports into semantic
  networks with graph metadata accessors. Malformed, unsupported-shape,
  non-graph, import and null references become explicit states instead of
  being synthesized. `uasset_blueprint_encode_graph_reflected_payload` composes
  reflected graph role payloads through the graph reflected payload encode API.
- [`blueprint_variants.h`](../include/libuasset/advanced/blueprint/blueprint_variants.h)
  and [`animation_blueprint.h`](../include/libuasset/advanced/blueprint/animation_blueprint.h)
  expose variant-specific fields: animation groups, user-enum display names,
  user-struct property IDs, animation Blueprint flags and TargetSkeleton.

Unsupported classes, malformed payloads and unknown/unsupported values are never
reinterpreted or synthesized; bounded raw bytes remain available through the
snapshot accessors.

## Validation and bytecode

- [`blueprint_validation.h`](../include/libuasset/advanced/blueprint/blueprint_validation.h)
  validates a package's supported Blueprint exports: duplicate or zero
  node/pin/variable/property GUIDs, pin owning-node and GUID identity, unresolved
  pin link/reference targets, graph node/subgraph references, variable GUID and
  `PropertyGuids` alignment. Unsupported ordinary exports are skipped; malformed
  recognized objects fail the pass.
- [`kismet.h`](../include/libuasset/advanced/blueprint/kismet.h) extracts and
  validates Blueprint/Kismet bytecode framing (size fields, stored blob bounds
  and offsets) and provides semantic script validation/parsing for documented
  tokens, operands and control-flow targets with explicit preservation modes.
  Bytes remain preserved; compiling Blueprints or regenerating bytecode from
  graph source is outside this library. `decode_kismet_opcodes` validates
  complete framed script blocks through the Kismet script codec;
  `regenerate_kismet_bytecode` reports the external compiler boundary, and
  layout-free sparse class data decode/encode reports the schema-required
  boundary.

## Encoding and limited edits

The Blueprint headers provide bounded, validated encoding helpers, not full
Blueprint synthesis:

- [`blueprint.h`](../include/libuasset/advanced/blueprint/blueprint.h) encodes
  pin types, pin references/arrays, full pin bodies and owning-node pin arrays.
  Pre-`EDGRAPHPINTYPE_SERIALIZATION` (UE4 < 324) layouts, invalid gates, bad
  references and counts over the documented cap are rejected.
- [`blueprint_graph.h`](../include/libuasset/advanced/blueprint/blueprint_graph.h)
  composes a reflected graph/node payload from ordered fields while preserving
  unknown tags, or rebuilds a payload from verbatim prefix/script/pins/tail
  regions, and applies pin link/identity updates to an owning-node pin array.
- [`blueprint_graph_reconstruction.h`](../include/libuasset/advanced/blueprint/blueprint_graph_reconstruction.h)
  encodes reflected Blueprint graph role payloads (`UbergraphPages` and sibling
  role arrays plus graph fields).
- [`blueprint_node_native.h`](../include/libuasset/advanced/blueprint/blueprint_node_native.h)
  encodes node class payloads (`FUserPinInfo` arrays, current or explicit
  legacy `DynamicCast` PureState), full node payloads and complete payload
  round trips, validating class/payload compatibility.
- [`blueprint_object_write.h`](../include/libuasset/advanced/blueprint/blueprint_object_write.h)
  encodes Blueprint native object payloads and modern variable descriptions.
  Layout-free BGC sparse-class-data decode/encode requires a resolved
  sparse-class schema; without one the boundary returns
  `UASSET_ERROR_UNSUPPORTED_OPERATION` and opaque bytes remain available.
  Blueprint compilation and bytecode regeneration from graph source are outside
  the library; use the documented Kismet script validation APIs on stored
  bytecode.

All encode helpers require self-consistent inputs and package tables, validate
gates and reject unsupported states atomically with unchanged outputs. They
produce component bytes or export payloads; integrating bytes into a package and
selecting the appropriate package writer remain caller responsibilities.
