# Validation

Validation distinguishes four outcomes that are easy to conflate: a valid
package, an accepted package with warnings, a malformed/unsupported package
rejected while opening, and a validation operation that is itself unsupported
for the package state. The simple API covers the common flow; layered and
domain-specific reports live under
[`include/libuasset/advanced/validation/`](../include/libuasset/advanced/validation/).

Public headers are authoritative API contracts. See also
[APIConventions.md](APIConventions.md), [PackageCompatibility.md](PackageCompatibility.md)
and [`Examples/validate_package.c`](../Examples/validate_package.c).

## Simple API

`uasset_open_options.validation_mode` controls semantic policy while opening:

- `UASSET_VALIDATION_MODE_LENIENT` (default): semantic anomalies stay warnings
  and structurally valid packages open.
- `UASSET_VALIDATION_MODE_STRICT`: semantic anomalies are escalated to errors
  and reject the open.
- `UASSET_VALIDATION_MODE_SUPPRESS_WARNINGS`: semantic warnings are not
  published on the handle, while findings are retained for later reports.

Structural and compatibility failures reject the open regardless of mode, with
a populated `uasset_error` (`code`, `severity`, bounded `category`/`message`/
`section`, optional offset, `no_output`, path/limit and custom-version fields
where applicable) and a NULL package. Accepted packages may still carry
diagnostics; inspect them with `uasset_package_diagnostic_count` and
`uasset_package_get_diagnostic` (severity/message), or the advanced detail API
`uasset_package_get_diagnostic_detail` in
[`metadata_sections.h`](../include/libuasset/advanced/package/metadata_sections.h)
for category, section, offset, path, limit and custom-version context.

`uasset_package_validate` validates effective in-memory structure and semantics
without writing or loading external packages. It returns `UASSET_OK` when there
are no error findings; warnings remain warnings according to the handle's open
policy. With `verify_saved_hash` nonzero it also verifies a present SavedHash
against original source bytes. Verification is unsupported on modified or
programmatic packages carrying a stored digest: it returns
`UASSET_ERROR_UNSUPPORTED_OPERATION` rather than hashing synthesized bytes.
Layered report details are not exposed through this simple call; use the
advanced report either way.

## Selective inspection validation scope

[`section_inspection.h`](../include/libuasset/advanced/package/section_inspection.h)
exposes a bound read-only inspection snapshot for selected package tables.
Unlike full validation, it validates only the always-parsed summary and the
selected sections plus their selection-closure prerequisites and documented
selected exceptions. Summary metadata and version/flag checks that do not
require unselected bytes still apply; malformed selected data fails the open,
while malformed unselected section bodies, export payload bodies, the ordinary
end tag and the package trailer are not read or validated unless selected.
Selecting the trailer validates the located trailer including local
compressed-buffer headers and its preceding ordinary end tag; selecting
thumbnails includes their encoded payload bodies. SavedHash is not verified
because that requires unselected body bytes. No implicit full-file copying,
hashing or validation occurs; reads are bounded to required metadata, so
selective I/O scales with required metadata instead of total package size.
Unsupported layouts keep the same fail-closed rejection boundary as the full
API. Backing modes, dependency scope and semantic metadata are covered in
[PackageCompatibility](PackageCompatibility.md).

This does not change `uasset_package_validate` or the layered validation
reports: they remain full-package validation paths with their existing SavedHash
and scope behavior.

## Validation before authoring commits

Edit sessions and package transactions validate and serialize staged changes
before publishing them; `uasset_package_transaction_validate` checks the staged
package without publishing, and commit fails unchanged if the live package
changed while the transaction was open. Preserved structural and semantic
invariants are the same as for ordinary writes: unsupported layouts, opaque
payloads, stale snapshots and unsafe remaps fail closed with
`UASSET_ERROR_PRESERVATION` or an unsupported status rather than publishing a
partial change. See [Serialization](Serialization.md) and
[`transaction.h`](../include/libuasset/advanced/package/transaction.h).

## Advanced layered reports

[`validation_report.h`](../include/libuasset/advanced/validation/validation_report.h)
provides `uasset_package_validate_layers`,
`..._with_value` and `..._with_options`. On success it returns an owned
report that rechecks loaded structural invariants, merges package diagnostics
and retained findings with the selected report validation mode, runs read-only
semantic consistency and soft-dependency checks, and classifies stored
compatibility/scope constraints. No serialized code is executed and no external
package is loaded. The `_with_value` variants classify diagnostics already
recorded on a decoded property value snapshot without decoding again.

Findings are ordered by layer then insertion order:

- `UASSET_VALIDATION_LAYER_STRUCTURAL`: reader/structural invariants and
  SavedHash digest/range failures.
- `UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA`: recoverable semantic/schema
  consistency and soft-dependency findings (warning-only at source).
- `UASSET_VALIDATION_LAYER_COMPATIBILITY_SCOPE`: stored version/flag scope
  classification such as unsupported versions, cooked/filtered flags,
  compression, non-empty Verse cell tables and custom-version diagnostics.

Each layer reports `PASS` (no findings), `WARNING` (warnings only) or `ERROR`
(at least one error-level finding). Report options select
`validation_mode` and opt-in `verify_saved_hash`. SavedHash verification reports
one of `ABSENT`, `UNVERIFIED`, `VERIFIED`, `MISMATCH`, `INVALID` (field or
coverage out of bounds) or `UNSUPPORTED` (original source bytes unavailable,
for example modified/programmatic packages), along with field/coverage offsets
and stored/computed digests when available. Mismatch/invalid states add
structural findings; default verification is disabled.

Iterate findings with `uasset_validation_report_get`; the returned message is a
library-owned string released with `uasset_string_release`, while the report
itself is released with `uasset_validation_report_release`. Layer summary and
SavedHash queries copy fixed structs and leave outputs unchanged on invalid
arguments.

## Focused semantic and dependency reports

- [`semantic_validation.h`](../include/libuasset/advanced/validation/semantic_validation.h):
  `uasset_package_validate_semantic_consistency` inspects editor metadata and
  asset-registry consistency (offsets, stale counts, duplicates, resolved paths,
  dependency bitsets). It is warning-only and never rejects a package for stale
  editor data; structural corruption remains the loader's responsibility.
- [`dependency_validation.h`](../include/libuasset/advanced/validation/dependency_validation.h):
  `uasset_package_validate_soft_dependencies` normalizes soft package
  declarations and soft path package parts, reporting empty/duplicate/self
  declarations, paths without packages, undeclared packages and external
  targets unresolved from this package alone. Hard imports remain a distinct
  class; no external packages are loaded or guessed.

Both reports are owned and released with their corresponding release functions;
retrieved strings are released with `uasset_string_release`.

## Domain validators

Domain validators are read-only and report issues as findings/flags rather than
mutating bytes:

- Blueprint:
  [`blueprint_validation.h`](../include/libuasset/advanced/blueprint/blueprint_validation.h)
  checks graph/pin/variable/property-GUID identities and references package-wide.
- World/level/actor ownership:
  [`world_ownership_validation.h`](../include/libuasset/advanced/world/world_ownership_validation.h)
  (see [Worlds.md](Worlds.md) for world readers, class ancestry and
  context-registered package resolution).
- World Composition and level instances:
  [`world_validation.h`](../include/libuasset/advanced/world/world_validation.h).
- World Partition/OFPA metadata and external packages (caller probe or
  callback-free registered external-schema-context lookup; borrowed context,
  NULL means empty, no filesystem I/O, same report):
  [`world_partition_validation.h`](../include/libuasset/advanced/world/world_partition_validation.h).
- Data-layer membership:
  [`data_layers.h`](../include/libuasset/advanced/world/data_layers.h).

Domain validation follows the same distinction as package validation: findings
such as duplicate references, unresolved external references or inconsistent
markers appear in a successful report, while malformed required inputs,
unsupported gate/version states or callback failures return an error status.
Unsupported format generations are compatibility findings; an inherently
unsupported operation (for example SavedHash verification without original
bytes) returns `UASSET_ERROR_UNSUPPORTED_OPERATION`.
