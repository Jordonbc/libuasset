# Golden package fixtures

`golden_packages.hpp` / `golden_packages.cpp` build the complete package test
vectors F1, F5, F6, and the F6 Modification A/B variants directly from the static
byte tables in `UnrealPackageFormat/Specifications/29-Test-Vectors/Complete-Package-Examples.md`.

The builder is independent of production libuasset code: it uses only standard
C++23 headers and local little-endian append helpers. All missing-evidence
fields (`SavedHash`, name hash words, `PersistentGuid`, `PackageSource`, engine
versions) remain zero placeholders as specified. The F6 modification helpers
take a base package buffer and leave `SavedHash` zero.

Include the header from tests as `"support/golden_packages.hpp"`; tests/ is on
the include path.
