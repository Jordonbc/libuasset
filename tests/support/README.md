# Test support fixtures

Fixtures are grouped by domain under `tests/support/<domain>/` (`allocation`,
`api`, `blueprint`, `core`, `package`, `property`, `schema`, `world`).
Headers are included from tests using the repository-relative path, for
example `"support/package/golden_packages.h"`.

## Golden package fixtures

`package/golden_packages.h` / `.cpp` build the complete package test vectors
F1, F5, F6, and the F6 Modification A/B variants directly from the static byte
tables in
`UnrealPackageFormat/Specifications/29-Test-Vectors/Complete-Package-Examples.md`.

The builder is independent of production libuasset code: it uses only standard
C++23 headers and local little-endian append helpers. All missing-evidence
fields (`SavedHash`, name hash words, `PersistentGuid`, `PackageSource`, engine
versions) remain zero placeholders as specified. The F6 modification helpers
take a base package buffer and leave `SavedHash` zero.

## Allocation-failure and export-coverage support

`allocation/allocation_failure_support.h` provides the shared inline tracking
state, injected `std::bad_alloc` sweeps and package/string sweep helpers.
`allocation/allocation_failure_runtime.cpp` supplies the single process-wide
replacement `operator new`/`operator delete` definitions compiled into
`libuasset-tests`. Because the consolidated test executable contains all
tests, global allocation and deallocation for the whole process are routed
through this tracked `malloc`/`free` harness; global operators are centralized
in that runtime.

`api/public_export_manifest.h` classifies public `UASSET_API` exports as
allocation-swept or allocation-free with justification. The
`unit.api.public_export_allocation_coverage` test recursively scans the public
headers and fails when an export is unclassified or a manifest entry is stale;
pending exports are also listed in `<test-output>.pending-exports.txt` for
follow-up extension.
