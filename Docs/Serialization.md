# Serialization

This guide covers creating packages, writing them to memory or files, and the
preservation rules that govern round trips. Format scope is in
[PackageCompatibility](PackageCompatibility.md); ownership and option struct
rules are in [APIConventions](APIConventions.md); diagnostics and validation
details are in [Validation](Validation.md). See the examples
[`create_package.cpp`](../Examples/create_package.cpp) and
[`open_metadata.cpp`](../Examples/open_metadata.cpp).

## Creating packages

`uasset_package_create(&error)` creates an empty programmatic package targeting
the UE 5.9 layout (`Legacy -9`, `UE4 522`, `UE5 1018`, `Licensee 0`). A created
package has no source bytes, so it is written in a canonical layout rather than
preserving an original file.

Meaningful programmatic content is added through the advanced package table
APIs:

- [`name_table.h`](../include/libuasset/advanced/package/name_table.h):
  `uasset_package_add_name` appends or reuses UTF-8 names.
- [`object_tables.h`](../include/libuasset/advanced/package/object_tables.h):
  `uasset_package_add_import` and `uasset_package_add_export` append table
  entries and, for exports, a payload with optional script serialization
  offsets (exactly `(0, 0)` for none, otherwise a valid ordered span where the
  stored version supports it). Leave `template_index` zero on newly authored
  uncooked exports.
- [`raw.h`](../include/libuasset/advanced/package/raw.h):
  `uasset_package_get_export_payload` reads a payload view and
  `uasset_package_set_export_payload` replaces one payload and script range.
- [`custom_versions.h`](../include/libuasset/advanced/package/custom_versions.h):
  `uasset_package_declare_custom_version` declares required custom versions on
  a new package before the first export. Declarations declare version metadata;
  they do not register codecs or make opaque bytes editable.
- [`offset_table.h`](../include/libuasset/advanced/package/offset_table.h):
  `uasset_package_set_primary_offset_table` opts a new stock UE 5.9 package
  into canonical primary offset-table emission.

### Transactional authoring

For multi-step edits, use [`transaction.h`](../include/libuasset/advanced/package/transaction.h):
`uasset_package_transaction_begin` stages isolated changes through
`uasset_package_transaction_package` and the table authoring calls (names,
imports, exports, soft object paths, package flags). Staged mutations are
published only by `uasset_package_transaction_commit`, which validates,
serializes and rejects concurrent live-package changes; rollback discards them.
[`object_authoring.h`](../include/libuasset/advanced/objects/object_authoring.h)
builds a complete ordinary UObject payload from a validated tagged script
stream; opaque payloads and unsupported native or blueprint layouts are
refused. The simple edit session in [`libuasset.h`](../include/libuasset/libuasset.h)
offers property mutation and object create/duplicate/modify/remove without raw
table access.

[`references.h`](../include/libuasset/advanced/package/references.h) scans typed
reference coverage, remaps references over an unchanged table inventory, and
refreshes dependency rows. Removal, remapping and dependency rebuilds fail with
`UASSET_ERROR_PRESERVATION` when opaque payloads or path-keyed metadata prevent
safe rewriting; table additions and removals belong in transactions.

Loaded packages support only append-only table additions in layouts the writer
can preserve safely: import appends are limited to layouts where existing
offsets stay valid, and export appends to canonical offset-independent UObject
payloads. Offset-table, trailer, opaque-tail, bulk, unknown layouts, or
arbitrary opaque payloads are refused. Loaded packages never gain
cooked/filtered flags;
`uasset_package_set_package_flags` rejects cooked/unversioned flags explicitly.

## Writing packages

- `uasset_package_write_memory` serializes into a newly allocated buffer
  released with `uasset_buffer_release`. Outputs are unchanged on failure.
- `uasset_package_write_file` serializes first, then writes a uniquely named,
  exclusively created temporary sibling file and atomically replaces the
  destination only after serialization, write, close, and any enabled
  verification succeed. On failure the destination is not replaced and the
  temporary file is removed.
- `uasset_package_write_stream` in
  [`stream.h`](../include/libuasset/advanced/package/stream.h) delivers the
  complete byte image to a callback once, only after serialization succeeds.

### Write options

Initialize `uasset_write_options` with `uasset_write_options_init`; it enables
both verification options. Zero-initialization or `struct_size == 0` is also
accepted, which leaves verification and relocation opt-in disabled. Reserved
padding must be zero; invalid struct sizes or reserved bytes fail with
`UASSET_ERROR_INVALID_ARGUMENT`.

- `verify_after_write`: re-parses and validates the serialized bytes before
  returning success. If self-validation fails, no output is returned and no
  destination file is replaced.
- `verify_saved_hash`: additionally verifies the stored SavedHash during that
  self-validation when the package carries the hash field.
- `allow_opaque_export_relocation`: defaults to zero, which refuses plans that
  would relocate opaque unmodified exports or opaque bulk/tail bytes. Setting
  it nonzero explicitly opts in to relocating those bytes at caller risk; it
  does not make unsupported semantic layouts editable.

## Preservation guarantees

A source-loaded package retains its original bytes and parsed sections.
Serialization first attempts to reproduce the original layout, header, offset
table rows, tail positions, and unknown header/tail gaps. An unmodified
round trip is byte-identical when the parsed sections, offsets, unknown gaps,
and hash can be reproduced. The stored `SavedHash` is recomputed on output.

For modified packages:

- Same-length edits can keep sections, offsets, and tail placement stable while
  updating affected tags and the stored hash.
- Size-changing edits are permitted only where the layout can be reconstructed
  safely, such as an eligible single-export layout or a stock UE 5.9
  contiguous plain UObject export displacement. Unknown offset
  rows, extra sections, offset tables, bulk, trailers, gaps, or unknown/native
  serializer tails cause refusal rather than silently moving data.
- Unchanged and unknown bytes are preserved in supported paths; preservation
  checks reject a write with `UASSET_ERROR_PRESERVATION` when original opaque
  or unknown bytes cannot be kept in place.
- Relocating opaque exports or opaque bulk/tail bytes requires the explicit
  `allow_opaque_export_relocation` opt-in described above.

## Modification lifetime and validation

Package mutations invalidate property snapshots and decoded value trees from
that handle; stale or other-handle inputs fail with
`UASSET_ERROR_PRESERVATION` and leave the package unchanged. A successful edit
also stales its snapshot; read a fresh snapshot before another edit. To verify
the effective in-memory package after edits, call
`uasset_package_validate(package, verify_saved_hash, &error)`. It validates
structure and semantics without writing files or loading external packages;
`verify_saved_hash` is unsupported for modified or programmatic packages that
still carry a stored digest. The advanced
[`validation_report.h`](../include/libuasset/advanced/validation/validation_report.h)
API produces layered reports for details.

For read-side preservation evidence, use
[`asset_preservation.h`](../include/libuasset/advanced/package/asset_preservation.h)
to inspect an export and retain exact payload, tagged-stream, opaque-native, and
custom-version bytes without mutation. Related read-only inspection APIs live in
[`raw.h`](../include/libuasset/advanced/package/raw.h),
[`metadata.h`](../include/libuasset/advanced/package/metadata.h),
[`summary_metadata.h`](../include/libuasset/advanced/package/summary_metadata.h),
and [`capabilities.h`](../include/libuasset/advanced/package/capabilities.h).

## Failure categories

Write failures are explicit statuses: `UASSET_ERROR_INVALID_ARGUMENT` for bad
arguments/options, `UASSET_ERROR_UNSUPPORTED_VERSION` /
`UNSUPPORTED_COOKED` / `UNSUPPORTED_UNVERSIONED` / `UNSUPPORTED_COMPRESSION` /
`UNSUPPORTED_OPERATION` when the package target or requested change is outside
the supported writer, `UASSET_ERROR_PRESERVATION` when original/opaque bytes
cannot be preserved in place, `UASSET_ERROR_MALFORMED_STRUCTURE` or
`MALFORMED_PROPERTY` for invalid effective content, `UASSET_ERROR_INTERNAL`
when post-write self-validation fails, and `UASSET_ERROR_IO` for filesystem or
stream callback failures. Unsupported layouts fail closed; they are never
written as if a value or section were absent.

## Limits

Writing is limited to supported standalone uncooked packages. Cooked/filtered
packages, containers, split segments, unversioned packages/properties, legacy
compression, and text packages are never emitted. Loaded packages do not support
arbitrary object/container structural edits or unsafe table rewrites, and
asset-native/schema-dependent serialization is limited to the bounded paths in
the advanced headers. See [`IMPLEMENTATION_STATUS.md`](../IMPLEMENTATION_STATUS.md)
for the measured capability and limitation snapshot.
