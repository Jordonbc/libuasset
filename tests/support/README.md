# Golden package fixtures

`golden_packages.h` / `golden_packages.cpp` build the complete package test
vectors F1, F5, F6, and the F6 Modification A/B variants directly from the static
byte tables in `UnrealPackageFormat/Specifications/29-Test-Vectors/Complete-Package-Examples.md`.

The builder is independent of production libuasset code: it uses only standard
C++23 headers and local little-endian append helpers. All missing-evidence
fields (`SavedHash`, name hash words, `PersistentGuid`, `PackageSource`, engine
versions) remain zero placeholders as specified. The F6 modification helpers
take a base package buffer and leave `SavedHash` zero.

Include the header from tests as `"support/golden_packages.h"`; tests/ is on
the include path.

## Allocation-failure and export-coverage support

`allocation_failure_support.h` provides the shared replacement `operator new`
harness, live-allocation tracking, injected `std::bad_alloc` sweeps and
package/string sweep helpers. Include it exactly once per test executable.

`public_export_manifest.h` classifies public `LU_API` exports as
allocation-swept or allocation-free with justification. The
`unit.public_export_allocation_coverage` test scans the public headers and
fails when an export is unclassified or a manifest entry is stale; pending
exports are also listed in `<test-output>.pending-exports.txt` for follow-up
extension.
