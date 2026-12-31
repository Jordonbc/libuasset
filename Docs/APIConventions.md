# API conventions

The installed public headers are the authoritative API contract. This guide
summarises cross-cutting conventions; it does not add or redefine APIs. See
[`include/libuasset/libuasset.h`](../include/libuasset/libuasset.h) and the
headers under [`include/libuasset/advanced/`](../include/libuasset/advanced/).

## Simple and advanced headers

- `<libuasset/libuasset.h>` is the sole simple API header. It is self-contained,
  includes only standard C headers, and covers the ordinary semantic workflow:
  open/create/release, metadata, canonical lookup, references/dependencies,
  validation/diagnostics, immutable property snapshots, decoding and typed
  edits, transactional semantic edit sessions with path-addressed property
  mutation and object authoring, and serialization.
- Specialist APIs live under `<libuasset/advanced/<domain>/<header>.h>` for
  domains `package`, `property`, `schema`, `objects`, `blueprint`, `world`,
  `assets` and `validation`. Every public header is self-contained, includes
  `<libuasset/libuasset.h>` directly, and declares `uasset_*` functions with
  `UASSET_API` visibility.
- Public functions use explicit C types and opaque handles. Third-party types
  and C++ implementation types are never part of the ABI. C callers compile as
  C11; the headers also have `extern "C"` guards for C++ callers.
- Include only the simple header for ordinary workflows; include the specific
  advanced headers for additional readers, writers and detailed metadata.
- For authoring and mutation, use the simple edit-session API for ordinary
  path-addressed property edits and object create/duplicate/modify/remove. Use
  specialist headers when you need staged package/table transactions
  (`advanced/package/transaction.h`), pure reference remapping or dependency
  refresh (`advanced/package/references.h`), payload authoring
  (`advanced/objects/object_authoring.h`) or explicit mutation values and
  schema context (`advanced/property/property_mutation.h`).
- The simple header has a hard size budget (1000 physical lines). Its
  cross-cutting contracts use prose comments summarizing parameters and return
  behavior; full `@param`/`@return` tags are required on specialist headers.
  See [`Properties.md`](Properties.md) for the edit-session workflow.

## Handles, options and `struct_size`

- `uasset_package` is an opaque caller-owned handle returned by open/create
  functions and released with `uasset_package_release()`. Other handles
  (snapshots, trees, reports, inspections, values) are opaque and have their
  own documented release function.
- Extensible input/output structures begin with `uint32_t struct_size`.
  Initialize with the structure's `*_init` helper where provided; otherwise set
  `struct_size = sizeof(struct)`. Zero-initialization is accepted where
  documented. The library sets `struct_size` on structures it fills.
- Unless a header states otherwise, `struct_size` may be `0` or at least the
  structure size, so later appended fields can be accepted with defaults while
  undersized values are rejected. Positional initializers can break when
  structures grow; use designated initializers or `*_init` helpers.
- Where an API takes a contiguous array of these versioned records (for
  example property mutation path steps or struct field descriptors), the first
  record's normalized `struct_size` (`0` meaning `sizeof`) defines the stride
  used to locate every subsequent element; every later element must declare the
  same normalized `struct_size` or the array is rejected. Elements may carry
  trailing padding beyond the base structure size.
- Strings passed into the API are NUL-terminated UTF-8 unless a header documents
  raw bytes, UTF-16 views or a byte-order argument.

## Status and error model

- Functions return `uasset_status` or a handle/pointer on success; non-success
  statuses identify the failure category (`UASSET_ERROR_INVALID_ARGUMENT`,
  `UASSET_ERROR_UNSUPPORTED_*`, `UASSET_ERROR_MALFORMED_*`,
  `UASSET_ERROR_PRESERVATION`, and so on). `uasset_status_name()` returns the
  stable machine-readable name.
- An `uasset_error*` output may be `NULL`. When non-NULL it is cleared on
  success and filled with a bounded diagnostic on failure. Open/create
  functions returning a handle return `NULL` and populate `error` on failure;
  release functions never report errors.
- `uasset_error` uses fixed-capacity NUL-terminated fields, with `message`,
  `category`, `section`, `path`, `limit`, `offset`/`has_offset`, `no_output`
  and optional custom-version context. Diagnostics are bounded and truncated
  when needed; they are not permanent handles.
- Unless a function documents otherwise, output parameters are unchanged when
  an operation fails, and successful mutating operations leave the package
  usable. Lookup-style calls explicitly document which outputs are always
  written (for example `out_result`/`out_match_count`) and which stay unchanged
  when absent.
- `uasset_error_clear()` clears and initializes an error record. A status may
  be inspected without an error record; message text is only available from
  the bounded diagnostic.

## Ownership and release

| Value | Ownership and release |
| --- | --- |
| `uasset_package*` | Caller-owned; release with `uasset_package_release()`. API calls borrow it. |
| `uasset_string` | Library-allocated UTF-8 data; release with `uasset_string_release()`. |
| Memory write buffers (`uint8_t*`) | Release with `uasset_buffer_release()`. |
| `uasset_property_snapshot*` | Immutable snapshot; release with `uasset_property_snapshot_release()`. |
| `uasset_value_tree*` | Immutable decoded value owned by caller; release with `uasset_value_tree_release()`. It may outlive the package. |
| `uasset_dependency_snapshot*` | Package- or inspection-independent and may outlive the source handle; release with `uasset_dependency_snapshot_release()`. |
| Advanced snapshots/reports/values | Use the release function named in the declaring header (for example `uasset_tagged_property_list_release`, `uasset_validation_report_release`, `uasset_package_inspection_release`, `uasset_property_value_release`). |
| Borrowed pointers/views | Owned by the package or snapshot; never free or mutate them. |

Nested strings/nodes inside filled metadata structures follow the field
documentation; owned strings must be released even if the outer structure is
stack-allocated. Release functions accept `NULL`/zeroed values where documented.

## Lifetime, snapshots and invalidation

- Package handles borrow their inputs during calls. Borrowed export payload
  pointers and metadata string views remain valid only until the package is
  mutated or released (mapped-file packages additionally require the underlying
  file not to change, as documented in
  [`stream.h`](../include/libuasset/advanced/package/stream.h)).
- `uasset_package_get_original_bytes()` borrows the immutable original byte
  buffer; that view remains valid until the package is released and is not
  affected by in-memory mutations, which stage replacements separately.
- Property snapshots retain discovery data but decode and edit operations
  require the same live, unmutated package handle that produced them. A package
  mutation or a different handle makes the snapshot stale; decode/edit return
  `UASSET_ERROR_PRESERVATION` without changing the package. A successful edit
  stales the snapshot, so read a fresh snapshot before another edit.
- Selective inspection handles own their decoded summary and selected-table
  data and do not retain input buffers, file descriptors or mappings after open
  returns. Independent inspection handles and shared read-only queries are
  thread-safe; release requires caller synchronization.
- Tagged-property lists, decoded value trees, inspection snapshots and similar
  advanced cached views follow the lifetime rules in their headers; generally
  rediscover after a layout change and release before dropping the package.
- Closing a package invalidates properties of that handle; never use borrowed
  pointers after release.

## Concurrency and thread safety

- Operations on independent package handles may run concurrently.
- Read-only queries on a single handle may run concurrently while no thread
  mutates or releases that handle.
- Mutation, or mutation mixed with any other access to the same handle,
  requires caller serialization.
- Error records, owned outputs, callback contexts and borrowed pointers must not
  be shared between concurrent calls.
- Custom-version registration is process-global and internally synchronized;
  this does not make package handles themselves safe for concurrent mutation.

## External I/O and validation boundaries

- The library never opens, loads or scans external packages, tile files,
  runtime projects or filesystem paths, and performs no hidden I/O. Dependency
  reads and reference queries inspect only supplied package bytes; open/write
  functions only touch explicit paths, memory buffers or caller callbacks.
  Advanced APIs that resolve imported schemas/classes or scene attachments may
  consult only borrowed packages the caller already registered in an
  `uasset_external_schema_context` (see [Worlds.md](Worlds.md) and
  [AssetReaders.md](AssetReaders.md)).
- Validation inspects effective in-memory structure and semantics and never
  writes. Opt-in `SavedHash` verification is available on supported inputs;
  modified/programmatic packages cannot claim an original stored hash.
- Unsupported or unprovable layouts fail closed with an appropriate status
  instead of guessing or silently rewriting opaque bytes.

## Version and ABI identifiers

- `UASSET_PACKAGE_INFO_VERSION` (`1U`) in
  [`libuasset.h`](../include/libuasset/libuasset.h) identifies the package-info
  structure layout version.
- `UASSET_ABI_VERSION` (`1U`) in
  [`advanced/package/capabilities.h`](../include/libuasset/advanced/package/capabilities.h)
  identifies the public ABI version, with runtime accessors
  `uasset_abi_version()` and `uasset_abi_version_string()`. That header also
  exposes `uasset_library_get_capabilities()` for feature masks and compiled
  limits; test capability bits rather than inferring support from versions.
- Runtime project/version strings are available from `uasset_project_name()` and
  `uasset_version_string()` in the simple API. The generated
  `<libuasset/version.h>` provides C++ `libuasset::project_name`,
  `libuasset::version` and `libuasset::version_string()`.
- `UASSET_API` is the public symbol visibility/export macro defined in
  `libuasset.h`; link through the exported `libuasset::libuasset` CMake target.
