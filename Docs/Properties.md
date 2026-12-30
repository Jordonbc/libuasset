# Properties

This guide explains the simple top-level property workflow and points to the
advanced property interfaces when you need lower-level control. The simple API
header is [`libuasset.h`](../include/libuasset/libuasset.h). Ownership, status
handling, and option struct conventions are in [APIConventions](APIConventions.md);
property-dependent format limits are in
[PackageCompatibility](PackageCompatibility.md).

See the runnable examples
[`inspect_properties.cpp`](../Examples/inspect_properties.cpp) and
[`edit_property.cpp`](../Examples/edit_property.cpp).

## Simple workflow

1. Open a package (`uasset_package_open_file` or `uasset_package_open_memory`).
2. Locate an export. `uasset_package_find_export_by_path` matches canonical
   paths ASCII case-insensitively without redirects or external loading;
   `uasset_package_get_export_path` resolves a zero-based export index.
3. Call `uasset_package_read_properties(package, export_index, &snapshot,
   &error)` to obtain an immutable snapshot of the export's top-level property
   stream. Release it with `uasset_property_snapshot_release`.
4. Enumerate with `uasset_property_snapshot_count` and
   `uasset_property_snapshot_get_info` to obtain each property's ordinal,
   resolved name, root type name, effective static array index, and whether
   the index was formally stored. Alternatively query with
   `uasset_property_snapshot_find` using a
   `uasset_property_query`; it distinguishes `UASSET_LOOKUP_FOUND`,
   `UASSET_LOOKUP_AMBIGUOUS`, and `UASSET_LOOKUP_ABSENT`.
5. Decode one ordinal with `uasset_property_snapshot_decode(package, snapshot,
   ordinal, &tree, &error)`. Release the tree with `uasset_value_tree_release`.
6. Inspect nodes with `uasset_value_tree_node_count` and
   `uasset_value_tree_get_node`; copy text aspects with
   `uasset_value_tree_get_text`.

An absent property is an explicit `ABSENT` lookup result. Unsupported object
framing, malformed streams, or unsupported value encodings return an error and
do not produce an empty snapshot or a synthesized value.

### Reading snapshots and value trees

`uasset_property_info` strings are caller-owned `uasset_string` values released
with `uasset_string_release`. Snapshots are immutable; count/get_info/find
discovery can outlive the package, but decode and edits require the live,
unmutated originating package handle.

A decoded value tree is a depth-first node array with node `0` as the root.
Each `uasset_value_node` exposes its `category`, `role`, parent/child/sibling
links, `child_count`, effective `array_index`, `element_count`, and scalar
fields (`boolean`, `signed_integer`, `unsigned_integer`, `floating_point`).
Categories include scalar bool/integer/unsigned/float/string/name/enum, text,
reference, delegate, field path, struct, array, set, map, optional,
byte-array, and unknown. Roles identify roots, elements, set/map members and
removals, map keys/values, optional values, fields, text/delegate fields,
override states, and field-path segments. Unknown categories preserve exact
wire bytes rather than inventing semantics.

Text aspects are selected with `uasset_value_text_field`:
`UASSET_VALUE_TEXT_STRING` for string nodes, `UASSET_VALUE_TEXT_NAME` for
name/enum/delegate nodes, `UASSET_VALUE_TEXT_REFERENCE` for reference paths
(empty for null), and `UASSET_VALUE_TEXT_FIELD_NAME` for struct-field or root
field names. Asking for an aspect the node does not have returns
`UASSET_ERROR_UNSUPPORTED_OPERATION`.

Decode limits are 64 depth levels, 65,536 nodes, 8 MiB of saved bytes, and
4 MiB of text. Inputs exceeding these bounds fail instead of truncating. The
advanced [`limits.h`](../include/libuasset/advanced/package/limits.h) API can
configure parsing limits for packages opened with the limits-aware entry points.

### Edits

Apply one typed top-level replacement with
`uasset_property_snapshot_apply_edit`. `uasset_property_edit.kind` selects the
replacement kind and the value field:

| Kind | Replacement field | Notes |
|---|---|---|
| `UASSET_PROPERTY_EDIT_BOOL` | `boolean` (0 or 1) | In-place boolean bit replacement |
| `UASSET_PROPERTY_EDIT_INT64` | `integer` | Must match a fixed-width signed numeric property; range checked |
| `UASSET_PROPERTY_EDIT_UINT64` | `unsigned_integer` | Fixed-width unsigned numeric property; range checked |
| `UASSET_PROPERTY_EDIT_FLOAT64` | `floating_point` | Fixed-width float/double property |
| `UASSET_PROPERTY_EDIT_STRING` | `text` (UTF-8) | Same-width replacement first; different width only through proof-gated preservation |
| `UASSET_PROPERTY_EDIT_NAME` | `text` (UTF-8) | Must resolve to one existing package name-table entry; no names are added |
| `UASSET_PROPERTY_EDIT_REFERENCE` | `text` canonical path, or `NULL` for null | Resolves to an existing import/export or package path; empty string is invalid |

The stored property type must match the edit kind: scalar widths and signedness
are validated, Bool requires 0 or 1, Name edits reject missing or ambiguous
names, and Reference edits support object, class, interface, weak and lazy
reference tags. Lazy references accept only null or unchanged values; a lazy
retarget is refused. Reference text must match a unique package object (or the
package path); missing or ambiguous paths fail with `UASSET_ERROR_INVALID_ARGUMENT`.
Unsupported property encodings or layouts fail with
`UASSET_ERROR_UNSUPPORTED_OPERATION` or a preservation error rather than being
treated as absent; an absent ordinal is an invalid argument, never an implicit
no-op.

Top-level edit preservation rules:

- Fixed scalars, names, and references are same-size in-place replacements.
  The library verifies the complete authoritative stream and selected tag/value
  before committing.
- String resizes proceed only when unrelated package layout, sibling
  properties, and original bytes can be preserved; otherwise the edit is
  refused without changing the package.
- A snapshot or value tree from another package handle, or one that no longer
  matches the current stream (stale after any mutation), fails with
  `UASSET_ERROR_PRESERVATION` and leaves the package unchanged.
- A successful edit consumes/stales the snapshot. Read a fresh snapshot before
  another edit. Edits never write a file; use the normal writer in
  [Serialization](Serialization.md).

For a struct root, `uasset_property_snapshot_apply_nested_numeric_edit` can
replace one direct fixed-width numeric leaf (`INT64`, `UINT64`, or `FLOAT64`)
using a node decoded from that exact snapshot. The snapshot, tree, and package
must share the same origin; other leaf kinds, nonnumeric nodes, or mismatched
trees fail, and success stales the snapshot. This is not general nested
editing.

### Semantic edit sessions

For nested structs, containers, maps, optionals, strings, names, references,
text and delegates, use an edit session from `uasset_package_edit_begin`.
`uasset_edit_session_apply_property` applies one path-addressed mutation
(`UASSET_EDIT_REPLACE`, `UASSET_EDIT_INSERT`, `UASSET_EDIT_REMOVE`,
`UASSET_EDIT_OPTIONAL_SET`, `UASSET_EDIT_OPTIONAL_UNSET`) to an export selected
by canonical path; `uasset_edit_session_apply_object` creates, duplicates,
modifies or removes an object export by path. All changes stay staged until
`uasset_edit_session_commit` validates, serializes and publishes them into the
live package; on success commit closes the session, while a failed commit leaves
the session open and the live package unchanged. `uasset_edit_session_rollback`
discards staged changes and closes the session. Any failed apply, commit or
rollback leaves staged and live state unchanged. Enum values (including
enum-backed byte properties and enum leaves inside containers/maps) require the
optional `uasset_edit_enum_resolver` membership callback to verify each
candidate entry name; without a resolver, enum edits fail closed as schema
unresolved. Resolver callbacks must not re-enter the session: apply/commit calls
made from a callback are rejected, a callback release defers deletion until the
outer call returns, and rollback is ignored while busy. Unsupported,
schema-dependent or unproved layouts fail closed rather than guessing. This
session is the simple API for ordinary semantic mutation and authoring; it adds
no raw table or payload access. Use the normal package writer after committing.
See the declaration comments in
[`libuasset.h`](../include/libuasset/libuasset.h).

## Advanced property APIs

Advanced headers live under `include/libuasset/advanced/property/` and share
the same package handles, statuses, and error structures.

- [`object_properties.h`](../include/libuasset/advanced/property/object_properties.h)
  discovers the authoritative export property frame and tag list
  (`uasset_package_read_export_properties`), exposes the verified UClass native
  prefix, and retains ordinal-based helpers.
- [`tagged.h`](../include/libuasset/advanced/property/tagged.h) reads top-level
  tags for a caller-supplied tagged stream range, including type nodes, flags,
  property GUIDs, and per-stream diagnostics.
- [`property_lookup.h`](../include/libuasset/advanced/property/property_lookup.h)
  looks up properties by identity criteria (name, root type, array index,
  property GUID) and returns all matching ordinals deterministically.
- [`values.h`](../include/libuasset/advanced/property/values.h) provides
  immutable decoded property-value snapshots with node kinds, exact wire bytes,
  text accessors, and decode diagnostics.
- [`value_convert.h`](../include/libuasset/advanced/property/value_convert.h)
  decodes values with load-time conversion rules toward a caller-described
  destination type; [`property_convert_write.h`](../include/libuasset/advanced/property/property_convert_write.h)
  converts and atomically rewrites a tagged property to a supported destination
  scalar/text/enum type. Destination families are limited to those documented
  in the header; required destination names must already exist.
- [`scalar_property.h`](../include/libuasset/advanced/property/scalar_property.h)
  automatically dispatches existing top-level numeric, Bool, and Name scalars
  for typed read and same-width edit by export index and ordinal.
- [`tagged_edit.h`](../include/libuasset/advanced/property/tagged_edit.h)
  captures an exact tag/value snapshot and applies a complete replacement value
  for supported plain scalars/text and modern bare Array/Optional trees, plus
  same-size complete modern struct replacements when every field is understood.
  Stale values, changed tags, opaque prefixes/tails, and unsupported frames are
  refused.
- [`property_stream_write.h`](../include/libuasset/advanced/property/property_stream_write.h)
  encodes type trees, tags, property streams, and bounded replacements/removals
  for target packages using the package's stored version.
- [`container_write.h`](../include/libuasset/advanced/property/container_write.h)
  encodes bare modern Array/Optional values with exact schema and recursive
  leaves (numeric, Bool, package-backed Name, FString).
  [`container_semantics.h`](../include/libuasset/advanced/property/container_semantics.h)
  adds schema-driven decode, typed Array/Set/Map/Optional encode, transactional
  transform, and proof-gated package edits.
- [`struct_serialization.h`](../include/libuasset/advanced/property/struct_serialization.h)
  classifies a struct property's serialization form without guessing layout;
  [`tagged_struct_writer.h`](../include/libuasset/advanced/property/tagged_struct_writer.h)
  encodes a detached modern tagged struct value from caller-proved fields.
- [`property_delta.h`](../include/libuasset/advanced/property/property_delta.h)
  resolves a logical property set from caller-supplied identities, optional
  schema nodes, encoded default value bytes, and a serialized tagged stream,
  reporting present/default/redirected/ambiguous/unresolved fields without
  guessing omitted defaults.
- [`property_mutation.h`](../include/libuasset/advanced/property/property_mutation.h)
  applies one path-addressed semantic mutation to a live package export with
  caller-supplied enum and immutable-struct schema context; staged transactions
  are available through [`transaction.h`](../include/libuasset/advanced/package/transaction.h).

These interfaces cover specific bounded operations, not arbitrary object or
container editing. Schema-dependent cases (legacy container inner types, enum
underlying types, struct shapes, native serializers) fail closed unless the
needed schema or proof is supplied. Unsupported property shapes remain
unsupported rather than being reported as absent; see
[`IMPLEMENTATION_STATUS.md`](../IMPLEMENTATION_STATUS.md) for the current
capability snapshot.
